#include "EntityViewSnapshotTestData.h"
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
using namespace entity_snapshot_test;
namespace {
EntityViewFrame SmallView(std::uint64_t frame = 77) {
  return {9,
          frame,
          {{{9, 4},
            {{1, WireType::Bytes, {std::byte{0xa1}, std::byte{0xb2}}}},
            {{999, WireType::Unsigned, {std::byte{3}}}}},
           {{2, 1}, {{1, WireType::Bytes, {std::byte{0xcc}}}}, {}}}};
}
void Model() {
  const auto schema = Schema(), outer = EntityViewSnapshotSchema();
  auto view = SmallView();
  Snapshot first;
  Require(EncodeEntityViewSnapshot(schema, view, first) == EntityViewError::None &&
              first.id == view.id && first.fields.size() == 3 && first.fields.back().id == 65,
          "complete view to fixed-slot Snapshot schema");
  EntityViewFrame restored;
  Require(DecodeEntityViewSnapshot(schema, first, restored) == EntityViewError::None &&
              restored.entities[0].entity == NetworkEntityID{2, 1} &&
              restored.entities[1].entity == NetworkEntityID{9, 4} && restored.epoch == 9 &&
              restored.id == 77 &&
              restored.entities[1].unknown_fields == view.entities[0].unknown_fields,
          "canonical slots restore full entity/generation/unknown fields and frame identities");
  const auto owning = first;
  view.id = 78;
  Snapshot unchanged;
  Require(EncodeEntityViewSnapshot(schema, view, unchanged) == EntityViewError::None &&
              first.fields == unchanged.fields && unchanged.id == 78,
          "frame changes never rewrite unchanged record/metadata payloads");
  const auto zero_delta = EncodeDelta(outer, unchanged, &first);
  Require(!zero_delta.full_snapshot && zero_delta.bytes.size() == 16,
          "actual65-field NDLT mask has no changed record payload");
  Snapshot applied;
  Require(DecodeDelta(outer, zero_delta, &first, applied) == DeltaError::None &&
              DecodeEntityViewSnapshot(schema, applied, restored) == EntityViewError::None &&
              restored.id == 78,
          "actual baseline decode restores new nested view frame identity");
  const auto full = EncodeDeltaPacket(outer, EncodeDelta(outer, first, nullptr));
  DeltaPacket framed;
  Require(!full.empty() && DecodeDeltaPacket(outer, full, framed) == DeltaWireError::None &&
              framed.full_snapshot,
          "full wrapper uses existing bounded NDP1 transport");
  Require(owning == first, "conversion output independent of later source/frame changes");
  Portable pair;
  SnapshotReplicationStream sender(pair.a, outer), receiver(pair.b, outer);
  EntityViewReceiver app(schema, 1);
  const auto one = ViewStreamState(0, false), two = ViewStreamState(1, false);
  Require(sender.Submit(one) == SnapshotSubmitResult::Accepted &&
              sender.AcknowledgedBaseline() == 0,
          "stream baseline cannot become ACKed from local view admission");
  auto message = pair.Transfer();
  Require(receiver.Consume(message) == SnapshotConsumeResult::SnapshotReady,
          "actual reliable full view stream receive");
  auto ready = receiver.TakeReady();
  Require(ready && DecodeEntityViewSnapshot(schema, *ready, restored) == EntityViewError::None &&
              app.Apply(EncodeEntityViewFrame(schema, restored)).error == EntityViewError::None,
          "actual decoded complete view enters generational application receiver");
  Require(sender.Consume(pair.Transfer(false)) == SnapshotConsumeResult::Acknowledged &&
              sender.AcknowledgedBaseline() == 1000 &&
              sender.Submit(two) == SnapshotSubmitResult::Accepted,
          "only actual remote ACK selects baseline");
  message = pair.Transfer();
  DeltaPacket sparse;
  Require(DecodeDeltaPacket(outer, message.bytes, sparse) == DeltaWireError::None &&
              !sparse.full_snapshot && sparse.baseline_id == 1000 && sparse.bytes.size() < 5000,
          "unchanged30KiB entity omitted from real per-record sparse view packet");
  Require(receiver.Consume(message) == SnapshotConsumeResult::SnapshotReady,
          "actual sparse view receive");
  ready = receiver.TakeReady();
  Require(ready && DecodeEntityViewSnapshot(schema, *ready, restored) == EntityViewError::None &&
              app.Apply(EncodeEntityViewFrame(schema, restored)).error == EntityViewError::None &&
              app.Current() == ViewState(1, false),
          "ACKed sparse record update restores complete current application view");
  for (unsigned i = 3; i < 12; ++i) {
    const auto snapshot = ViewStreamState(i, false);
    Require(DecodeEntityViewSnapshot(schema, snapshot, restored) == EntityViewError::None,
            "complete membership/opaque/generation views remain canonical codec data");
    const auto changes = app.Apply(EncodeEntityViewFrame(schema, restored));
    Require(changes.error == (i == 10 ? EntityViewError::StaleEntity : EntityViewError::None),
            "application admission stays independent of snapshot codec validity");
  }
  std::cout << "NETWORK_ENTITY_VIEW_SNAPSHOT_MODEL canonical=1 inner_id0=1 frame_restore=1 "
               "owning=1 acked_baseline=1 record_sparse=1 complete_view=1 opaque=1 generation=1 "
               "app_ack_separate=1\n";
}
void AllocationRollback() {
  const auto schema = Schema();
  const auto view = SmallView();
  Snapshot encoded;
  Require(EncodeEntityViewSnapshot(schema, view, encoded) == EntityViewError::None,
          "failure fixture setup");
  for (bool encode : {false, true}) {
    bool complete = false;
    std::size_t failures = 0;
    for (long point = 0; point < 512; ++point) {
      Snapshot snapshot{11, {{1, WireType::Bytes, Pattern(33, 4)}}, {}};
      EntityViewFrame output{8, 12, {{{5, 7}, {{1, WireType::Bytes, Pattern(21, 8)}}, {}}}};
      const auto saved_snapshot = snapshot;
      const auto saved_view = output;
      bool threw = false;
      EntityViewError result{};
      allocation_failure_after = point;
      try {
        result = encode ? EncodeEntityViewSnapshot(schema, view, snapshot)
                        : DecodeEntityViewSnapshot(schema, encoded, output);
      } catch (const std::bad_alloc &) {
        threw = true;
      } catch (...) {
        allocation_failure_after = -1;
        throw;
      }
      allocation_failure_after = -1;
      if (!threw && result == EntityViewError::None) {
        complete = true;
        break;
      }
      ++failures;
      Require(snapshot == saved_snapshot && output == saved_view,
              "every codec staging exception preserves owning output");
      Require((encode ? EncodeEntityViewSnapshot(schema, view, snapshot)
                      : DecodeEntityViewSnapshot(schema, encoded, output)) == EntityViewError::None,
              "identical codec source retries after allocation exception");
    }
    Require(complete && failures >= (encode ? 10U : 5U),
            "all real encode/decode allocation stages exercised");
  }
}
void Limits() {
  const auto schema = Schema();
  Snapshot snapshot;
  Require(EncodeEntityViewSnapshot(schema, SmallView(), snapshot) == EntityViewError::None,
          "valid boundary fixture");
  EntityViewFrame output{8, 9, {}};
  const auto saved = output;
  const auto outer = EntityViewSnapshotSchema();
  const auto wire = EncodeDeltaPacket(outer, EncodeDelta(outer, snapshot, nullptr));
  EntityViewLimits exact_budget;
  exact_budget.maximum_bytes = wire.size();
  EntityViewFrame exact;
  Snapshot exact_snapshot;
  Require(DecodeEntityViewSnapshot(schema, snapshot, exact, exact_budget) ==
                  EntityViewError::None &&
              EncodeEntityViewSnapshot(schema, SmallView(), exact_snapshot, exact_budget) ==
                  EntityViewError::None &&
              exact_snapshot == snapshot,
          "exact complete NDP1/full NDLT/PRSN wrapper budget accepted symmetrically");
  --exact_budget.maximum_bytes;
  Require(DecodeEntityViewSnapshot(schema, snapshot, output, exact_budget) ==
                  EntityViewError::Capacity &&
              output == saved &&
              EncodeEntityViewSnapshot(schema, SmallView(), exact_snapshot, exact_budget) ==
                  EntityViewError::Capacity &&
              exact_snapshot == snapshot,
          "one-byte-short full wrapper budget refuses both directions without publication");
  auto reject = [&](Snapshot bad, EntityViewError expected = EntityViewError::Malformed) {
    Require(DecodeEntityViewSnapshot(schema, bad, output) == expected && output == saved,
            "malformed wrapper refuses without output publication");
  };
  auto bad = snapshot;
  bad.id = 0;
  reject(bad);
  bad = snapshot;
  bad.unknown_fields = {{99, WireType::Bytes, {}}};
  reject(bad);
  bad = snapshot;
  bad.fields.push_back(bad.fields[0]);
  reject(bad);
  bad = snapshot;
  bad.fields[0].id = 0;
  reject(bad);
  bad = snapshot;
  bad.fields[0].id = 66;
  reject(bad);
  bad = snapshot;
  bad.fields[0].wire_type = WireType::Unsigned;
  reject(bad);
  bad = snapshot;
  bad.fields.pop_back();
  reject(bad);
  bad = snapshot;
  bad.fields.back().payload.pop_back();
  reject(bad);
  bad = snapshot;
  bad.fields.back().payload[0] ^= std::byte{1};
  reject(bad);
  bad = snapshot;
  bad.fields.back().payload[4] ^= std::byte{1};
  reject(bad, EntityViewError::WrongSchema);
  bad = snapshot;
  bad.fields.back().payload[10] ^= std::byte{1};
  reject(bad, EntityViewError::WrongSchema);
  bad = snapshot;
  std::fill(bad.fields.back().payload.begin() + 18, bad.fields.back().payload.begin() + 26,
            std::byte{});
  reject(bad);
  bad = snapshot;
  bad.fields.back().payload[26] = std::byte{3};
  reject(bad);
  bad = snapshot;
  bad.fields.erase(bad.fields.begin());
  reject(bad);
  bad = snapshot;
  bad.fields[0].payload[4] = std::byte{};
  reject(bad);
  bad = snapshot;
  bad.fields[1].payload[0] = std::byte{1};
  reject(bad);
  bad = snapshot;
  bad.fields[0].payload[26] = std::byte{1};
  reject(bad);
  bad = snapshot;
  bad.fields[0].payload[8] ^= std::byte{1};
  reject(bad);
  bad = snapshot;
  bad.fields[0].payload.pop_back();
  reject(bad);
  bad = snapshot;
  bad.fields[0].payload.push_back(std::byte{});
  reject(bad);
  bad = snapshot;
  bad.fields[0].payload = Pattern(65536, 1);
  reject(bad, EntityViewError::Capacity);
  bad = snapshot;
  bad.fields.back().payload[0] ^= std::byte{1};
  allocation_failure_after = 0;
  const auto preflight = DecodeEntityViewSnapshot(schema, bad, output);
  allocation_failure_after = -1;
  Require(preflight == EntityViewError::Malformed && output == saved,
          "structural/schema refusal precedes all decoded payload allocations");
  EntityViewLimits limits;
  limits.maximum_bytes = 40;
  Snapshot preserved = snapshot;
  Require(EncodeEntityViewSnapshot(schema, {1, 1, {}}, snapshot, limits) ==
                  EntityViewError::Capacity &&
              snapshot == preserved,
          "complete full NDP1 budget includes outer wrapper even for empty view");
  limits.maximum_bytes = 39;
  Require(EncodeEntityViewSnapshot(schema, SmallView(), snapshot, limits) ==
                  EntityViewError::InvalidLimits &&
              snapshot == preserved,
          "existing invalid limits reject before publication");
  limits = {};
  limits.maximum_entities = 1;
  Require(EncodeEntityViewSnapshot(schema, SmallView(), snapshot, limits) ==
                  EntityViewError::Capacity &&
              snapshot == preserved,
          "complete membership never truncates at lowered entity bound");
  EntityViewFrame many{1, std::numeric_limits<std::uint64_t>::max(), {}};
  for (unsigned i = 0; i < 64; ++i)
    many.entities.push_back({{i, 1}, {{1, WireType::Bytes, {}}}, {}});
  limits = {};
  limits.maximum_fields = 1;
  Require(
      EncodeEntityViewSnapshot(schema, many, snapshot, limits) == EntityViewError::None &&
          snapshot.fields.size() == 65 &&
          DecodeEntityViewSnapshot(schema, snapshot, output, limits) == EntityViewError::None &&
          output == many,
      "exact64 records/65 outer fields with separate one-field inner budget and terminal frame");
  many.entities.push_back({{64, 1}, {{1, WireType::Bytes, {}}}, {}});
  const auto snapshot64 = snapshot;
  Require(EncodeEntityViewSnapshot(schema, many, snapshot) == EntityViewError::Capacity &&
              snapshot == snapshot64,
          "65 entities refuse without partial view");
  const auto maximum = std::numeric_limits<std::uint64_t>::max();
  EntityViewFrame terminal{maximum, maximum, {}};
  Require(EncodeEntityViewSnapshot(schema, terminal, snapshot) == EntityViewError::None &&
              DecodeEntityViewSnapshot(schema, snapshot, output) == EntityViewError::None &&
              output == terminal,
          "terminal epoch/frame are host values with no increment or wrap");
  AllocationRollback();
  std::cout << "NETWORK_ENTITY_VIEW_SNAPSHOT_LIMITS slots64=1 outer65=1 structural=1 schema=1 "
               "inner_id0=1 byte_budget=1 uint64_max=1 preflight=1 allocation=1 rollback=1\n";
}
void Emit() {
  const auto schema = Schema(), outer = EntityViewSnapshotSchema();
  std::cout << '[';
  for (unsigned i = 0; i < 2; ++i) {
    Snapshot snapshot;
    Require(EncodeEntityViewSnapshot(schema, SmallView(77 + i), snapshot) == EntityViewError::None,
            "oracle conversion");
    const auto bytes = EncodeSnapshot(outer, snapshot);
    if (i)
      std::cout << ',';
    std::cout << '"';
    for (auto byte : bytes)
      std::cout << std::hex << std::setw(2) << std::setfill('0') << std::to_integer<unsigned>(byte);
    std::cout << '"';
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
    else if (mode == "--samples")
      Emit();
    else
      Require(false, "unknown view snapshot mode");
    return 0;
  } catch (const std::exception &e) {
    allocation_failure_after = -1;
    std::cerr << e.what() << '\n';
    return 1;
  }
}
