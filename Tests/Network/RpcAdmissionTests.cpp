#include "RpcAdmissionTestData.h"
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
using namespace rpc_admission_test;
namespace {
RpcCall Handle(Pair &p, const ReliableMessage &message, bool forward = true) {
  auto &receiver = forward ? p.server : p.client;
  auto taken = receiver.TakeCall();
  Require(bool(taken), "owning admitted RPC Take");
  ValidateGeneratedCall(*taken, !forward, receiver);
  Require(receiver.Commit(taken->epoch, taken->id) == EntityEventCommitResult::Accepted,
          "explicit typed host handling/Commit");
  auto ack = p.Transfer(!forward);
  auto &sender = forward ? p.client : p.server;
  Require(sender.Consume(ack) == RpcConsumeResult::Acknowledged,
          "actual remote application ACK bypasses quotas");
  (void)message;
  return std::move(*taken);
}
ReliableMessage Send(Pair &p, const RpcCall &call, bool forward = true) {
  auto &sender = forward ? p.client : p.server;
  Require(sender.Submit(call) == RpcSubmitResult::Accepted, "actual admission source queue");
  return p.Transfer(forward);
}
void Limited(RpcDispatchStream &receiver, const ReliableMessage &message) {
  const auto budget = Budget(receiver);
  const auto state = State(receiver);
  allocation_failure_after = 0;
  const auto result = receiver.Consume(message, true);
  allocation_failure_after = -1;
  Require(result == RpcConsumeResult::RateLimited && Budget(receiver) == budget &&
              State(receiver) == state,
          "noalloc rate refusal preserves full budget-clock-counters/stream and exact input");
}
void Model() {
  Pair p;
  Require(p.client.RegistryHash() == Registry && p.server.RegistryHash() == Registry &&
              p.client.AdmissionRules().empty() && p.server.AdmissionRules().size() == 2 &&
              p.server.AdmissionRules()[0].method == 0 && p.server.AdmissionRules()[1].method == 31,
          "local copied sorted admission policy excludes registry identity/old constructor remains "
          "unlimited");
  std::uint64_t bytes = 0;
  unsigned limited = 0;
  for (std::uint64_t id = 1; id <= 512; ++id) {
    auto source = Call(id, 1, id == 1 ? 50000 : static_cast<std::size_t>(id % 33), false, p.client);
    auto message = Send(p, source);
    Require(message.bytes == ReferenceWire(source),
            "independent complete unchanged nested RPC wire");
    if (id > 1) {
      Limited(p.server, message);
      ++limited;
    }
    const auto before_channel = ChannelState(p.b);
    Require(p.server.AdvanceAdmissionClock((id - 1) * 500) && ChannelState(p.b) == before_channel,
            "explicit admission clock never advances channel/IO");
    if (id % 2) {
      const auto budget = Budget(p.server);
      allocation_failure_after = 0;
      const auto denied = p.server.Consume(message);
      allocation_failure_after = -1;
      Require(denied == RpcConsumeResult::OwnershipDenied && Budget(p.server) == budget,
              "ownership refusal never charges quota");
    }
    Require(p.server.Consume(message, true) == RpcConsumeResult::CallReady &&
                p.server.Commit(1, id) == EntityEventCommitResult::InvalidState,
            "debit after admission but before explicit host Take");
    bytes += message.bytes.size();
    const auto state = *p.server.AdmissionState(0);
    Require(state.admitted_calls == id && state.admitted_bytes == bytes &&
                state.call_credits == 0 && p.server.AdmissionState(31)->admitted_calls == id / 2,
            "exact aggregate/method wire-byte and call charges once");
    const auto budget = Budget(p.server);
    allocation_failure_after = 0;
    const auto stale = p.server.Consume(message, true);
    allocation_failure_after = -1;
    Require(stale == RpcConsumeResult::StaleCall && Budget(p.server) == budget,
            "stale complete frames never recharge/redebit");
    Require(Handle(p, message) == source, "full typed values survive quota gate");
  }
  Require(limited == 511, "all new frames retained for exact caller-clock retry");
  const auto held = *p.server.AdmissionState(0);
  const auto before = Budget(p.server);
  Require(!p.server.AdvanceAdmissionClock(0) && Budget(p.server) == before &&
              p.server.AdvanceAdmissionClock(before.clock) && Budget(p.server) == before,
          "backward rejects/equal clock noops");
  const auto maximum = std::numeric_limits<std::uint64_t>::max();
  allocation_failure_after = 0;
  const auto advanced = p.server.AdvanceAdmissionClock(maximum);
  allocation_failure_after = -1;
  Require(advanced && p.server.AdmissionState(0)->call_credits == 1 &&
              p.server.AdmissionState(0)->byte_credits == 65536 &&
              p.server.AdmissionState(0)->call_fraction == 0 &&
              p.server.AdmissionState(31)->call_fraction == 0 && held.admitted_calls == 512,
          "MAX elapsed saturation and owning scalar snapshots");
  const auto last = Budget(p.server);
  Require(!p.server.Reset(1) && Budget(p.server) == last, "failed reset preserves all quota state");
  Require(p.client.Reset(2) && p.server.Reset(2) && !p.server.AdmissionClock() &&
              p.server.AdmissionState(0)->admitted_calls == 0 &&
              p.server.AdmissionState(0)->call_credits == 1 &&
              p.server.AdmissionState(31)->call_credits == 1 && p.server.RegistryHash() == Registry,
          "newer channel-first epoch refills/reset clock-stats without registry changes");
  std::cout << "NETWORK_RPC_ADMISSION_MODEL actual_channel=1 generated_bindings=1 "
               "registry_unchanged=1 calls512=1 full_wire_charge=1 aggregate_method=1 "
               "caller_clock=1 noalloc_refusal=1 same_input_retry=1 ownership=1 stale_nocharge=1 "
               "exact_ack=1 max_clock=1 epoch_reset=1 owning_state=1\n";
}
void Limits() {
  Pair base;
  const auto original_rules = std::vector<RpcAdmissionRule>(Rules().begin(), Rules().end());
  for (unsigned fault = 0; fault < 10; ++fault) {
    auto rules = original_rules;
    if (fault == 0)
      rules[0].calls.per_second = 0;
    if (fault == 1)
      rules[0].calls.per_second = 65536;
    if (fault == 2)
      rules[0].calls.burst = 0;
    if (fault == 3)
      rules[0].calls.burst = 65536;
    if (fault == 4)
      rules[0].bytes.per_second = 0;
    if (fault == 5)
      rules[0].bytes.per_second = 4194305;
    if (fault == 6)
      rules[0].bytes.burst = 124;
    if (fault == 7)
      rules[0].bytes.burst = 4194305;
    if (fault == 8)
      rules[0].method = 65535;
    if (fault == 9)
      rules[0].method = 0;
    const auto channel = ChannelState(base.a);
    bool refused = false;
    try {
      RpcDispatchStream invalid(base.a, RpcRole::Client, Methods(), Options(), rules);
    } catch (const std::invalid_argument &) {
      refused = true;
    }
    Require(refused && ChannelState(base.a) == channel,
            "invalid admission bounds/scopes/duplicates preserve borrowed channel");
  }
  auto rules = original_rules;
  rules.resize(66);
  bool refused = false;
  try {
    RpcDispatchStream invalid(base.a, RpcRole::Client, Methods(), Options(), rules);
  } catch (const std::invalid_argument &) {
    refused = true;
  }
  Require(refused, "66rules refuse before copying");
  std::vector<RpcMethod> methods;
  std::vector<RpcAdmissionRule> maximum;
  for (unsigned n = 1; n <= 64; ++n) {
    methods.push_back(
        {static_cast<std::uint16_t>(n), RpcDirection::Both, false, 1, ActionCodec::Schema()});
    maximum.push_back({static_cast<std::uint16_t>(n), {65535, 65535}, {4194304, 4194304}});
  }
  maximum.push_back({0, {65535, 65535}, {4194304, 4194304}});
  RpcDispatchStream all(base.a, RpcRole::Client, methods, Options(), maximum);
  const auto *borrowed = all.AdmissionRules().data();
  maximum.clear();
  Require(all.AdmissionRules().size() == 65 && all.AdmissionRules()[0].method == 0 &&
              all.AdmissionRules()[64].method == 64 &&
              all.AdmissionState(64)->call_credits == 65535 &&
              all.AdmissionState(64)->byte_credits == 4194304 && !all.AdmissionState(65535),
          "65 copied unique sorted immutable rules/extreme valid caps");
  Require(all.AdvanceAdmissionClock(std::numeric_limits<std::uint64_t>::max()) &&
              all.AdmissionRules().data() == borrowed && all.AdmissionState(64)->call_fraction == 0,
          "full buckets discard arbitrarily large idle credit");
  // Fractional calls hit the exact integer-millisecond ceiling, not a rounded floating rate.
  const std::array fractional{RpcAdmissionRule{0, {3, 1}, {4194304, 4194304}}};
  Pair f(fractional);
  const auto first = Call(1, 1, 0, false, f.client);
  auto one = Send(f, first);
  Require(f.server.Consume(one, true) == RpcConsumeResult::CallReady, "fraction first admission");
  (void)Handle(f, one);
  const auto second = Call(2, 1, 0, false, f.client);
  auto two = Send(f, second);
  Require(f.server.AdvanceAdmissionClock(333) && f.server.AdmissionState(0)->call_credits == 0 &&
              f.server.AdmissionState(0)->call_fraction == 999,
          "999thousandths credit");
  Limited(f.server, two);
  Require(f.server.AdvanceAdmissionClock(334) && f.server.AdmissionState(0)->call_credits == 1 &&
              !f.server.AdmissionState(0)->call_fraction &&
              f.server.Consume(two, true) == RpcConsumeResult::CallReady,
          "exact334ms call eligibility and excess saturation");
  (void)Handle(f, two);
  Require(f.server.AdvanceAdmissionClock(667) && f.server.AdmissionState(0)->call_fraction == 999 &&
              !f.server.AdmissionState(0)->call_credits,
          "elapsed fractions accumulate without idle bank");
  // Byte refill is independent of call credits and charges full NRE1/RPC/nested PRSN bytes.
  Pair plain(std::span<const RpcAdmissionRule>{});
  // ID2 has a longer UTF-8 text field; size the first body so its full wire burst covers both.
  auto small1 = Call(1, 1, 16, false, plain.client), small2 = Call(2, 1, 0, false, plain.client);
  const auto cost1 = ReferenceWire(small1).size(), cost2 = ReferenceWire(small2).size();
  Require(cost2 <= cost1, "independent fixture byte boundary");
  const std::array byte_rules{
      RpcAdmissionRule{0, {65535, 65535}, {37, static_cast<std::uint32_t>(cost1)}}};
  Pair b(byte_rules);
  auto m1 = Send(b, small1);
  Require(b.server.Consume(m1, true) == RpcConsumeResult::CallReady &&
              !b.server.AdmissionState(0)->byte_credits,
          "full first wire debit");
  (void)Handle(b, m1);
  auto m2 = Send(b, small2);
  const auto needed = (cost2 * 1000 + 36) / 37;
  Require(b.server.AdvanceAdmissionClock(needed - 1), "byte boundary before ceiling");
  Limited(b.server, m2);
  Require(b.server.AdvanceAdmissionClock(needed) &&
              b.server.Consume(m2, true) == RpcConsumeResult::CallReady,
          "exact byte ceiling eligibility");
  (void)Handle(b, m2);
  // A method-specific bucket cannot spend another method's unlimited allowance.
  const std::array only_method{RpcAdmissionRule{31, {1, 1}, {65536, 65536}}};
  Pair specific(only_method);
  for (std::uint64_t id = 1; id <= 3; ++id) {
    auto call = Call(id, 1, 0, false, specific.client);
    auto message = Send(specific, call);
    Require(specific.server.Consume(message, true) == RpcConsumeResult::CallReady,
            "unlisted methods remain unlimited");
    (void)Handle(specific, message);
  }
  auto fourth = Call(4, 1, 0, false, specific.client);
  auto blocked = Send(specific, fourth);
  Limited(specific.server, blocked);
  Require(!specific.server.AdmissionState(0) &&
              specific.server.AdmissionState(31)->admitted_calls == 1,
          "only matching method charged");
  Require(specific.server.AdvanceAdmissionClock(1000) &&
              specific.server.Consume(blocked, true) == RpcConsumeResult::CallReady,
          "specific method exact refill");
  (void)Handle(specific, blocked);
  // Both peers have exhausted receive quota; ACK must retire TX while an incoming call is untaken.
  Pair duplex(Rules(), Rules());
  auto forward = Call(1, 1, 64, false, duplex.client),
       reverse = Call(1, 1, 64, true, duplex.server);
  auto incoming = Send(duplex, forward);
  Require(duplex.server.Consume(incoming, true) == RpcConsumeResult::CallReady &&
              duplex.server.HasCall(),
          "untaken admitted call holds application obligation");
  auto returning = Send(duplex, reverse, false);
  Require(duplex.client.Consume(returning, true) == RpcConsumeResult::CallReady,
          "reverse budget used");
  auto taken = duplex.client.TakeCall();
  Require(taken && *taken == reverse &&
              duplex.client.Commit(1, 1) == EntityEventCommitResult::Accepted,
          "explicit reverse handling");
  const auto quota = Budget(duplex.server);
  auto ack = duplex.Transfer();
  allocation_failure_after = 0;
  const auto retired = duplex.server.Consume(ack);
  allocation_failure_after = -1;
  Require(retired == RpcConsumeResult::Acknowledged && duplex.server.HasCall() &&
              !duplex.server.PendingCalls() && Budget(duplex.server) == quota,
          "ACK progresses with empty credits and untaken call/no quota charge");
  auto call = duplex.server.TakeCall();
  Require(call && *call == forward &&
              duplex.server.Commit(1, 1) == EntityEventCommitResult::Accepted,
          "host finishes held call once");
  auto reply = duplex.Transfer(false);
  Require(duplex.client.Consume(reply) == RpcConsumeResult::Acknowledged,
          "quota-free exact final ACK");
  // Generic schema acceptance still charges when the host rejects typed Boolean semantics.
  Pair semantic;
  auto invalid = Call(1, 1, 0, false, semantic.client);
  invalid.arguments.fields[2].payload = {std::byte{2}};
  auto message = Send(semantic, invalid);
  Require(semantic.server.Consume(message, true) == RpcConsumeResult::CallReady,
          "generic schema admits before host typed policy");
  auto owned = semantic.server.TakeCall();
  ActionCodec::Value output = Action(999, 7);
  const auto previous = output;
  Require(owned &&
              Decode(semantic.server, *owned, output) == GeneratedCodecResult::InvalidSnapshot &&
              Same(output, previous),
          "typed rejection before effects preserves output");
  Require(semantic.server.Commit(1, 1) == EntityEventCommitResult::Accepted &&
              semantic.server.AdmissionState(0)->admitted_calls == 1 &&
              !semantic.server.AdmissionState(0)->call_credits,
          "intentional typed rejection/Commit never refunds admission credit");
  auto semantic_ack = semantic.Transfer(false);
  Require(semantic.client.Consume(semantic_ack) == RpcConsumeResult::Acknowledged,
          "rejection handled ACK explicit");
  auto next = Call(2, 1, 0, false, semantic.client);
  auto waiting = Send(semantic, next);
  Limited(semantic.server, waiting);
  // Security/identity/schema refusals win over exhausted rates and never charge.
  for (unsigned fault = 0; fault < 5; ++fault) {
    auto bad = next;
    if (fault == 0)
      bad.registry ^= 1;
    if (fault == 1)
      bad.method = 65535;
    if (fault == 2)
      bad.method = 12;
    if (fault == 3)
      bad.epoch = 2;
    ReliableMessage raw{bad.epoch, 17, ReferenceWire(bad)};
    if (fault == 4)
      Put(raw.bytes, 101, 99, 4);
    const auto before = Budget(semantic.server);
    allocation_failure_after = 0;
    const auto result = semantic.server.Consume(raw, true);
    allocation_failure_after = -1;
    const std::array expected{RpcConsumeResult::WrongRegistry, RpcConsumeResult::UnknownMethod,
                              RpcConsumeResult::DirectionDenied, RpcConsumeResult::EpochMismatch,
                              RpcConsumeResult::ArgumentsRejected};
    Require(result == expected[fault] && Budget(semantic.server) == before,
            "full preflight precedes noalloc quota check");
  }
  unsigned constructor_failures = 0, receive_failures = 0;
  for (const bool constructing : {true, false}) {
    bool complete = false;
    for (long allowed = 0; allowed < 128 && !complete; ++allowed) {
      Pair p;
      auto source = Call(1, 1, 1024, false, p.client);
      auto input = Send(p, source);
      const auto before = Budget(p.server);
      const auto state = State(p.server);
      const auto channel = ChannelState(p.b);
      allocation_failure_after = allowed;
      try {
        if (constructing) {
          RpcDispatchStream candidate(p.b, RpcRole::Server, Methods(), Options(), Rules());
          allocation_failure_after = -1;
          Require(candidate.AdmissionRules().size() == 2 && candidate.RegistryHash() == Registry,
                  "successful copied rule constructor");
        } else {
          const auto result = p.server.Consume(input, true);
          allocation_failure_after = -1;
          Require(result == RpcConsumeResult::CallReady &&
                      p.server.AdmissionState(0)->admitted_calls == 1 &&
                      p.server.AdmissionState(31)->admitted_calls == 0,
                  "debit only after last fallible gate");
          Require(Handle(p, input) == source, "exact typed receive after allocation sweep");
        }
        complete = true;
      } catch (const std::bad_alloc &) {
        allocation_failure_after = -1;
        Require(Budget(p.server) == before && State(p.server) == state &&
                    ChannelState(p.b) == channel && input.bytes == ReferenceWire(source),
                "all quota-clock-counters/stream/channel/input unchanged on allocation failure");
        if (constructing)
          ++constructor_failures;
        else
          ++receive_failures;
      }
    }
    Require(complete, "bounded allocation sweep completed");
  }
  Require(constructor_failures && receive_failures,
          "both real constructor/receive fallible paths exercised");
  std::cout << "NETWORK_RPC_ADMISSION_LIMITS rules65=1 copied_rules=1 bounds=1 fractional=1 "
               "byte_ceiling=1 method_isolation=1 ack_unblocked=1 typed_reject_charged=1 "
               "preflight_priority=1 constructor_allocation=1 receive_allocation=1 strong_state=1 "
               "noalloc_refusal=1 max_clock=1\n";
}
void Hex(std::span<const std::byte> bytes) {
  for (const auto b : bytes)
    std::cout << std::hex << std::setw(2) << std::setfill('0') << std::to_integer<unsigned>(b);
  std::cout << std::dec;
}
void PrintState(const RpcAdmissionState &state) {
  std::cout << '[' << state.call_credits << ',' << state.byte_credits << ',' << state.call_fraction
            << ',' << state.byte_fraction << ',' << state.admitted_calls << ','
            << state.admitted_bytes << ']';
}
void Wire() {
  std::uint32_t cr{}, cb{}, br{}, bb{}, mr{}, mb{}, mbr{}, mbb{};
  std::uint64_t t1{}, t2{};
  std::size_t size{};
  while (std::cin >> cr >> cb >> br >> bb >> mr >> mb >> mbr >> mbb >> t1 >> t2 >> size) {
    const std::array rules{RpcAdmissionRule{31, {mr, mb}, {mbr, mbb}},
                           RpcAdmissionRule{0, {cr, cb}, {br, bb}}};
    Pair p(rules);
    auto first = Call(2, 1, 0, false, p.client);
    auto one = Send(p, first);
    auto second = Call(4, 1, size, false, p.client);
    std::optional<ReliableMessage> two;
    for (unsigned phase = 0; phase < 3; ++phase) {
      if (phase == 1)
        two = Send(p, second);
      const auto advanced = p.server.AdvanceAdmissionClock(phase == 0 ? 0 : phase == 1 ? t1 : t2);
      const auto &input = phase == 0 ? one : *two;
      const auto result = p.server.Consume(input, true);
      std::vector<std::byte> ack;
      if (result == RpcConsumeResult::CallReady) {
        auto call = p.server.TakeCall();
        Require(call && *call == (phase == 0 ? first : second), "wire full actual admitted args");
        ValidateGeneratedCall(*call, false, p.server);
        Require(p.server.Commit(1, call->id) == EntityEventCommitResult::Accepted,
                "wire explicit host Commit");
        auto reply = p.Transfer(false);
        ack = reply.bytes;
        Require(p.client.Consume(reply) == RpcConsumeResult::Acknowledged, "wire actual exact ACK");
      } else if (result == RpcConsumeResult::RateLimited)
        Limited(p.server, input);
      else
        Require(result == RpcConsumeResult::StaleCall, "wire explicit replay status");
      std::cout << "{\"phase\":" << phase << ",\"advanced\":" << advanced
                << ",\"clock\":" << p.server.AdmissionClock()
                << ",\"status\":" << static_cast<unsigned>(result) << ",\"global\":";
      PrintState(*p.server.AdmissionState(0));
      std::cout << ",\"method\":";
      PrintState(*p.server.AdmissionState(31));
      std::cout << ",\"pending\":" << p.client.PendingCalls() << ",\"wire\":\"";
      Hex(input.bytes);
      std::cout << "\",\"ack\":\"";
      Hex(ack);
      std::cout << "\"}\n";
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
      Require(mode == "model", "RPC admission mode");
      Model();
    }
    return 0;
  } catch (const std::exception &e) {
    allocation_failure_after = -1;
    std::cerr << e.what() << '\n';
    return 1;
  }
}
