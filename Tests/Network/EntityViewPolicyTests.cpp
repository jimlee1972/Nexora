#include "EntityViewPolicyTestData.h"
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
using namespace entity_policy_test;
namespace {
PeerEntityView Build(const EntityViewFrame &source, ConnectionID owner, ConnectionID viewer,
                     const PeerEntityView *baseline = nullptr) {
  PeerEntityView output;
  Require(BuildPeerEntityView(PolicySchema(), source, SmallOwners(source, owner), Rules(), viewer,
                              baseline ? baseline->view.id : 0, baseline, output)
                  .error == PolicyError::None,
          "actual bounded explicit field policy build");
  return output;
}
unsigned Value(const PeerEntityView &view, std::uint16_t field) {
  const auto *value = Field(view.view.entities.at(0), field);
  Require(value && value->payload.size() == 1, "scalar policy fixture field");
  return std::to_integer<unsigned>(value->payload[0]);
}
void Model() {
  const auto schema = PolicySchema();
  const auto source = SmallSource(0);
  const auto first = Build(source, 7, 7), observer = Build(source, 7, 8);
  Require(first.view.entities[0].fields.size() == 4 &&
              observer.view.entities[0].fields.size() == 2 &&
              !Field(observer.view.entities[0], 2) && !Field(observer.view.entities[0], 4) &&
              Value(observer, 1) == 1 && Value(observer, 3) == 3,
          "OwnerOnly values visible to exact owner only; public initial remains visible");
  auto unowned = Build(source, 0, 7);
  Require(unowned.view == observer.view, "unowned entities never expose owner fields");
  auto hidden_vector = source;
  hidden_vector.entities[0].unknown_fields.push_back(hidden_vector.entities[0].fields[1]);
  hidden_vector.entities[0].fields.erase(hidden_vector.entities[0].fields.begin() + 1);
  Require(Build(hidden_vector, 7, 8).view == observer.view,
          "known private ID cannot bypass policy through unknown input vector");
  auto second = Build(SmallSource(1), 7, 7, &first);
  Require(Value(second, 1) == 11 && Value(second, 2) == 12 && Value(second, 3) == 3 &&
              Value(second, 4) == 4,
          "current public/private update while initial values freeze to confirmed lifetime");
  auto lost = Build(SmallSource(2), 8, 7, &second);
  Require(!Field(lost.view.entities[0], 2) && !Field(lost.view.entities[0], 4) &&
              Value(lost, 3) == 3,
          "ownership loss strips both normal and initial private values");
  auto gained = Build(SmallSource(3), 7, 7, &lost);
  Require(Value(gained, 2) == 32 && Value(gained, 4) == 34 && Value(gained, 3) == 3,
          "new owner access seeds private initial while public initial stays frozen");
  auto empty = Build(SmallSource(4), 7, 7, &gained);
  auto reenter = Build(SmallSource(5), 7, 7, &empty);
  Require(empty.view.entities.empty() && reenter.view.entities.size() == 1 &&
              Value(reenter, 3) == 53 && Value(reenter, 4) == 54,
          "confirmed interest departure and same-generation re-entry seed new initial values");
  auto replacement_source = SmallSource(6);
  replacement_source.entities[0].entity.generation = 2;
  const auto replacement = Build(replacement_source, 7, 7, &reenter);
  Require(Value(replacement, 3) == 63 &&
              replacement.view.entities[0].entity == NetworkEntityID{7, 2},
          "new generation never inherits prior lifetime initial bytes");
  auto absent = source;
  absent.entities[0].fields.erase(absent.entities[0].fields.begin() + 2,
                                  absent.entities[0].fields.end());
  const auto absent_first = Build(absent, 7, 7);
  const auto still_absent = Build(SmallSource(1), 7, 7, &absent_first);
  Require(!Field(still_absent.view.entities[0], 3) && !Field(still_absent.view.entities[0], 4),
          "initial absence freezes, not first later availability");
  auto removed = SmallSource(1);
  removed.entities[0].fields.erase(removed.entities[0].fields.begin() + 2,
                                   removed.entities[0].fields.end());
  const auto preserved = Build(removed, 7, 7, &first);
  Require(Value(preserved, 3) == 3 && Value(preserved, 4) == 4,
          "source optional removal cannot clear confirmed initial value");
  auto reordered_rules = Rules();
  std::ranges::reverse(reordered_rules);
  PeerEntityView reordered;
  Require(BuildPeerEntityView(schema, source, SmallOwners(source, 7), reordered_rules, 7, 0,
                              nullptr, reordered)
                      .error == PolicyError::None &&
              reordered == first,
          "policy order cannot change canonical view/fingerprint");
  Portable pair;
  EntityViewReplicationStream sender(pair.a, schema), receiver(pair.b, schema);
  auto deliver = [&](const PeerEntityView &profile) {
    Require(sender.Submit(profile.view).status == SnapshotSubmitResult::Accepted &&
                receiver.Consume(pair.Transfer()) == SnapshotConsumeResult::SnapshotReady &&
                receiver.PumpViews() == EntityViewPumpResult::Published,
            "real policy view passes owned sparse stream and application admission");
    auto event = receiver.TakeEvent();
    Require(event && event->view == profile.view,
            "actual peer receives exact filtered complete view");
    Require(sender.Consume(pair.Transfer(false)) == SnapshotConsumeResult::Acknowledged,
            "actual remote ACK establishes selectable policy baseline");
  };
  deliver(first);
  Require(sender.AcknowledgedBaseline() == first.view.id &&
              sender.Submit(second.view).status == SnapshotSubmitResult::Accepted,
          "second submitted policy candidate is not yet confirmed");
  PeerEntityView candidate, sentinel = first;
  const auto third_source = SmallSource(2);
  Require(BuildPeerEntityView(schema, third_source, SmallOwners(third_source, 8), Rules(), 7,
                              sender.AcknowledgedBaseline(), &second, sentinel)
                      .error == PolicyError::InvalidBaseline &&
              sentinel == first,
          "unconfirmed candidate cannot substitute for actual ACK baseline");
  Require(BuildPeerEntityView(schema, third_source, SmallOwners(third_source, 8), Rules(), 7,
                              sender.AcknowledgedBaseline(), &first, candidate)
                      .error == PolicyError::None &&
              Value(candidate, 3) == 3 && !Field(candidate.view.entities[0], 4),
          "new submission uses actual ACKed membership/eligibility");
  Require(receiver.Consume(pair.Transfer()) == SnapshotConsumeResult::SnapshotReady &&
              receiver.PumpViews() == EntityViewPumpResult::Published &&
              bool(receiver.TakeEvent()) &&
              sender.Consume(pair.Transfer(false)) == SnapshotConsumeResult::Acknowledged,
          "second candidate independently becomes confirmed");
  deliver(candidate);
  Require(receiver.Current() == candidate.view && first.view == source,
          "wire policy output and owning first profile remain independent");
  std::cout << "NETWORK_ENTITY_VIEW_POLICY_MODEL owner_only=1 initial_only=1 initial_absence=1 "
               "grant_loss=1 generation=1 reentry=1 known_vector=1 canonical=1 actual_ack=1 "
               "unconfirmed=1 owning=1\n";
}
void AllocationRollback() {
  const auto schema = PolicySchema();
  const auto rules = Rules();
  const auto first = Build(SmallSource(0), 7, 7);
  const auto source = SmallSource(1), source_copy = source;
  bool completed = false;
  std::size_t failures = 0;
  for (long point = 0; point < 1024; ++point) {
    auto output = first;
    const auto saved = output;
    bool threw = false;
    EntityViewPolicyResult result;
    allocation_failure_after = point;
    try {
      result = BuildPeerEntityView(schema, source, output.ownership, rules, 7, 1, &output, output);
    } catch (const std::bad_alloc &) {
      threw = true;
    } catch (...) {
      allocation_failure_after = -1;
      throw;
    }
    allocation_failure_after = -1;
    if (!threw && result.error == PolicyError::None) {
      Require(output.view.id == 2 && Value(output, 3) == 3 && source == source_copy,
              "successful aliased baseline/ownership build publishes complete result");
      completed = true;
      break;
    }
    ++failures;
    Require(output == saved && source == source_copy,
            "all allocation exceptions preserve aliasing baseline/output and current source");
    Require(
        BuildPeerEntityView(schema, source, output.ownership, rules, 7, 1, &output, output).error ==
            PolicyError::None,
        "identical inputs retry after allocation failure without consumed state");
  }
  Require(completed && failures > 20,
          "all canonical source/baseline/filter/publication allocation stages covered");
}
void Limits() {
  const auto schema = PolicySchema();
  const auto source = SmallSource(1);
  const auto owners = SmallOwners(source, 7);
  const auto rules = Rules();
  const auto first = Build(SmallSource(0), 7, 7);
  auto output = first;
  auto call = [&](std::span<const EntityViewOwnership> map,
                  std::span<const EntityViewFieldPolicy> table, ConnectionID viewer,
                  std::uint64_t ack, const PeerEntityView *base) {
    return BuildPeerEntityView(schema, source, map, table, viewer, ack, base, output);
  };
  Require(call(owners, rules, 0, 0, nullptr).error == PolicyError::InvalidPeer && output == first,
          "zero viewer never selects a global/private fallback");
  Require(
      call(owners, std::span<const EntityViewFieldPolicy>(rules).first(3), 7, 0, nullptr).error ==
          PolicyError::InvalidPolicy,
      "every schema field requires explicit policy; omissions fail closed");
  auto bad_rules = rules;
  bad_rules[1].field = 1;
  Require(call(owners, bad_rules, 7, 0, nullptr).error == PolicyError::InvalidPolicy,
          "duplicate policy row rejected");
  bad_rules = rules;
  bad_rules[1].field = 99;
  Require(call(owners, bad_rules, 7, 0, nullptr).error == PolicyError::InvalidPolicy,
          "unknown policy field rejected");
  bad_rules = rules;
  bad_rules[0].owner_only = true;
  Require(call(owners, bad_rules, 7, 0, nullptr).error == PolicyError::InvalidPolicy,
          "OwnerOnly cannot remove required schema fields");
  Require(call({}, rules, 7, 0, nullptr).error == PolicyError::InvalidOwnership,
          "complete ownership metadata required");
  auto bad_owners = owners;
  bad_owners[0].entity.generation = 2;
  Require(call(bad_owners, rules, 7, 0, nullptr).error == PolicyError::InvalidOwnership,
          "stale ownership generation rejected");
  Require(call(owners, rules, 7, 1, nullptr).error == PolicyError::InvalidBaseline &&
              call(owners, rules, 7, 0, &first).error == PolicyError::InvalidBaseline &&
              call(owners, rules, 7, 2, &first).error == PolicyError::InvalidBaseline,
          "ACK0/null and exact older ACK baseline enforced");
  auto bad = first;
  bad.viewer = 8;
  Require(call(owners, rules, 7, 1, &bad).error == PolicyError::InvalidBaseline,
          "another peer cache cannot provide initial values");
  bad = first;
  ++bad.policy_hash;
  Require(call(owners, rules, 7, 1, &bad).error == PolicyError::InvalidBaseline,
          "wrong policy/schema fingerprint rejected");
  bad = first;
  bad.view.epoch = 2;
  Require(call(owners, rules, 7, 1, &bad).error == PolicyError::InvalidBaseline,
          "old/foreign epoch baseline refused");
  bad = first;
  bad.ownership.clear();
  Require(call(owners, rules, 7, 1, &bad).error == PolicyError::InvalidBaseline,
          "baseline ownership required to freeze absence/granted access correctly");
  bad_rules = rules;
  bad_rules[3].initial_only = false;
  Require(call(owners, bad_rules, 7, 1, &first).error == PolicyError::InvalidBaseline,
          "policy changes require a new explicitly scoped baseline");
  auto foreign = source;
  foreign.entities[0].unknown_fields.push_back({999, WireType::Bytes, Pattern(8, 1)});
  Require(BuildPeerEntityView(schema, foreign, owners, rules, 7, 1, &first, output).error ==
                  PolicyError::UnknownField &&
              output == first,
          "unclassified foreign fields never bypass privacy profile");
  auto old_source = SmallSource(0);
  Require(BuildPeerEntityView(schema, old_source, SmallOwners(old_source, 7), rules, 7, 1, &first,
                              output)
                  .error == PolicyError::InvalidBaseline,
          "confirmed baseline must precede current frame");
  auto big_initial = SmallSource(0);
  big_initial.entities[0].fields[2].payload = Pattern(100, 1);
  const auto baseline = Build(big_initial, 7, 7);
  auto big_current = source;
  big_current.entities[0].fields[0].payload = Pattern(100, 2);
  big_current.entities[0].fields[2].payload.clear();
  EntityViewLimits limits;
  limits.maximum_bytes = 250;
  const auto quota =
      BuildPeerEntityView(schema, big_current, owners, rules, 7, 1, &baseline, output, limits);
  Require(
      quota.error == PolicyError::ViewRejected && quota.view_error == EntityViewError::Capacity &&
          output == first,
      "frozen initial plus current fields must fit complete output quota; no partial publication");
  allocation_failure_after = 0;
  const auto early = BuildPeerEntityView(schema, source, owners,
                                         std::span<const EntityViewFieldPolicy>(rules).first(3), 7,
                                         1, &first, output);
  allocation_failure_after = -1;
  Require(early.error == PolicyError::InvalidPolicy && output == first,
          "missing policy preflight allocates no decoded data");
  std::vector<ReplicationField> fields;
  std::vector<EntityViewFieldPolicy> all;
  for (std::uint16_t i = 1; i <= 256; ++i) {
    fields.push_back({i,
                      WireType::Bytes,
                      i == 1 ? FieldCompatibility::Required : FieldCompatibility::Optional,
                      {},
                      "field"});
    all.push_back({i, false, false});
  }
  const ReplicationSchema maximum_schema{88, 1, std::move(fields)};
  EntityViewFrame maximum{
      std::numeric_limits<std::uint64_t>::max(), std::numeric_limits<std::uint64_t>::max(), {}};
  std::vector<EntityViewOwnership> maximum_owners;
  for (unsigned i = 0; i < 64; ++i) {
    maximum.entities.push_back({{i, 1}, {{1, WireType::Bytes, {}}}, {}});
    maximum_owners.push_back({{i, 1}, 7});
  }
  Require(BuildPeerEntityView(maximum_schema, maximum, maximum_owners, all, 7, 0, nullptr, output)
                      .error == PolicyError::None &&
              output.view == maximum && output.ownership.size() == 64,
          "exact256 policy rows/64 complete entities and terminal epoch/frame");
  AllocationRollback();
  std::cout << "NETWORK_ENTITY_VIEW_POLICY_LIMITS explicit256=1 entities64=1 required_optional=1 "
               "ownership=1 baseline=1 known_only=1 complete_quota=1 uint64_max=1 preflight=1 "
               "allocation=1 alias=1\n";
}
void EmitView(const PeerEntityView &view) {
  std::cout << '[' << view.viewer << ',' << view.view.epoch << ',' << view.view.id << ','
            << view.policy_hash << ",[";
  for (std::size_t i = 0; i < view.ownership.size(); ++i) {
    if (i)
      std::cout << ',';
    const auto &owner = view.ownership[i];
    std::cout << '[' << owner.entity.index << ',' << owner.entity.generation << ',' << owner.owner
              << ']';
  }
  std::cout << "],[";
  for (std::size_t i = 0; i < view.view.entities.size(); ++i) {
    if (i)
      std::cout << ',';
    const auto &record = view.view.entities[i];
    std::cout << '[' << record.entity.index << ',' << record.entity.generation << ",[";
    for (std::size_t f = 0; f < record.fields.size(); ++f) {
      if (f)
        std::cout << ',';
      std::cout << '[' << record.fields[f].id << ','
                << std::to_integer<unsigned>(record.fields[f].payload[0]) << ']';
    }
    std::cout << "]]";
  }
  std::cout << "]]";
}
void Emit() {
  std::cout << '[';
  PeerEntityView prior;
  for (unsigned i = 0; i < 6; ++i) {
    if (i)
      std::cout << ',';
    auto next = Build(SmallSource(i), i == 2 ? 8 : 7, 7, i ? &prior : nullptr);
    EmitView(next);
    prior = std::move(next);
  }
  std::cout << ',';
  EmitView(Build(SmallSource(0), 7, 8));
  auto absent = SmallSource(0);
  absent.entities[0].fields.erase(absent.entities[0].fields.begin() + 2,
                                  absent.entities[0].fields.end());
  const auto initial = Build(absent, 7, 7);
  std::cout << ',';
  EmitView(Build(SmallSource(1), 7, 7, &initial));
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
    else if (mode == "--views")
      Emit();
    else
      Require(false, "unknown policy mode");
    return 0;
  } catch (const std::exception &e) {
    allocation_failure_after = -1;
    std::cerr << e.what() << '\n';
    return 1;
  }
}
