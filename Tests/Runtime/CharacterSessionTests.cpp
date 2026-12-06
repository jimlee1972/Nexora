#include "CharacterSessionTestData.h"
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <new>
#include <string_view>
namespace {
long allocation_failure_after = -1;
}
// Test-only, caller-thread allocation failure injection. The stream fixtures create no workers.
#if defined(__GNUC__)
__attribute__((visibility("default")))
#endif
void *operator new(std::size_t size) {
  if (allocation_failure_after == 0) {
    allocation_failure_after = -1;
    throw std::bad_alloc();
  }
  if (allocation_failure_after > 0)
    --allocation_failure_after;
  if (auto *p = std::malloc(size ? size : 1))
    return p;
  throw std::bad_alloc();
}
void *operator new[](std::size_t size) { return ::operator new(size); }
void operator delete(void *p) noexcept { std::free(p); }
void operator delete[](void *p) noexcept { std::free(p); }
void operator delete(void *p, std::size_t) noexcept { std::free(p); }
void operator delete[](void *p, std::size_t) noexcept { std::free(p); }
using namespace character_session_test;
namespace {
void Model() {
  Pair p;
  Require(p.server.Publish(1, 1) == Result::Accepted, "initial heartbeat admission");
  const auto held = Take(p.server, CharacterSessionEventKind::Heartbeat);
  Require(held.correction.acknowledged_sequence == 0 &&
              p.client.Consume(p.Transfer(false)) == Result::Accepted &&
              p.client.ApplyCorrection(p.world, p.controller, 1) == Result::Accepted,
          "actual initial same-ack correction");
  Take(p.client, CharacterSessionEventKind::CorrectionApplied);
  auto authority = Initial();
  std::uint64_t tick = 1;
  bool collision = false, jump = false, stance = false, streaming = false;
  std::optional<ReliableMessage> old_command, old_correction;
  for (InputSequence begin = 1; begin <= 2048; begin += 8) {
    std::vector<ReliableMessage> delayed;
    for (InputSequence seq = begin; seq < begin + 8; ++seq) {
      const auto command = Command(2, seq);
      const auto predicted =
          Reference(p.client.State(), command, p.speculative, p.controller, seq % 17 != 0);
      Require(p.Submit(seq, seq % 17 != 0) == Result::Accepted && Same(p.client.State(), predicted),
              "real speculative step agrees with independent raw motor");
      const auto before = OwnerState(p.client);
      Require(p.Submit(seq + 1) == Result::Backpressure && OwnerState(p.client) == before,
              "owning event must be taken before next prediction");
      auto event = Take(p.client, CharacterSessionEventKind::Predicted);
      Require(event.command.sequence == seq && event.movement.has_value(),
              "complete predicted event");
      auto message = p.Transfer();
      if (!old_command)
        old_command = message;
      const auto state_before = Bits(p.server.State());
      Require(p.server.Consume(message) == Result::Accepted &&
                  Bits(p.server.State()) == state_before && p.server.LastInputSequence() == seq - 1,
              "consumption stores one input without implicit simulation");
      const std::uint64_t revision = seq <= 1000 ? 1 : 2;
      Require(p.server.ApplyCommand(++tick, p.world, p.controller, revision, seq % 29 != 0) ==
                  Result::Accepted,
              "actual authority simulation and correction admission");
      authority = Reference(authority, command, p.world, p.controller, seq % 29 != 0);
      event = Take(p.server, CharacterSessionEventKind::AuthorityApplied);
      Require(Same(event.state, authority) && event.command.sequence == seq &&
                  Same(event.correction.state, authority) &&
                  event.correction.acknowledged_sequence == seq &&
                  event.correction.server_tick == tick &&
                  event.correction.collision_revision == revision,
              "complete owning authority event matches raw motor and identities");
      collision |= event.movement->motion_error.x > 0;
      jump |= authority.ground == CharacterGroundState::InAir;
      stance |= authority.crouched;
      streaming |= authority.ground == CharacterGroundState::StreamingPending;
      delayed.push_back(p.Transfer(false));
    }
    Require(p.client.PendingInputs().size() == 8, "eight delayed inputs retained");
    for (std::size_t i = 0; i < delayed.size(); ++i) {
      const auto correction = *DecodeCharacterCorrection(delayed[i].bytes);
      if (!old_correction)
        old_correction = delayed[i];
      const auto before = Bits(p.client.State());
      Require(p.client.Consume(delayed[i]) == Result::Accepted && Bits(p.client.State()) == before,
              "correction consumption has no hidden replay");
      if (i + 1 < delayed.size())
        Require(p.client.Consume(delayed[i + 1]) == Result::Backpressure,
                "next complete correction remains caller-owned while work pending");
      auto expected = correction.state;
      const bool ready = correction.acknowledged_sequence % 43 != 0;
      for (const auto &pending : p.client.PendingInputs())
        if (pending.command.sequence > correction.acknowledged_sequence)
          expected = Reference(expected, pending.command, p.world, p.controller,
                               ready && pending.ground_ready);
      const auto saved = OwnerState(p.client);
      Require(p.client.ApplyCorrection(p.world, p.controller, correction.collision_revision + 1,
                                       ready) == Result::Rejected &&
                  OwnerState(p.client) == saved,
              "wrong host snapshot revision preserves pending correction for retry");
      Require(p.client.ApplyCorrection(p.world, p.controller, correction.collision_revision,
                                       ready) == Result::Accepted &&
                  Same(p.client.State(), expected),
              "delayed pending replay equals raw motor with original and current holds");
      const auto event = Take(p.client, CharacterSessionEventKind::CorrectionApplied);
      Require(EncodeCharacterCorrection(event.correction) == delayed[i].bytes && !event.movement &&
                  p.client.LastAcknowledged() == correction.acknowledged_sequence,
              "owning received authority state remains distinct from local replay result");
    }
  }
  Require(p.client.PendingInputs().empty() && p.client.LastAcknowledged() == 2048 &&
              Same(p.client.State(), authority) && Same(p.server.State(), authority) && collision &&
              jump && stance && streaming,
          "2048 real-channel delayed steps converge");
  Require(p.server.Publish(++tick, 2) == Result::Accepted, "idle publication");
  Take(p.server, CharacterSessionEventKind::Heartbeat);
  auto idle = p.Transfer(false);
  Require(p.client.Consume(idle) == Result::Accepted &&
              p.client.ApplyCorrection(p.world, p.controller, 2) == Result::Accepted,
          "same acknowledged input permits fresh idle correction");
  auto owning = Take(p.client, CharacterSessionEventKind::CorrectionApplied);
  const auto owning_bits = Bits(owning.state);
  Require(p.client.Bind(3, Initial(), 1) && p.server.Bind(3, Initial(), 1) &&
              p.client.PendingInputs().empty() && !p.client.HasEvent() &&
              !p.server.AuthoritySnapshot(),
          "strict epoch resets channel/history/event/work fences");
  Require(p.server.Consume(*old_command) == Result::EpochMismatch &&
              p.client.Consume(*old_correction) == Result::EpochMismatch,
          "old complete channel messages rejected after bind");
  old_command->epoch = old_correction->epoch = 3;
  Require(p.server.Consume(*old_command) == Result::EpochMismatch &&
              p.client.Consume(*old_correction) == Result::EpochMismatch && owning.epoch == 2 &&
              Bits(owning.state) == owning_bits && held.epoch == 2,
          "inner epoch cannot be relabeled; observations own prior state");
  std::cout
      << "CHARACTER_SESSION_MODEL replay2048=1 actual_channel=1 raw_motor=1 collision=1 jump=1 "
         "stance=1 streaming=1 pending_replay=1 receive_apply=1 event_gate=1 initial_idle=1 "
         "same_ack=1 epoch2=1 inner_epoch=1 ownership=1\n";
}
void Boundaries() {
  Pair p(1, {1, .1});
  CharacterReplicationSession unbound(p.a, CharacterSessionRole::Client);
  Require(unbound.Submit(0, 0, 0, p.world, p.controller, 1) == Result::InvalidState &&
              unbound.Consume({2, 1, {}}) == Result::InvalidState && !unbound.Bind(2, Initial(), 1),
          "unbound operations and channel-current bind refuse");
  for (const auto options :
       {CharacterSessionOptions{0, .1}, CharacterSessionOptions{1025, .1},
        CharacterSessionOptions{1, 0}, CharacterSessionOptions{1, 1.1},
        CharacterSessionOptions{1, std::numeric_limits<double>::quiet_NaN()}}) {
    bool threw = false;
    try {
      CharacterReplicationSession invalid(p.a, CharacterSessionRole::Client, options);
    } catch (const std::invalid_argument &) {
      threw = true;
    }
    Require(threw, "invalid options throw before owner construction");
  }
  bool threw = false;
  try {
    CharacterReplicationSession invalid(p.a, static_cast<CharacterSessionRole>(99));
  } catch (const std::invalid_argument &) {
    threw = true;
  }
  Require(threw, "invalid role");
  auto short_options = ChannelOptions();
  short_options.maximum_message_bytes = 95;
  ReliableMessageChannel short_channel(p.client_connection, 1, short_options);
  threw = false;
  try {
    CharacterReplicationSession invalid(short_channel, CharacterSessionRole::Server);
  } catch (const std::invalid_argument &) {
    threw = true;
  }
  Require(threw, "channel must fit complete NPR1");
  const auto initial = OwnerState(p.client);
  for (const auto axes :
       {std::array{2., 0.}, std::array{0., std::numeric_limits<double>::infinity()}})
    Require(p.client.Submit(axes[0], axes[1], 0, p.world, p.controller, 1) == Result::Rejected &&
                OwnerState(p.client) == initial,
            "invalid finite/range axes consume no sequence");
  Require(p.client.Submit(0, 0, CharacterRootMotionDriven, p.world, p.controller, 1) ==
                  Result::Rejected &&
              p.server.Submit(0, 0, 0, p.world, p.controller, 1) == Result::InvalidState &&
              p.client.Publish(1, 1) == Result::InvalidState &&
              p.client.ApplyCommand(1, p.world, p.controller, 1) == Result::InvalidState &&
              p.server.ApplyCorrection(p.world, p.controller, 1) == Result::InvalidState &&
              p.server.ApplyCommand(1, p.world, p.controller, 1) == Result::NoPending &&
              p.client.ApplyCorrection(p.world, p.controller, 1) == Result::NoPending,
          "explicit roles, command flags and no-work results");
  Require(p.Submit(1) == Result::Accepted, "one history slot");
  Take(p.client, CharacterSessionEventKind::Predicted);
  auto before = OwnerState(p.client);
  auto channel_before = ChannelState(p.a);
  Require(p.Submit(2) == Result::Backpressure && OwnerState(p.client) == before &&
              ChannelState(p.a) == channel_before,
          "full history retains retry sequence");
  auto command = p.Transfer();
  auto malformed = command;
  malformed.bytes.push_back(std::byte{});
  auto gap = command;
  gap.bytes = EncodeCharacterCommand({2, 2, 0, 0, 0});
  auto wrong = command;
  wrong.bytes = EncodeCharacterCommand({3, 1, 0, 0, 0});
  Require(p.server.Consume(malformed) == Result::Rejected &&
              p.server.Consume(gap) == Result::Rejected &&
              p.server.Consume(wrong) == Result::EpochMismatch,
          "length/gap/inner epoch refusal");
  auto zero_id = command;
  zero_id.id = 0;
  Require(p.server.Consume(zero_id) == Result::Rejected, "outer message ID cannot be zero");
  allocation_failure_after = 0;
  const auto consumed = p.server.Consume(command);
  allocation_failure_after = -1;
  Require(consumed == Result::Accepted && p.server.Consume(gap) == Result::Backpressure,
          "decode/store allocates nothing; next complete message retained while work pending");
  Require(p.server.Publish(1, 1) == Result::Accepted, "heartbeat may precede pending input");
  const auto held = p.server.TakeEvent();
  before = OwnerState(p.server);
  channel_before = ChannelState(p.b);
  Require(p.server.ApplyCommand(2, p.world, p.controller, 1) == Result::Backpressure &&
              OwnerState(p.server) == before && ChannelState(p.b) == channel_before &&
              p.server.LastInputSequence() == 0,
          "server queue refusal preserves pending input and tick");
  auto heartbeat = p.Transfer(false);
  auto future = heartbeat;
  auto future_value = *DecodeCharacterCorrection(heartbeat.bytes);
  future_value.acknowledged_sequence = 2;
  future.bytes = EncodeCharacterCorrection(future_value);
  Require(p.client.Consume(future) == Result::Rejected &&
              p.client.Consume(heartbeat) == Result::Accepted &&
              p.client.ApplyCorrection(p.world, p.controller, 1) == Result::Accepted,
          "future ACK refused; initial heartbeat retains input history");
  Take(p.client, CharacterSessionEventKind::CorrectionApplied);
  Require(p.server.ApplyCommand(2, p.world, p.controller, 1) == Result::Accepted,
          "same input/tick retries once queue drains");
  Take(p.server, CharacterSessionEventKind::AuthorityApplied);
  const auto correction = p.Transfer(false);
  Require(p.client.Consume(correction) == Result::Accepted &&
              p.client.ApplyCorrection(p.world, p.controller, 1) == Result::Accepted,
          "actual correction releases bounded history");
  Take(p.client, CharacterSessionEventKind::CorrectionApplied);
  Require(p.server.Consume(command) == Result::Stale &&
              p.client.Consume(correction) == Result::Stale &&
              p.client.Consume(heartbeat) == Result::Stale && p.Submit(2) == Result::Accepted,
          "duplicates never replay, fresh input continues at sequence2");
  allocation_failure_after = 0;
  const auto taken = p.client.TakeEvent();
  allocation_failure_after = -1;
  Require(taken && held && taken->command.sequence == 2 && held->correction.server_tick == 1,
          "owning event transfer has no allocation");
  before = OwnerState(p.client);
  channel_before = ChannelState(p.a);
  auto bad = Initial();
  bad.position.x = std::numeric_limits<double>::quiet_NaN();
  Require(!p.client.Bind(2, Initial(), 1) && !p.client.Bind(1, Initial(), 1) &&
              !p.client.Bind(3, bad, 1) && !p.client.Bind(3, Initial(), 0) &&
              OwnerState(p.client) == before && ChannelState(p.a) == channel_before,
          "invalid rebind preserves complete live history/channel");
  // Independent channel pressure with history space remaining.
  Pair q(1, {4, .1});
  Require(q.Submit(1) == Result::Accepted, "fill single TX slot");
  Take(q.client, CharacterSessionEventKind::Predicted);
  before = OwnerState(q.client);
  channel_before = ChannelState(q.a);
  Require(q.Submit(2) == Result::Backpressure && OwnerState(q.client) == before &&
              ChannelState(q.a) == channel_before,
          "queue pressure cannot publish staged prediction");
  (void)q.Transfer();
  Require(q.Submit(2) == Result::Accepted && q.client.LastInputSequence() == 2,
          "queue retry consumes no skipped sequence");
  Pair terminal;
  const auto last = std::numeric_limits<std::uint64_t>::max();
  Require(terminal.client.Bind(last, Initial(), last) &&
              terminal.server.Bind(last, Initial(), last) &&
              terminal.server.Publish(last, last) == Result::Accepted,
          "terminal epoch/revision/tick supported");
  Take(terminal.server, CharacterSessionEventKind::Heartbeat);
  Require(terminal.client.Consume(terminal.Transfer(false)) == Result::Accepted &&
              terminal.client.ApplyCorrection(terminal.world, terminal.controller, last) ==
                  Result::Accepted,
          "terminal heartbeat accepted without numeric wrap");
  Take(terminal.client, CharacterSessionEventKind::CorrectionApplied);
  Require(terminal.server.Publish(1, last) == Result::Rejected &&
              !terminal.server.Bind(1, Initial(), 1) &&
              !terminal.client.Bind(last, Initial(), last),
          "terminal fences never downgrade");
  Pair externally_reset;
  Require(externally_reset.a.Reset(3) && externally_reset.Submit(1) == Result::EpochMismatch &&
              externally_reset.client.Consume({2, 1, {}}) == Result::EpochMismatch,
          "host violating exclusive channel ownership is detected");
}
void Allocations() {
  for (unsigned operation = 0; operation < 5; ++operation) {
    bool failed = false, succeeded = false;
    for (long point = 0; point < 128 && !succeeded; ++point) {
      Pair p;
      auto *owner = operation == 2 || operation == 3 ? &p.server : &p.client;
      auto *channel = operation == 2 || operation == 3 ? &p.b : &p.a;
      if (operation == 0 || operation == 2 || operation == 4) {
        Require(p.Submit(1) == Result::Accepted, "fault setup prediction");
        Take(p.client, CharacterSessionEventKind::Predicted);
      }
      if (operation == 2 || operation == 4)
        Require(p.server.Consume(p.Transfer()) == Result::Accepted, "fault setup pending command");
      if (operation == 4) {
        Require(p.server.ApplyCommand(1, p.world, p.controller, 1) == Result::Accepted,
                "fault setup authority");
        Take(p.server, CharacterSessionEventKind::AuthorityApplied);
        Require(p.client.Consume(p.Transfer(false)) == Result::Accepted &&
                    p.Submit(2) == Result::Accepted,
                "fault setup pending correction and replay");
        Take(p.client, CharacterSessionEventKind::Predicted);
      }
      const auto state = OwnerState(*owner);
      const auto counters = ChannelState(*channel);
      const auto *borrowed = owner->PendingInputs().data();
      auto act = [&] {
        switch (operation) {
        case 0:
          return p.client.Bind(3, Initial(), 1) ? Result::Accepted : Result::Rejected;
        case 1:
          return p.Submit(1);
        case 2:
          return p.server.ApplyCommand(1, p.world, p.controller, 1);
        case 3:
          return p.server.Publish(1, 1);
        default:
          return p.client.ApplyCorrection(p.world, p.controller, 1);
        }
      };
      bool allocation_failed = false;
      Result result = Result::Rejected;
      allocation_failure_after = point;
      try {
        result = act();
      } catch (const std::bad_alloc &) {
        allocation_failed = true;
      }
      allocation_failure_after = -1;
      if (allocation_failed) {
        failed = true;
        Require(OwnerState(*owner) == state && ChannelState(*channel) == counters &&
                    owner->PendingInputs().data() == borrowed,
                "every allocation failure preserves full state/history/fences/work/event/channel");
        Require(act() == Result::Accepted, "same request retries after allocation failure");
      } else {
        Require(result == Result::Accepted, "fault sweep eventual accepted operation");
        succeeded = true;
      }
    }
    Require(failed && succeeded, "every allocating publication path exhausted fault sweep");
  }
  Pair p;
  CharacterPredictionBuffer original;
  Require(original.Bind(2, Initial(), 1, .1, 8) &&
              original.Push(1, 0, 0, p.world, p.controller, 1).has_value(),
          "copy fixture");
  CharacterPredictionBuffer copy(original), assigned;
  Require(assigned.Bind(3, Initial(), 1, .1, 2), "copy assignment target");
  const auto target = Bits(assigned.State());
  allocation_failure_after = 0;
  bool failed = false;
  try {
    assigned = original;
  } catch (const std::bad_alloc &) {
    failed = true;
  }
  allocation_failure_after = -1;
  Require(failed && !assigned.Bind(3, Initial(), 1, .1, 2) && assigned.Pending().empty() &&
              Bits(assigned.State()) == target,
          "copy assignment has strong exception guarantee");
  assigned = original;
  for (unsigned n = 2; n <= 8; ++n) {
    allocation_failure_after = 0;
    const auto a = copy.Push(1, 0, 0, p.world, p.controller, 1);
    const auto b = assigned.Push(1, 0, 0, p.world, p.controller, 1);
    allocation_failure_after = -1;
    Require(a && b && a->command.sequence == n && b->command.sequence == n,
            "copied predictors preserve reserved configured capacity without growth");
  }
  Require(original.Pending().size() == 1 && copy.Pending().size() == 8 &&
              assigned.Pending().size() == 8 && !copy.Push(1, 0, 0, p.world, p.controller, 1),
          "independent bounded value copies");
}
void Limits() {
  Boundaries();
  Allocations();
  std::cout
      << "CHARACTER_SESSION_LIMITS roles=1 options=1 unbound=1 malformed=1 contiguous=1 "
         "future_ack=1 stale=1 event_gate=1 history=1 queue_pressure=1 retry=1 bind_allocation=1 "
         "submit_allocation=1 apply_allocation=1 publish_allocation=1 reconcile_allocation=1 "
         "strong_state=1 noalloc_consume=1 noalloc_event=1 copy_capacity=1 terminal=1\n";
}
void Hex(std::span<const std::byte> bytes) {
  for (const auto b : bytes)
    std::cout << std::hex << std::setw(2) << std::setfill('0') << std::to_integer<unsigned>(b);
  std::cout << std::dec;
}
void Wire() {
  std::uint64_t epoch{}, tick{}, revision{};
  while (std::cin >> epoch >> tick >> revision) {
    std::array<std::uint64_t, 6> bits{};
    for (auto &b : bits)
      Require(bool(std::cin >> b), "wire state bits");
    unsigned ground{}, crouched{};
    std::uint64_t body{}, x{}, z{};
    std::uint32_t flags{};
    Require(bool(std::cin >> ground >> crouched >> body >> x >> z >> flags),
            "wire identities and axes");
    CharacterState initial{{std::bit_cast<double>(bits[0]), std::bit_cast<double>(bits[1]),
                            std::bit_cast<double>(bits[2])},
                           {std::bit_cast<double>(bits[3]), std::bit_cast<double>(bits[4]),
                            std::bit_cast<double>(bits[5])},
                           static_cast<CharacterGroundState>(ground),
                           crouched != 0,
                           body};
    Pair p(4, {4, .1}, epoch, initial, revision);
    Require(p.client.Submit(std::bit_cast<double>(x), std::bit_cast<double>(z), flags,
                            p.speculative, p.controller, revision, false) == Result::Accepted,
            "wire predicted input");
    Take(p.client, CharacterSessionEventKind::Predicted);
    auto command = p.Transfer();
    Require(p.server.Consume(command) == Result::Accepted && p.server.LastInputSequence() == 0 &&
                p.server.Publish(tick, revision) == Result::Accepted,
            "wire pending input plus heartbeat");
    Take(p.server, CharacterSessionEventKind::Heartbeat);
    auto correction = p.Transfer(false);
    Require(p.client.Consume(correction) == Result::Accepted &&
                p.client.ApplyCorrection(p.world, p.controller, revision, false) ==
                    Result::Accepted,
            "wire real received same-ack reconciliation");
    Take(p.client, CharacterSessionEventKind::CorrectionApplied);
    Require(p.client.PendingInputs().size() == 1 && p.client.LastAcknowledged() == 0 &&
                Same(p.server.State(), initial) && p.server.HasPendingWork(),
            "wire fences and untouched authority");
    std::cout << "{\"command\":\"";
    Hex(command.bytes);
    std::cout << "\",\"correction\":\"";
    Hex(correction.bytes);
    std::cout << "\",\"pending\":1,\"ack\":0,\"sequence\":1}\n";
  }
}
} // namespace
int main(int argc, char **argv) {
  try {
    const std::string_view mode = argc > 1 ? argv[1] : "model";
    if (mode == "limits")
      Limits();
    else if (mode == "--wire")
      Wire();
    else {
      Require(mode == "model", "session mode");
      Model();
    }
  } catch (const std::exception &e) {
    allocation_failure_after = -1;
    std::cerr << e.what() << '\n';
    return 1;
  }
}
