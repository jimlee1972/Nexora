#include "PeerViewStreamTestData.h"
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
using namespace peer_stream_test;
namespace {
struct TraceRow final {
  const char *action;
  std::array<std::int64_t, 8> values;
};
std::vector<TraceRow> Trace() {
  PeerPair pair;
  std::vector<TraceRow> rows;
  auto point = [&](const char *action) {
    const auto &s = pair.sender;
    const auto *confirmed = s.AcknowledgedView();
    Require(s.Viewer() == 7 &&
                s.PolicySnapshots() == s.PendingSnapshots() + (s.AcknowledgedBaseline() ? 1U : 0U),
            "policy/TX/actual ACK cache invariants at every trace step");
    rows.push_back(
        {action,
         {static_cast<std::int64_t>(s.Epoch()), static_cast<std::int64_t>(s.LastSubmitted()),
          static_cast<std::int64_t>(s.AcknowledgedBaseline()),
          static_cast<std::int64_t>(s.PolicySnapshots()),
          static_cast<std::int64_t>(s.PolicyBytes()),
          confirmed ? static_cast<std::int64_t>(confirmed->view.id) : 0,
          confirmed ? static_cast<std::int64_t>(Initial(s)) : -1,
          static_cast<std::int64_t>(pair.receiver.Current().id)}});
  };
  point("initial");
  Require(Submit(pair, SmallSource(0)).status == SnapshotSubmitResult::Accepted,
          "first owned policy candidate");
  point("submit1");
  auto first = Receive(pair);
  Require(first.view.id == 1 && pair.sender.AcknowledgedView() == nullptr,
          "data application does not manufacture ACK cache");
  point("receive1");
  Ack(pair);
  Require(Initial(pair.sender) == 3, "first actual initial confirmation");
  point("ack1");
  Require(Submit(pair, SmallSource(1)).status == SnapshotSubmitResult::Accepted,
          "second candidate");
  point("submit2");
  Require(Submit(pair, SmallSource(2)).status == SnapshotSubmitResult::Accepted &&
              Initial(pair.sender) == 3,
          "third candidate uses actual ACK, never unconfirmed second");
  point("submit3");
  Require(Submit(pair, SmallSource(3)).status == SnapshotSubmitResult::Backpressure &&
              pair.sender.LastSubmitted() == 3,
          "full metadata/TX slots preserve source fence");
  point("backpressure4");
  Receive(pair);
  Ack(pair);
  Require(pair.sender.AcknowledgedView()->view.id == 2 && Initial(pair.sender) == 3,
          "ACK2 prunes old confirmed candidate and keeps later pending");
  point("ack2");
  Require(pair.sender.AbandonPending() && pair.sender.NeedsFullSnapshot() &&
              pair.sender.LastSubmitted() == 3,
          "retire unconfirmed metadata without resetting source fence");
  point("abandon");
  Receive(pair);
  Ack(pair, SnapshotConsumeResult::Ignored);
  Require(pair.sender.AcknowledgedBaseline() == 2, "late retired ACK cannot revive profile");
  point("late3");
  Require(Submit(pair, SmallSource(3)).status == SnapshotSubmitResult::Accepted,
          "identical backpressured source retries after retirement");
  point("submit4");
  Receive(pair);
  point("receive4");
  Ack(pair);
  point("ack4");
  Require(pair.transport.a.Reset(2) && pair.transport.b.Reset(2) && pair.sender.Reset(2) &&
              pair.receiver.Reset(2),
          "coordinated channel-first owner epoch reset");
  point("reset2");
  auto fresh = SmallSource(0);
  fresh.epoch = 2;
  Require(Submit(pair, fresh).status == SnapshotSubmitResult::Accepted &&
              pair.sender.AcknowledgedView() == nullptr,
          "fresh epoch starts empty actual-confirmation cache");
  point("submit_new1");
  Require(first.epoch == 1 && first.view.id == 1 &&
              first.view.entities[0].fields[2].payload[0] == std::byte{3},
          "old owning event survives cache pruning and epoch reset");
  return rows;
}
void Model() {
  const auto rows = Trace();
  Require(rows.size() == 15, "complete independent policy cache trace");
  PeerPair pair;
  Require(Submit(pair, SmallSource(0)).status == SnapshotSubmitResult::Accepted &&
              pair.receiver.Consume(pair.transport.Transfer()) ==
                  SnapshotConsumeResult::SnapshotReady &&
              pair.receiver.Current().id == 0,
          "actual decoder ACK remains separate from application pump");
  Ack(pair);
  Require(pair.sender.AcknowledgedView()->view.id == 1 &&
              pair.receiver.PumpViews() == EntityViewPumpResult::Published,
          "actual confirmation before explicit data application");
  Require(Submit(pair, SmallSource(1)).status == SnapshotSubmitResult::Accepted &&
              pair.receiver.Consume(pair.transport.Transfer()) ==
                  SnapshotConsumeResult::SnapshotReady &&
              pair.receiver.PumpViews() == EntityViewPumpResult::Backpressure,
          "held owning event backpressures application only");
  Ack(pair);
  Require(pair.sender.AcknowledgedView()->view.id == 2 && pair.receiver.Current().id == 1,
          "policy ACK cache progresses while application event is held");
  Require(pair.receiver.AbandonPending(), "RX/application owner survives TX-only abandon");
  auto first = pair.receiver.TakeEvent();
  Require(first && first->view.id == 1 &&
              pair.receiver.PumpViews() == EntityViewPumpResult::Published,
          "held backend view publishes after owning event release");
  auto second = pair.receiver.TakeEvent();
  Require(second && second->view.id == 2 && pair.receiver.Current().id == 2,
          "second complete owning event");
  EntityViewStreamEvent orphan;
  {
    PeerPair owned;
    Require(Submit(owned, SmallSource(0)).status == SnapshotSubmitResult::Accepted,
            "owning lifetime source");
    orphan = Receive(owned);
    Ack(owned);
  }
  Require(orphan.view.id == 1 && orphan.view.entities.size() == 1,
          "event outlives peer owner/channel/transport");
  std::cout << "NETWORK_PEER_VIEW_STREAM_MODEL actual_ack=1 internal_cache=1 unconfirmed=1 "
               "slot_backpressure=1 prune=1 abandon=1 late_ack=1 reset=1 app_separate=1 owning=1\n";
}
struct Observation final {
  std::array<std::uint64_t, 14> values;
  PeerEntityView confirmed;
  friend bool operator==(const Observation &, const Observation &) = default;
};
Observation Observe(const PeerPair &pair) {
  const auto &s = pair.sender;
  return {{s.Epoch(), s.LastSubmitted(), s.AcknowledgedBaseline(), s.PolicySnapshots(),
           s.PolicyBytes(), s.PendingSnapshots(), s.TransmitBytes(), s.ReceiveBytes(),
           s.HistoryIndices(), s.Current().id, pair.transport.a.QueuedMessages(),
           pair.transport.a.QueuedBytes(), s.NeedsFullSnapshot(), s.HasPendingView()},
          s.AcknowledgedView() ? *s.AcknowledgedView() : PeerEntityView{}};
}
void AllocationRollback() {
  bool complete = false;
  unsigned failures = 0;
  for (long point = 0; point < 2048; ++point) {
    PeerPair pair;
    Require(Submit(pair, SmallSource(0)).status == SnapshotSubmitResult::Accepted,
            "rollback confirmed seed");
    Receive(pair);
    Ack(pair);
    const auto source = SmallSource(1), saved_source = source;
    const auto ownership = SmallOwners(source, 7);
    const auto before = Observe(pair);
    PeerEntityViewSubmitResult result;
    bool threw = false;
    allocation_failure_after = point;
    try {
      result = pair.sender.Submit(source, ownership);
    } catch (const std::bad_alloc &) {
      threw = true;
    } catch (...) {
      allocation_failure_after = -1;
      throw;
    }
    allocation_failure_after = -1;
    if (!threw && result.status == SnapshotSubmitResult::Accepted) {
      Require(pair.sender.LastSubmitted() == 2 && pair.sender.PolicySnapshots() == 2 &&
                  pair.sender.AcknowledgedBaseline() == 1 && Initial(pair.sender) == 3,
              "backend admission and reserved metadata publication commit together");
      complete = true;
      break;
    }
    ++failures;
    Require(threw && Observe(pair) == before && source == saved_source,
            "all policy/backend/channel allocation failures preserve complete owner state");
    Require(pair.sender.Submit(source, ownership).status == SnapshotSubmitResult::Accepted,
            "same source/ownership retry after allocation exception");
    Receive(pair);
    Ack(pair);
    Require(pair.sender.AcknowledgedBaseline() == 2 && pair.sender.PolicySnapshots() == 1,
            "retried actual wire and cache ACK remain consistent");
  }
  Require(
      complete && failures > 20,
      "all policy/canonical/snapshot/channel allocation stages swept before metadata publication");
}
void Limits() {
  auto options = PeerOptions();
  options.stream.views.maximum_bytes = 512;
  options.stream.views.maximum_entities = 1;
  options.stream.snapshots.maximum_wire_bytes = 512;
  options.stream.snapshots.maximum_transmit_snapshots = 8;
  options.maximum_policy_bytes = 1088;
  PeerPair bytes(options);
  auto big = [](unsigned index) {
    auto view = SmallSource(index);
    view.entities[0].fields[0].payload = Pattern(320, index + 1);
    return view;
  };
  Require(Submit(bytes, big(0)).status == SnapshotSubmitResult::Accepted &&
              Submit(bytes, big(1)).status == SnapshotSubmitResult::Accepted &&
              bytes.sender.PolicyBytes() == 926,
          "separate logical NEV1/identity/ownership byte charges");
  const auto full = Observe(bytes);
  Require(Submit(bytes, big(2)).status == SnapshotSubmitResult::Backpressure &&
              Observe(bytes) == full,
          "policy byte quota refuses before backend/channel/fence publication");
  Receive(bytes);
  Ack(bytes);
  Require(Submit(bytes, big(2)).status == SnapshotSubmitResult::Backpressure,
          "confirmed baseline still occupies byte quota");
  Receive(bytes);
  Ack(bytes);
  Require(bytes.sender.PolicyBytes() == 463 &&
              Submit(bytes, big(2)).status == SnapshotSubmitResult::Accepted,
          "ACK pruning releases exact metadata bytes for retry");
  Receive(bytes);
  Ack(bytes);
  Require(Initial(bytes.sender) == 13,
          "new submission uses exact ACK2 initial value from unconfirmed batch");
  PeerPair invalid;
  const auto before = Observe(invalid);
  auto source = SmallSource(0);
  const auto missing = invalid.sender.Submit(source, {});
  Require(missing.status == SnapshotSubmitResult::InvalidSnapshot &&
              missing.policy.error == PolicyError::InvalidOwnership && Observe(invalid) == before,
          "complete ownership refusal preserves new owner");
  source.entities[0].unknown_fields.push_back({999, WireType::Bytes, {std::byte{1}}});
  Require(Submit(invalid, source).policy.error == PolicyError::UnknownField &&
              Observe(invalid) == before,
          "foreign input cannot bypass owned policy");
  source = SmallSource(0);
  source.epoch = 2;
  Require(Submit(invalid, source).status == SnapshotSubmitResult::EpochMismatch &&
              Observe(invalid) == before,
          "source epoch fence before allocation/publication");
  Require(!invalid.sender.Reset(2) && !invalid.sender.Reset(1) && Observe(invalid) == before,
          "wrong reset leaves complete cache/backend/channel state");
  Require(invalid.transport.a.Reset(2), "channel-first mismatch stage");
  const auto mismatch = Observe(invalid);
  Require(Submit(invalid, SmallSource(0)).status == SnapshotSubmitResult::EpochMismatch &&
              !invalid.sender.AbandonPending() &&
              invalid.sender.PumpViews() == EntityViewPumpResult::EpochMismatch &&
              Observe(invalid) == mismatch,
          "channel epoch mismatch preserves old owner observations");
  Require(invalid.sender.Reset(2) && invalid.sender.Viewer() == 7 &&
              invalid.sender.PolicyBytes() == 0,
          "valid reset keeps immutable authenticated-host viewer");
  Portable channel;
  auto rejects = [&](const ReplicationSchema &schema,
                     std::span<const EntityViewFieldPolicy> policies, ConnectionID viewer,
                     PeerEntityViewStreamOptions config = PeerOptions()) {
    bool rejected = false;
    try {
      PeerEntityViewReplicationStream owner(channel.a, schema, policies, viewer, config);
    } catch (const std::invalid_argument &) {
      rejected = true;
    }
    Require(rejected && channel.a.QueuedMessages() == 0,
            "bounded constructor refusal before channel admission");
  };
  const auto schema = PolicySchema();
  const auto rules = Rules();
  rejects(schema, rules, 0);
  rejects(schema, {}, 7);
  auto bad = rules;
  bad[1].field = 1;
  rejects(schema, bad, 7);
  bad = rules;
  bad[0].owner_only = true;
  rejects(schema, bad, 7);
  auto bound = PeerOptions();
  bound.maximum_policy_bytes = 133151;
  rejects(schema, rules, 7, bound);
  bound.maximum_policy_bytes = 262145;
  rejects(schema, rules, 7, bound);
  bound = PeerOptions();
  bound.stream.snapshots.maximum_transmit_snapshots = 1;
  rejects(schema, rules, 7, bound);
  bound = PeerOptions();
  bound.stream.views.maximum_bytes = 105;
  rejects(schema, rules, 7, bound);
  bound = PeerOptions();
  bound.maximum_policy_bytes = 133152;
  {
    PeerEntityViewReplicationStream exact(channel.a, schema, rules, 7, bound);
    Require(exact.PolicyBytes() == 0, "exact conservative two-profile metadata bound");
  }
  PeerPair final_epoch;
  Require(final_epoch.transport.a.Reset(std::numeric_limits<std::uint64_t>::max()) &&
              final_epoch.sender.Reset(std::numeric_limits<std::uint64_t>::max()),
          "terminal epoch coordinated reset");
  auto epoch_source = SmallSource(0);
  epoch_source.epoch = std::numeric_limits<std::uint64_t>::max();
  Require(Submit(final_epoch, epoch_source).status == SnapshotSubmitResult::Accepted &&
              !final_epoch.sender.Reset(1),
          "terminal epoch never wraps to an old policy namespace");
  std::vector<EntityViewFieldPolicy> copied_rules(rules.begin(), rules.end());
  auto copied_schema = schema;
  PeerEntityViewReplicationStream copied(channel.a, copied_schema, copied_rules, 7);
  copied_rules.clear();
  copied_schema = ReplicationSchema{0, 0, {}};
  const auto small = SmallSource(0);
  Require(copied.Submit(small, SmallOwners(small, 7)).status == SnapshotSubmitResult::Accepted,
          "schema/policy input lifetime copies");
  PeerPair maximum;
  auto terminal = SmallSource(0);
  terminal.id = std::numeric_limits<std::uint64_t>::max();
  Require(Submit(maximum, terminal).status == SnapshotSubmitResult::Accepted,
          "terminal uint64 frame accepted");
  Receive(maximum);
  Ack(maximum);
  const auto final = Observe(maximum);
  Require(Submit(maximum, terminal).status == SnapshotSubmitResult::InvalidSnapshot &&
              Observe(maximum) == final,
          "terminal frame never wraps or reuses cache identity");
  AllocationRollback();
  std::cout << "NETWORK_PEER_VIEW_STREAM_LIMITS policy_bytes=1 ack_release=1 invalid_policy=1 "
               "ownership=1 known_only=1 constructor=1 copied=1 epochs=1 uint64_max=1 allocation=1 "
               "channel_rollback=1\n";
}
void Emit() {
  const auto rows = Trace();
  std::cout << '[';
  for (std::size_t i = 0; i < rows.size(); ++i) {
    if (i)
      std::cout << ',';
    std::cout << "[\"" << rows[i].action << '"';
    for (const auto value : rows[i].values)
      std::cout << ',' << value;
    std::cout << ']';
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
      Require(false, "unknown peer view stream mode");
    return 0;
  } catch (const std::exception &error) {
    allocation_failure_after = -1;
    std::cerr << error.what() << '\n';
    return 1;
  }
}
