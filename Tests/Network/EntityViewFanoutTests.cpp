#include "EntityViewFanoutTestData.h"
#include <bit>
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
using namespace fanout_test;
namespace {
void Model() {
  LinkPair left(7), right(8);
  Seed(left, 0);
  Seed(left, 1);
  Seed(right, 0);
  Deliver(right);
  Confirm(right);
  auto source = SmallSource(2);
  auto owners = SmallOwners(source, 7);
  const std::array offers{EntityViewFanoutOffer{&left.sender, &source, owners},
                          EntityViewFanoutOffer{&right.sender, &source, owners}};
  EntityViewFanout fanout;
  Require(fanout.Begin(1, offers) == FanoutBeginResult::Accepted && fanout.SourceBytes() == 288,
          "bounded two-peer source snapshot");
  source.entities.clear();
  owners.clear();
  Require(fanout.Pump() == FanoutPumpResult::Published && fanout.HasEvent(),
          "blocked peer produces owning attempt");
  const auto last = right.sender.LastSubmitted();
  Require(fanout.Pump() == FanoutPumpResult::Backpressure && right.sender.LastSubmitted() == last,
          "held event performs no target work");
  auto blocked = fanout.TakeEvent();
  Require(blocked && blocked->viewer == 7 && blocked->retry && blocked->attempt == 1 &&
              blocked->result.status == SnapshotSubmitResult::Backpressure,
          "blocked first peer rotates");
  auto other = Attempt(fanout);
  Require(other.viewer == 8 && !other.retry &&
              other.result.status == SnapshotSubmitResult::Accepted && fanout.Remaining() == 1 &&
              fanout.SourceBytes() == 144,
          "independent second peer progresses before blocked peer");
  auto received = Deliver(right);
  Confirm(right);
  Require(received.view.id == 3 && received.view.entities[0].fields.size() == 2 &&
              Field(received.view.entities[0], 3)->payload[0] == std::byte{3},
          "scoped private policy and confirmed initial value survive copied source");
  Deliver(left);
  Confirm(left);
  auto still = Attempt(fanout);
  Require(still.viewer == 7 && still.retry && still.attempt == 2,
          "confirmed baseline still occupies a TX slot");
  Deliver(left);
  Confirm(left);
  auto retried = Attempt(fanout);
  Require(retried.viewer == 7 && !retried.retry && retried.attempt == 3 &&
              retried.result.status == SnapshotSubmitResult::Accepted && !fanout.Remaining() &&
              !fanout.SourceBytes(),
          "actual ACK releases blocked peer for exact frozen retry");
  received = Deliver(left);
  Confirm(left);
  Require(received.view.id == 3 &&
              Field(received.view.entities[0], 1)->payload[0] == std::byte{21} &&
              Field(received.view.entities[0], 3)->payload[0] == std::byte{13},
          "frozen current source uses actual ACK2 initial value at retry");
  auto fourth = SmallSource(3);
  auto own4 = SmallOwners(fourth, 7);
  const std::array next{EntityViewFanoutOffer{&left.sender, &fourth, own4},
                        EntityViewFanoutOffer{&right.sender, &fourth, own4}};
  Require(fanout.Begin(2, next) == FanoutBeginResult::Accepted &&
              fanout.Pump() == FanoutPumpResult::Published && left.sender.LastSubmitted() == 4,
          "partial cross-peer admission");
  Require(fanout.Cancel() && fanout.HasEvent() && !fanout.Remaining() &&
              right.sender.LastSubmitted() == 3 && left.sender.LastSubmitted() == 4,
          "cancel only pending work, keep held event and admitted peer");
  Require(fanout.Begin(3, next) == FanoutBeginResult::Busy &&
              fanout.Pump() == FanoutPumpResult::Backpressure,
          "held cancelled observation keeps explicit event gate");
  auto old = fanout.TakeEvent();
  Require(old && old->cycle == 2 && old->viewer == 7 &&
              old->result.status == SnapshotSubmitResult::Accepted &&
              fanout.Begin(2, next) == FanoutBeginResult::InvalidCycle,
          "owning cancelled-cycle event and monotonic cycle fence");
  Deliver(left);
  Confirm(left);
  Require(left.receiver.Current().id == 4, "already admitted data survives scheduler cancellation");
  std::cout << "NETWORK_ENTITY_VIEW_FANOUT_MODEL peers2=1 round_robin=1 blocked_other=1 "
               "frozen_source=1 actual_ack=1 event_gate=1 cancel_partial=1 admitted_survives=1 "
               "initial_policy=1 cycle_fence=1\n";
}
struct State final {
  std::uint64_t cycle;
  std::size_t remaining, bytes;
  bool event;
  std::array<std::uint64_t, 10> peers;
  friend bool operator==(const State &, const State &) = default;
};
State Observe(const EntityViewFanout &s, const LinkPair &a, const LinkPair &b) {
  return {s.LastCycle(),
          s.Remaining(),
          s.SourceBytes(),
          s.HasEvent(),
          {a.sender.LastSubmitted(), a.sender.AcknowledgedBaseline(), a.sender.PolicySnapshots(),
           a.sender.PolicyBytes(), a.transport.a.QueuedMessages(), b.sender.LastSubmitted(),
           b.sender.AcknowledgedBaseline(), b.sender.PolicySnapshots(), b.sender.PolicyBytes(),
           b.transport.a.QueuedMessages()}};
}
void Allocations() {
  const auto source = SmallSource(0);
  const auto saved = source;
  const auto owners = SmallOwners(source, 7);
  bool began = false;
  unsigned begin_failures = 0;
  for (long point = 0; point < 1024; ++point) {
    LinkPair a(7), b(8);
    EntityViewFanout f;
    const std::array offers{EntityViewFanoutOffer{&a.sender, &source, owners},
                            EntityViewFanoutOffer{&b.sender, &source, owners}};
    const auto before = Observe(f, a, b);
    bool threw = false;
    FanoutBeginResult result{};
    allocation_failure_after = point;
    try {
      result = f.Begin(1, offers);
    } catch (const std::bad_alloc &) {
      threw = true;
    } catch (...) {
      allocation_failure_after = -1;
      throw;
    }
    allocation_failure_after = -1;
    if (!threw && result == FanoutBeginResult::Accepted) {
      began = true;
      break;
    }
    ++begin_failures;
    Require(threw && Observe(f, a, b) == before && source == saved,
            "all Begin source/ownership allocations preserve scheduler/peers/input");
    Require(f.Begin(1, offers) == FanoutBeginResult::Accepted,
            "identical Begin retries without consumed cycle");
  }
  Require(began && begin_failures > 8, "complete staged Begin allocation sweep");
  for (const bool partial : {false, true}) {
    bool pumped = false;
    unsigned pump_failures = 0;
    for (long point = 0; point < 2048; ++point) {
      LinkPair a(7), b(8);
      EntityViewFanout f;
      const std::array offers{EntityViewFanoutOffer{&a.sender, &source, owners},
                              EntityViewFanoutOffer{&b.sender, &source, owners}};
      Require(f.Begin(1, offers) == FanoutBeginResult::Accepted, "Pump allocation source seed");
      if (partial) {
        const auto accepted = Attempt(f);
        Require(accepted.viewer == 7 && accepted.result.status == SnapshotSubmitResult::Accepted,
                "first recipient already committed before later allocation failure");
      }
      auto &target = partial ? b : a;
      const auto expected_viewer = partial ? 8U : 7U;
      const auto before = Observe(f, a, b);
      bool threw = false;
      FanoutPumpResult result{};
      allocation_failure_after = point;
      try {
        result = f.Pump();
      } catch (const std::bad_alloc &) {
        threw = true;
      } catch (...) {
        allocation_failure_after = -1;
        throw;
      }
      allocation_failure_after = -1;
      if (!threw && result == FanoutPumpResult::Published) {
        auto e = f.TakeEvent();
        Require(e && e->viewer == expected_viewer && e->attempt == 1 &&
                    e->result.status == SnapshotSubmitResult::Accepted,
                "peer admission/event publication commit together");
        pumped = true;
        break;
      }
      ++pump_failures;
      Require(threw && Observe(f, a, b) == before && source == saved,
              "all Pump policy/backend/channel failures preserve attempt/event/cursor/source/peer "
              "fences");
      const auto retry = Attempt(f);
      Require(retry.viewer == expected_viewer && retry.attempt == 1 &&
                  retry.result.status == SnapshotSubmitResult::Accepted,
              "same pending target retries before cursor advances");
      Deliver(target);
      Confirm(target);
    }
    Require(pumped && pump_failures > 20,
            "complete peer policy/stream/channel Pump allocation sweep");
  }
}
void Limits() {
  LinkPair a(7), b(8);
  auto source = SmallSource(0);
  auto owners = SmallOwners(source, 7);
  const std::array offers{EntityViewFanoutOffer{&a.sender, &source, owners},
                          EntityViewFanoutOffer{&b.sender, &source, owners}};
  EntityViewFanout exact({64, 288, 2});
  Require(exact.Begin(1, offers) == FanoutBeginResult::Accepted && exact.SourceBytes() == 288,
          "exact logical source budget");
  exact.Cancel();
  EntityViewFanout short_bytes({64, 287, 2});
  const auto empty = Observe(short_bytes, a, b);
  Require(short_bytes.Begin(1, offers) == FanoutBeginResult::Capacity &&
              Observe(short_bytes, a, b) == empty,
          "one byte below complete source quota refuses atomically");
  Require(short_bytes.Begin(0, offers) == FanoutBeginResult::InvalidCycle &&
              short_bytes.Begin(1, {}) == FanoutBeginResult::InvalidOffer,
          "cycle/input admission bounds");
  auto duplicate = offers;
  duplicate[1].peer = &a.sender;
  Require(short_bytes.Begin(1, duplicate) == FanoutBeginResult::InvalidOffer,
          "duplicate peer pointer refuses");
  LinkPair same(7);
  duplicate[1].peer = &same.sender;
  Require(short_bytes.Begin(1, duplicate) == FanoutBeginResult::InvalidOffer,
          "duplicate authenticated viewer refuses");
  auto malformed = offers;
  malformed[0].source = nullptr;
  Require(short_bytes.Begin(1, malformed) == FanoutBeginResult::InvalidOffer,
          "null source refuses before copy");
  malformed = offers;
  malformed[0].ownership = {};
  Require(short_bytes.Begin(1, malformed) == FanoutBeginResult::InvalidOffer,
          "complete matching ownership required");
  auto invalid = source;
  invalid.entities[0].fields.push_back(invalid.entities[0].fields[0]);
  const std::array bad{EntityViewFanoutOffer{&a.sender, &invalid, owners}};
  Require(short_bytes.Begin(1, bad) == FanoutBeginResult::InvalidOffer,
          "duplicate input field IDs fail structural preflight");
  invalid = source;
  invalid.entities[0].fields[0].payload = Pattern(65536, 1);
  Require(short_bytes.Begin(1, bad) == FanoutBeginResult::Capacity,
          "source per-frame bound before payload copy");
  EntityViewFanout foreign;
  auto unknown = source;
  unknown.entities[0].unknown_fields.push_back({999, WireType::Bytes, {std::byte{1}}});
  const std::array semantic{EntityViewFanoutOffer{&a.sender, &unknown, owners}};
  Require(foreign.Begin(1, semantic) == FanoutBeginResult::Accepted,
          "structurally valid source staged for explicit peer semantics");
  auto rejected = Attempt(foreign);
  Require(rejected.result.status == SnapshotSubmitResult::InvalidSnapshot &&
              rejected.result.policy.error == PolicyError::UnknownField && !rejected.retry &&
              !foreign.Remaining() && a.sender.LastSubmitted() == 0,
          "default-deny peer semantic refusal is terminal and observable");
  EntityViewFanout epoch;
  const std::array single{offers[0]};
  Require(epoch.Begin(1, single) == FanoutBeginResult::Accepted && a.transport.a.Reset(2) &&
              a.sender.Reset(2),
          "peer epoch changes between scheduling and admission");
  auto stale = Attempt(epoch);
  Require(stale.source_epoch == 1 && stale.peer_epoch == 2 &&
              stale.result.status == SnapshotSubmitResult::EpochMismatch && !stale.retry &&
              a.sender.LastSubmitted() == 0,
          "stale frozen source cannot publish into a new peer epoch");
  EntityViewFanoutEvent orphan;
  {
    EntityViewFanout lifetime;
    LinkPair peer(9);
    auto s = SmallSource(0);
    const auto o = SmallOwners(s, 7);
    const std::array job{EntityViewFanoutOffer{&peer.sender, &s, o}};
    Require(lifetime.Begin(1, job) == FanoutBeginResult::Accepted, "owning event seed");
    orphan = Attempt(lifetime);
  }
  Require(orphan.viewer == 9 && orphan.source_frame == 1 &&
              orphan.result.status == SnapshotSubmitResult::Accepted,
          "scalar event outlives scheduler and borrowed peers");
  EntityViewFanout terminal;
  auto fresh = SmallSource(0);
  fresh.epoch = 2;
  const auto fresh_owners = SmallOwners(fresh, 7);
  const std::array max_job{EntityViewFanoutOffer{&a.sender, &fresh, fresh_owners}};
  Require(terminal.Begin(std::numeric_limits<std::uint64_t>::max(), max_job) ==
              FanoutBeginResult::Accepted,
          "terminal cycle identity");
  Attempt(terminal);
  Require(terminal.Begin(1, max_job) == FanoutBeginResult::InvalidCycle,
          "cycle identities never wrap");
  for (auto option : std::array{
           EntityViewFanoutOptions{0, 262144, 64}, EntityViewFanoutOptions{65, 262144, 64},
           EntityViewFanoutOptions{64, 55, 64}, EntityViewFanoutOptions{64, 4260865, 64},
           EntityViewFanoutOptions{64, 262144, 0}, EntityViewFanoutOptions{64, 262144, 65536}}) {
    bool refused = false;
    try {
      EntityViewFanout invalid_options(option);
    } catch (const std::invalid_argument &) {
      refused = true;
    }
    Require(refused, "invalid scheduler options bounded before use");
  }
  std::vector<std::unique_ptr<LinkPair>> peers;
  std::vector<EntityViewFanoutOffer> many;
  for (unsigned i = 0; i < 64; ++i) {
    peers.push_back(std::make_unique<LinkPair>(100 + i));
    many.push_back({&peers.back()->sender, &source, owners});
  }
  EntityViewFanout maximum;
  Require(maximum.Begin(1, many) == FanoutBeginResult::Accepted && maximum.Remaining() == 64 &&
              maximum.SourceBytes() == 9216,
          "exact64 distinct target sources");
  maximum.Cancel();
  Allocations();
  std::cout
      << "NETWORK_ENTITY_VIEW_FANOUT_LIMITS peers64=1 bytes=1 structural=1 semantic=1 epochs=1 "
         "owning=1 max_cycle=1 options=1 begin_allocation=1 pump_allocation=1 partial_allocation=1 "
         "channel_rollback=1\n";
}
struct Row final {
  const char *action;
  std::uint64_t cycle;
  std::size_t remaining, bytes;
  bool held;
  std::optional<EntityViewFanoutEvent> event;
  std::uint64_t left, right;
};
std::vector<Row> Trace() {
  LinkPair a(7), b(8);
  Seed(a, 0);
  Seed(a, 1);
  EntityViewFanout f({64, 262144, 2});
  std::vector<Row> rows;
  auto point = [&](const char *name, std::optional<EntityViewFanoutEvent> e = std::nullopt) {
    rows.push_back({name, f.LastCycle(), f.Remaining(), f.SourceBytes(), f.HasEvent(), e,
                    a.sender.LastSubmitted(), b.sender.LastSubmitted()});
  };
  auto source = SmallSource(2);
  auto owners = SmallOwners(source, 7);
  const std::array jobs{EntityViewFanoutOffer{&a.sender, &source, owners},
                        EntityViewFanoutOffer{&b.sender, &source, owners}};
  Require(f.Begin(1, jobs) == FanoutBeginResult::Accepted, "trace first cycle");
  point("begin");
  source.id = 99;
  Require(f.Pump() == FanoutPumpResult::Published, "trace blocked peer");
  point("held");
  Require(f.Pump() == FanoutPumpResult::Backpressure, "trace event gate");
  auto first = f.TakeEvent();
  point("retry7", first);
  point("done8", Attempt(f));
  point("exhaust7", Attempt(f));
  source.id = 3;
  auto fourth = SmallSource(3);
  auto o4 = SmallOwners(fourth, 7);
  const std::array next{EntityViewFanoutOffer{&b.sender, &fourth, o4},
                        EntityViewFanoutOffer{&a.sender, &fourth, o4}};
  Require(f.Begin(2, next) == FanoutBeginResult::Accepted, "trace second cycle");
  point("partial8", Attempt(f));
  Require(f.Cancel(), "trace cancel");
  point("cancel");
  auto empty = SmallSource(4);
  const std::array stale{EntityViewFanoutOffer{&a.sender, &source, owners},
                         EntityViewFanoutOffer{&b.sender, &empty, {}}};
  Require(f.Begin(3, stale) == FanoutBeginResult::Accepted && a.transport.a.Reset(2) &&
              a.sender.Reset(2),
          "trace new peer epoch");
  point("epoch7", Attempt(f));
  Require(f.Pump() == FanoutPumpResult::Published && f.Cancel(),
          "trace preserve held retry during cancel");
  point("cancel_held");
  point("cancel_event", f.TakeEvent());
  EntityViewFrame final{2, 1, {}};
  const std::array last{EntityViewFanoutOffer{&a.sender, &final, {}}};
  Require(f.Begin(std::numeric_limits<std::uint64_t>::max(), last) == FanoutBeginResult::Accepted,
          "trace maximum cycle");
  point("maximum", Attempt(f));
  return rows;
}
void Emit() {
  const auto rows = Trace();
  std::cout << '[';
  for (std::size_t i = 0; i < rows.size(); ++i) {
    if (i)
      std::cout << ',';
    const auto &r = rows[i];
    std::cout << "[\"" << r.action << "\"," << r.cycle << ',' << r.remaining << ',' << r.bytes
              << ',' << int(r.held) << ',' << (r.event ? r.event->viewer : 0) << ','
              << (r.event ? r.event->attempt : 0) << ','
              << (r.event ? int(r.event->result.status) : -1) << ','
              << (r.event ? int(r.event->retry) : 0) << ',' << (r.event ? r.event->source_frame : 0)
              << ',' << (r.event ? r.event->source_epoch : 0) << ','
              << (r.event ? r.event->peer_epoch : 0) << ',' << r.left << ',' << r.right << ']';
  }
  std::cout << "]\n";
}
} // namespace
int main(int argc, char **argv) {
  try {
    const std::string_view mode = argc > 1 ? argv[1] : "model";
    if (mode == "model")
      Model();
    else if (mode == "limits")
      Limits();
    else if (mode == "--trace")
      Emit();
    else
      Require(false, "unknown fanout test mode");
    return 0;
  } catch (const std::exception &e) {
    allocation_failure_after = -1;
    std::cerr << e.what() << '\n';
    return 1;
  }
}
