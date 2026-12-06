#include "RpcFanoutTestData.h"
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <limits>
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
using namespace rpc_fanout_test;
namespace {
void Model() {
  Pair first, second;
  RpcFanout scheduler;
  auto one = Call(1, 1, 50000, false, first.client), two = Call(2, 1, 0, false, first.client);
  Require(first.client.Submit(one) == RpcSubmitResult::Accepted &&
              first.client.Submit(two) == RpcSubmitResult::Accepted,
          "fill actual first peer application-ACK obligations");
  auto blocked = Call(3, 1, 50000, false, first.client),
       other = Call(101, 1, 17, false, second.client);
  const auto frozen = blocked, other_frozen = other;
  const std::array offers{RpcFanoutOffer{&first.client, 7, &blocked},
                          RpcFanoutOffer{&second.client, 8, &other}};
  const auto charge = Charge(blocked) + Charge(other);
  const auto first_state = State(first.client), second_state = State(second.client);
  Require(scheduler.Begin(10, offers) == RpcFanoutBeginResult::Accepted &&
              scheduler.SourceBytes() == charge && State(first.client) == first_state &&
              State(second.client) == second_state,
          "frozen batch deep-copy without peer admission");
  blocked = {};
  other = {};
  auto event = Attempt(scheduler);
  Require(event == Expected(10, 7, frozen, 1, 1, RpcSubmitResult::Backpressure, true),
          "blocked first exact event");
  event = Attempt(scheduler);
  Require(event == Expected(10, 8, other_frozen, 1, 1, RpcSubmitResult::Accepted) &&
              scheduler.Remaining() == 1 && scheduler.SourceBytes() == Charge(frozen),
          "round robin other peer admitted before first retry");
  Require(Deliver(second) == other_frozen, "second peer full independent frozen parameters");
  Confirm(second);
  Require(first.client.PendingCalls() == 2 && !second.client.PendingCalls(),
          "independent actual peer ACKs");
  Require(Deliver(first) == one, "first original application call");
  Confirm(first);
  event = Attempt(scheduler);
  Require(event == Expected(10, 7, frozen, 1, 2, RpcSubmitResult::Accepted) &&
              !scheduler.Remaining() && !scheduler.SourceBytes(),
          "same frozen call admitted after exact ACK");
  Require(Deliver(first) == two, "older complete call precedes frozen retry");
  Confirm(first);
  Require(Deliver(first) == frozen, "complete large frozen retry uses original source");
  Confirm(first);
  Require(scheduler.Pump() == RpcFanoutPumpResult::Empty, "no hidden work after batch");
  // Hundreds of independent actual batch admissions, immutable captured calls and owning events.
  unsigned handled = 0;
  for (std::uint64_t n = 0; n < 256; ++n) {
    auto a = Call(4 + n, 1, static_cast<std::size_t>(n % 33), false, first.client);
    auto b = Call(102 + n, 1, static_cast<std::size_t>(n % 17), false, second.client);
    const auto saved_a = a, saved_b = b;
    const std::array batch{RpcFanoutOffer{&first.client, 7, &a},
                           RpcFanoutOffer{&second.client, 8, &b}};
    Require(scheduler.Begin(11 + n, batch) == RpcFanoutBeginResult::Accepted,
            "next explicit cycle");
    a = {};
    b = {};
    Require(scheduler.Pump() == RpcFanoutPumpResult::Published, "held owning event");
    const auto state = SchedulerState(scheduler);
    allocation_failure_after = 0;
    const auto paused = scheduler.Pump();
    auto e = scheduler.TakeEvent();
    allocation_failure_after = -1;
    Require(paused == RpcFanoutPumpResult::Backpressure && e &&
                *e == Expected(11 + n, 7, saved_a, 1, 1, RpcSubmitResult::Accepted) &&
                state[0] == scheduler.LastCycle() && state[1] == scheduler.Remaining() &&
                state[2] == scheduler.SourceBytes(),
            "held event gates work and noalloc Take");
    Require(Attempt(scheduler) == Expected(11 + n, 8, saved_b, 1, 1, RpcSubmitResult::Accepted),
            "one admission per independent peer");
    Require(Deliver(first) == saved_a && Deliver(second) == saved_b,
            "all typed parameters independent owning copies");
    Confirm(first);
    Confirm(second);
    handled += 2;
  }
  Require(handled == 512, "512 real typed fanout deliveries");
  auto a = Call(260, 1, 7, false, first.client);
  const std::array batch{RpcFanoutOffer{&first.client, 7, &a}};
  Require(scheduler.Begin(1000, batch) == RpcFanoutBeginResult::Accepted && first.client.Reset(2),
          "host resets borrowed peer between pumps");
  Require(Attempt(scheduler) == Expected(1000, 7, a, 2, 1, RpcSubmitResult::EpochMismatch),
          "captured epoch rejects before admission");
  Require(!scheduler.Cancel(), "completed cycle has no remaining borrowed refs");
  std::cout << "NETWORK_RPC_FANOUT_MODEL actual_channel=1 generated_bindings=1 frozen_source=1 "
               "round_robin=1 blocked_other=1 exact_ack=1 full_parameters=1 calls512=1 "
               "held_event=1 noalloc_take=1 epoch_fence=1 independent_peers=1\n";
}
void Limits() {
  for (unsigned which = 0; which < 6; ++which) {
    RpcFanoutOptions o;
    if (which == 0)
      o.maximum_offers = 0;
    if (which == 1)
      o.maximum_offers = 65;
    if (which == 2)
      o.maximum_source_bytes = 124;
    if (which == 3)
      o.maximum_source_bytes = 4194305;
    if (which == 4)
      o.maximum_attempts = 0;
    if (which == 5)
      o.maximum_attempts = 65536;
    bool refused = false;
    try {
      RpcFanout invalid(o);
    } catch (const std::invalid_argument &) {
      refused = true;
    }
    Require(refused, "invalid scheduler bounds refuse");
  }
  Pair p;
  RpcFanout s;
  auto call = Call(1, 1, 64, false, p.client);
  const auto original = call;
  std::array<RpcFanoutOffer, 1> offers{{{&p.client, 7, &call}}};
  auto deny = [&](std::uint64_t cycle, std::span<const RpcFanoutOffer> source,
                  RpcFanoutBeginResult expected) {
    const auto before = SchedulerState(s);
    const auto peer = State(p.client);
    const auto channel = ChannelState(p.a);
    allocation_failure_after = 0;
    const auto result = s.Begin(cycle, source);
    allocation_failure_after = -1;
    Require(result == expected && SchedulerState(s) == before && State(p.client) == peer &&
                ChannelState(p.a) == channel,
            "whole noalloc refusal preflight");
  };
  deny(0, offers, RpcFanoutBeginResult::InvalidCycle);
  deny(1, {}, RpcFanoutBeginResult::InvalidOffer);
  for (unsigned fault = 0; fault < 11; ++fault) {
    call = original;
    offers[0] = {&p.client, 7, &call};
    if (fault == 0)
      offers[0].peer = nullptr;
    if (fault == 1)
      offers[0].source = nullptr;
    if (fault == 2)
      offers[0].peer_id = 0;
    if (fault == 3)
      call.id = 0;
    if (fault == 4)
      call.epoch = 0;
    if (fault == 5)
      call.registry = 0;
    if (fault == 6)
      call.method = 0;
    if (fault == 7)
      call.target.generation = 0;
    if (fault == 8)
      call.arguments.id = 2;
    if (fault == 9)
      call.arguments.fields[0].id = 0;
    if (fault == 10)
      call.arguments.fields[0].wire_type = static_cast<WireType>(255);
    deny(1, offers, RpcFanoutBeginResult::InvalidOffer);
  }
  call = original;
  offers[0] = {&p.client, 7, &call};
  call.arguments.unknown_fields.push_back(call.arguments.fields[0]);
  deny(1, offers, RpcFanoutBeginResult::InvalidOffer);
  call = original;
  call.arguments.fields.resize(257);
  deny(1, offers, RpcFanoutBeginResult::Capacity);
  call = original;
  call.arguments.fields[0].payload.resize(65440);
  deny(1, offers, RpcFanoutBeginResult::Capacity);
  call = original;
  const std::array duplicate{RpcFanoutOffer{&p.client, 7, &call},
                             RpcFanoutOffer{&p.client, 8, &call}};
  deny(1, duplicate, RpcFanoutBeginResult::InvalidOffer);
  Pair other;
  const std::array tags{RpcFanoutOffer{&p.client, 7, &call},
                        RpcFanoutOffer{&other.client, 7, &call}};
  deny(1, tags, RpcFanoutBeginResult::InvalidOffer);
  std::array<RpcFanoutOffer, 65> too_many{};
  deny(1, too_many, RpcFanoutBeginResult::Capacity);
  RpcFanout tiny({1, 125, 1});
  auto empty = original;
  empty.arguments = {empty.id, {}, {}};
  const std::array minimum{RpcFanoutOffer{&p.client, 1, &empty}};
  Require(tiny.Begin(1, minimum) == RpcFanoutBeginResult::Accepted && tiny.SourceBytes() == 125,
          "minimum exact logical charge");
  Require(Attempt(tiny).result == RpcSubmitResult::InvalidCall && !tiny.Remaining(),
          "per-peer required schema stays Submit semantics");
  RpcFanout cap({1, Charge(original) - 1, 1});
  Require(cap.Begin(1, offers) == RpcFanoutBeginResult::Capacity, "exact configured byte cap");
  // Maximum64 distinct real owners and4MiB exact canonical source bytes.
  std::vector<std::unique_ptr<Pair>> peers;
  std::vector<RpcFanoutOffer> full;
  peers.reserve(64);
  full.reserve(64);
  auto maximum = original;
  maximum.arguments.fields = {{1, WireType::Bytes, std::vector<std::byte>(65404)}};
  maximum.arguments.unknown_fields.clear();
  for (unsigned n = 0; n < 64; ++n) {
    peers.push_back(std::make_unique<Pair>());
    full.push_back({&peers.back()->client, n + 1, &maximum});
  }
  RpcFanout largest({64, 4194304, 65535});
  Require(largest.Begin(1, full) == RpcFanoutBeginResult::Accepted && largest.Remaining() == 64 &&
              largest.SourceBytes() == 4194304,
          "64 offers exact4MiB logical charge");
  allocation_failure_after = 0;
  const auto canceled = largest.Cancel();
  allocation_failure_after = -1;
  Require(canceled && !largest.SourceBytes() && !largest.Remaining(),
          "noalloc bounded source release");
  peers.clear();
  // Finite retries preserve underlying accepted work; a held event survives Cancel/destruction.
  auto first = Call(1, 1, 1, false, p.client), second = Call(2, 1, 1, false, p.client),
       blocked = Call(3, 1, 1, false, p.client);
  Require(p.client.Submit(first) == RpcSubmitResult::Accepted &&
              p.client.Submit(second) == RpcSubmitResult::Accepted,
          "fill peer obligations");
  const std::array block{RpcFanoutOffer{&p.client, 7, &blocked}};
  RpcFanout finite({1, 65536, 2});
  Require(finite.Begin(1, block) == RpcFanoutBeginResult::Accepted, "finite cycle");
  Require(Attempt(finite) == Expected(1, 7, blocked, 1, 1, RpcSubmitResult::Backpressure, true),
          "first bounded retry");
  Require(Attempt(finite) == Expected(1, 7, blocked, 1, 2, RpcSubmitResult::Backpressure, false) &&
              !finite.Remaining() && p.client.PendingCalls() == 2,
          "attempt limit never abandons peer work");
  RpcFanout canceled_owner;
  Require(canceled_owner.Begin(1, block) == RpcFanoutBeginResult::Accepted &&
              canceled_owner.Pump() == RpcFanoutPumpResult::Published,
          "owning held attempt");
  Require(canceled_owner.Cancel() && canceled_owner.HasEvent() && canceled_owner.LastCycle() == 1 &&
              !canceled_owner.SourceBytes(),
          "Cancel preserves held metadata/fence");
  allocation_failure_after = 0;
  auto held = canceled_owner.TakeEvent();
  allocation_failure_after = -1;
  Require(held && held->retry && p.client.PendingCalls() == 2,
          "owning observation not rewritten by Cancel");
  // Terminal method/direction/registry/epoch refusals are reported once, not silently retried.
  for (unsigned fault = 0; fault < 4; ++fault) {
    Pair link;
    auto bad = Call(1, 1, 1, false, link.client);
    RpcSubmitResult expected = RpcSubmitResult::UnknownMethod;
    if (fault == 0)
      bad.method = 65535;
    if (fault == 1) {
      bad.method = 12;
      expected = RpcSubmitResult::DirectionDenied;
    }
    if (fault == 2) {
      bad.registry ^= 1;
      expected = RpcSubmitResult::WrongRegistry;
    }
    if (fault == 3) {
      bad.epoch = 2;
      expected = RpcSubmitResult::EpochMismatch;
    }
    RpcFanout one;
    const std::array batch{RpcFanoutOffer{&link.client, 7, &bad}};
    Require(one.Begin(1, batch) == RpcFanoutBeginResult::Accepted &&
                Attempt(one) == Expected(1, 7, bad, 1, 1, expected) && !one.Remaining() &&
                !link.client.PendingCalls(),
            "terminal per-peer refusal once");
  }
  unsigned begin_failures = 0, pump_failures = 0;
  for (const bool pumping : {false, true}) {
    bool complete = false;
    for (long allowed = 0; allowed < 128 && !complete; ++allowed) {
      Pair link;
      RpcFanout fan;
      auto source = Call(1, 1, 1024, false, link.client);
      const std::array batch{RpcFanoutOffer{&link.client, 7, &source}};
      if (pumping)
        Require(fan.Begin(1, batch) == RpcFanoutBeginResult::Accepted, "allocation pump source");
      const auto before = SchedulerState(fan);
      const auto peer = State(link.client);
      const auto channel = ChannelState(link.a);
      allocation_failure_after = allowed;
      try {
        if (pumping) {
          const auto result = fan.Pump();
          allocation_failure_after = -1;
          Require(result == RpcFanoutPumpResult::Published, "pump exact retry");
        } else {
          const auto result = fan.Begin(1, batch);
          allocation_failure_after = -1;
          Require(result == RpcFanoutBeginResult::Accepted, "Begin exact retry");
        }
        complete = true;
      } catch (const std::bad_alloc &) {
        allocation_failure_after = -1;
        Require(SchedulerState(fan) == before && State(link.client) == peer &&
                    ChannelState(link.a) == channel && source == ReferenceCall(1, 1, 1024, false),
                "whole state/source/cursor admission rollback");
        if (pumping)
          ++pump_failures;
        else
          ++begin_failures;
      }
      if (complete) {
        if (!pumping)
          Require(fan.Pump() == RpcFanoutPumpResult::Published, "post-copy actual admission");
        const auto event = fan.TakeEvent();
        Require(event && *event == Expected(1, 7, source, 1, 1, RpcSubmitResult::Accepted),
                "same target/attempt after all failures");
        Require(Deliver(link) == source, "full source after allocation recovery");
        Confirm(link);
      }
    }
    Require(complete, "bounded fault sweep completed");
  }
  Require(begin_failures && pump_failures, "both actual fallible paths swept");
  RpcFanout terminal;
  auto last = original;
  const std::array final{
      RpcFanoutOffer{&other.client, std::numeric_limits<std::uint64_t>::max(), &last}};
  const auto max = std::numeric_limits<std::uint64_t>::max();
  Require(terminal.Begin(max, final) == RpcFanoutBeginResult::Accepted &&
              Attempt(terminal).cycle == max &&
              terminal.Begin(0, final) == RpcFanoutBeginResult::InvalidCycle &&
              terminal.Begin(max, final) == RpcFanoutBeginResult::InvalidCycle,
          "terminal cycle/tag never wrap");
  std::cout
      << "NETWORK_RPC_FANOUT_LIMITS bounds=1 offers64=1 bytes4194304=1 exact_charge=1 preflight=1 "
         "unique_peers=1 finite_attempts=1 cancel=1 owning_event=1 terminal_refusal=1 "
         "begin_allocation=1 pump_allocation=1 strong_state=1 noalloc_take=1 terminal=1\n";
}
void Hex(std::span<const std::byte> bytes) {
  for (const auto b : bytes)
    std::cout << std::hex << std::setw(2) << std::setfill('0') << std::to_integer<unsigned>(b);
  std::cout << std::dec;
}
void Wire() {
  std::uint64_t cycle{}, id{};
  unsigned blocked{}, cancel{};
  std::size_t size{};
  while (std::cin >> cycle >> id >> size >> blocked >> cancel) {
    Pair a, b;
    RpcFanout fan({2, 262144, 3});
    if (blocked) {
      auto x = Call(1, 1, 1, false, a.client), y = Call(2, 1, 1, false, a.client);
      Require(a.client.Submit(x) == RpcSubmitResult::Accepted &&
                  a.client.Submit(y) == RpcSubmitResult::Accepted,
              "wire actual blocked peer");
    }
    auto x = Call(id, 1, size, false, a.client), y = Call(id + 1, 1, size / 2, false, b.client);
    const auto frozen_x = x, frozen_y = y;
    const std::array offers{RpcFanoutOffer{&a.client, 7, &x}, RpcFanoutOffer{&b.client, 8, &y}};
    Require(fan.Begin(cycle, offers) == RpcFanoutBeginResult::Accepted, "wire batch");
    x = {};
    y = {};
    unsigned count = 0;
    while (fan.Remaining()) {
      auto event = Attempt(fan);
      const auto bytes = fan.SourceBytes();
      const auto remaining = fan.Remaining();
      std::vector<std::byte> data, ack;
      if (event.result == RpcSubmitResult::Accepted) {
        auto &link = event.peer == 7 ? a : b;
        auto message = link.Transfer();
        data = message.bytes;
        Require(link.server.Consume(message, true) == RpcConsumeResult::CallReady,
                "wire actual receipt");
        auto call = link.server.TakeCall();
        Require(call && *call == (event.peer == 7 ? frozen_x : frozen_y),
                "wire complete frozen arguments");
        ValidateGeneratedCall(*call, false, link.server);
        Require(link.server.Commit(call->epoch, call->id) == EntityEventCommitResult::Accepted,
                "wire explicit host Commit");
        auto reply = link.Transfer(false);
        ack = reply.bytes;
        Require(link.client.Consume(reply) == RpcConsumeResult::Acknowledged,
                "wire actual exact ACK");
      }
      const bool canceled = cancel && count == 0 && fan.Cancel();
      std::cout << "{\"cycle\":" << event.cycle << ",\"peer\":" << event.peer
                << ",\"id\":" << event.call_id << ",\"attempt\":" << event.attempt
                << ",\"status\":" << static_cast<unsigned>(event.result)
                << ",\"retry\":" << event.retry << ",\"remaining\":" << remaining
                << ",\"bytes\":" << bytes << ",\"cancel\":" << canceled
                << ",\"after\":" << fan.Remaining() << ",\"wire\":\"";
      Hex(data);
      std::cout << "\",\"ack\":\"";
      Hex(ack);
      std::cout << "\"}\n";
      ++count;
    }
  }
}
} // namespace
int main(int argc, char **argv) {
  try {
    const std::string_view mode = argc > 1 ? argv[1] : "model";
    if (mode == "--wire")
      Wire();
    else if (mode == "limits")
      Limits();
    else {
      Require(mode == "model", "RPC fanout mode");
      Model();
    }
    return 0;
  } catch (const std::exception &e) {
    allocation_failure_after = -1;
    std::cerr << e.what() << '\n';
    return 1;
  }
}
