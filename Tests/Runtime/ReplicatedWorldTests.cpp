#include "ReplicatedWorldTestData.h"
#include <bit>
#include <cstdlib>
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
using namespace replicated_world_test;
namespace {
std::vector<std::byte> Raw(runtime::Transform t) {
  const std::array values{t.x, t.y, t.z, t.qx, t.qy, t.qz, t.qw, t.sx, t.sy, t.sz};
  std::vector<std::byte> out;
  for (auto value : values) {
    const auto bits = std::bit_cast<std::uint64_t>(value);
    for (unsigned shift = 0; shift < 64; shift += 8)
      out.push_back(static_cast<std::byte>((bits >> shift) & 255U));
  }
  return out;
}
EntityViewFrame Small(std::uint64_t epoch, std::uint64_t id, NetworkEntityID entity,
                      runtime::Transform transform = {}) {
  auto record = Record(entity, transform);
  record.unknown_fields.clear();
  return {epoch, id, {std::move(record)}};
}
void Model() {
  const runtime::Transform source{-0.0, 2.5, -3, 0, 0, 0, 2, -2, 3, 0.5};
  runtime::Transform decoded;
  const auto wire = EncodeReplicatedTransform(source);
  Require(wire.size() == 80 && DecodeReplicatedTransform(wire, decoded) && decoded.qw == 1 &&
              decoded.sx == -2 && std::signbit(decoded.x),
          "actual normalized little-endian TRS preserves mirrored scales/negative zero");
  ReplicatedTransformWorld left(1), right(1);
  Prime(right);
  auto first = ViewPayload(0, false);
  auto changes = left.Apply(first);
  const auto left_id = left.Resolve(NetworkEntityID{1, 1});
  Require(changes.error == ReplicatedWorldError::None &&
              right.Apply(first).error == ReplicatedWorldError::None && left_id &&
              right.Resolve(NetworkEntityID{1, 1}) &&
              left_id != right.Resolve(NetworkEntityID{1, 1}),
          "peers own independent Runtime local handles for same network identity");
  CheckPoses(left);
  CheckPoses(right);
  const auto retained_changes = changes;
  const auto old_poses = left.World().SceneWorldPoses(left.Scene());
  for (unsigned i = 1; i < 10; ++i)
    CheckWorld(left, {1, i + 1, ViewPayload(i, false)}, i, false, 1);
  Require(!left.Resolve(*left_id) && !left.World().FindEntity(*left_id) && old_poses &&
              old_poses->size() == 1 && (*old_poses)[0].id == *left_id,
          "departed local handles never revive and owning poses survive World publication");
  const auto last = left.Resolve(NetworkEntityID{2, 2});
  Require(last && left.ResetEpoch(2) && left.World().ActiveEntityCount() == 0 &&
              left.World().ActiveSceneCount() == 1 && left.Bindings().empty() &&
              left.HistoryIndices() == 0,
          "atomic epoch reset clears actual World/view/map/history");
  CheckWorld(left, {2, 1, ViewPayload(0, false, 2)}, 0, false, 2);
  Require(left.Resolve(NetworkEntityID{2, 1}) && *left.Resolve(NetworkEntityID{2, 1}) > *last &&
              retained_changes.spawned.size() == 1 && retained_changes.spawned[0].local == *left_id,
          "epoch reset preserves Runtime ID watermark and old changes remain owning");
  const auto schema = ReplicatedTransformSchema();
  ReplicatedTransformWorld alias(1);
  auto next = Small(1, 2, {7, 1}, {9, 8, 7});
  const auto next_wire = EncodeEntityViewFrame(schema, next);
  auto initial = Small(1, 1, {7, 1});
  initial.entities[0].unknown_fields = {{999, WireType::Bytes, next_wire}};
  Require(alias.Apply(EncodeEntityViewFrame(schema, initial)).error == ReplicatedWorldError::None,
          "aliased input setup");
  const auto input =
      std::span<const std::byte>(alias.Current().entities[0].unknown_fields[0].payload);
  Require(alias.Apply(input).error == ReplicatedWorldError::None && alias.Current() == next,
          "complete input may alias previous retained opaque field through atomic World/receiver "
          "commit");
  CheckPoses(alias);
  std::cout << "NETWORK_REPLICATED_WORLD_MODEL actual_world=1 transforms=1 normalization=1 "
               "mirrored=1 local_ids=1 generation=1 reentry=1 typed_retry=1 foreign=1 epoch=1 "
               "watermark=1 owning=1 alias=1\n";
}
void AllocationRollback() {
  const auto schema = ReplicatedTransformSchema();
  const auto initial = EncodeEntityViewFrame(schema, Small(1, 1, {1, 1}));
  const auto update = EncodeEntityViewFrame(schema, Small(1, 2, {2, 1}, {3, 4, 5}));
  for (bool reset : {false, true}) {
    bool completed = false;
    std::size_t failures = 0;
    for (long point = 0; point < 512; ++point) {
      ReplicatedTransformWorld owner(1);
      Require(owner.Apply(initial).error == ReplicatedWorldError::None,
              "initial actual World allocation state");
      const auto before = owner.Current();
      const auto saved = owner.World().SaveScene(owner.Scene());
      const auto local = owner.Resolve(NetworkEntityID{1, 1});
      bool threw = false;
      bool accepted = false;
      allocation_failure_after = point;
      try {
        accepted =
            reset ? owner.ResetEpoch(2) : owner.Apply(update).error == ReplicatedWorldError::None;
      } catch (const std::bad_alloc &) {
        threw = true;
      } catch (...) {
        allocation_failure_after = -1;
        throw;
      }
      allocation_failure_after = -1;
      if (!threw) {
        Require(accepted, "allocation sweep reaches complete World publication");
        completed = true;
        break;
      }
      ++failures;
      Require(owner.Current() == before && owner.World().SaveScene(owner.Scene()) == saved &&
                  owner.Resolve(NetworkEntityID{1, 1}) == local && owner.Bindings().size() == 1 &&
                  owner.HistoryIndices() == 1,
              "every decode/World clone/command/spawn/write/binding/receiver allocation failure "
              "preserves all live state");
      if (reset) {
        Require(owner.ResetEpoch(2), "same owner reset retry");
        auto fresh = Small(2, 1, {2, 1});
        Require(owner.Apply(EncodeEntityViewFrame(schema, fresh)).error ==
                        ReplicatedWorldError::None &&
                    owner.Resolve(NetworkEntityID{2, 1}) == *local + 1,
                "failed reset consumes no Runtime identity");
      } else
        Require(owner.Apply(update).error == ReplicatedWorldError::None &&
                    owner.Resolve(NetworkEntityID{2, 1}) == *local + 1,
                "same owner/frame retries without burning local IDs or receiver fences");
    }
    Require(completed && failures >= (reset ? 4U : 10U),
            "actual World and receiver allocation stages covered in both link modes");
  }
}
void Limits() {
  const auto schema = ReplicatedTransformSchema();
  ReplicatedTransformWorld owner(1);
  auto frame = Small(1, 1, {1, 1});
  Require(owner.Apply(EncodeEntityViewFrame(schema, frame)).error == ReplicatedWorldError::None,
          "typed limit initial World");
  const auto before = owner.Current();
  const auto scene = owner.World().SaveScene(owner.Scene());
  const auto local = owner.Resolve(NetworkEntityID{1, 1});
  for (unsigned kind = 0; kind < 9; ++kind) {
    runtime::Transform invalid{};
    if (kind == 0)
      invalid.x = std::numeric_limits<double>::quiet_NaN();
    if (kind == 1)
      invalid.qw = std::numeric_limits<double>::infinity();
    if (kind == 2)
      invalid.sx = 0;
    if (kind == 3)
      invalid.sy = 1e-7;
    if (kind == 4)
      invalid.sz = 1e7;
    if (kind == 5)
      invalid.x = 1e9 + 1;
    if (kind == 6)
      invalid.qx = 1e6 + 1;
    if (kind == 7)
      invalid.qw = 0;
    auto bytes = Raw(invalid);
    if (kind == 8)
      bytes.pop_back();
    auto out = runtime::Transform{42, 43, 44};
    const auto saved = out;
    Require(!DecodeReplicatedTransform(bytes, out) && out == saved,
            "typed invalid/bounds refusal preserves decoder output");
    frame.id = 2;
    frame.entities[0].fields[0].payload = bytes;
    const auto change = owner.Apply(EncodeEntityViewFrame(schema, frame));
    Require(change.error == ReplicatedWorldError::InvalidTransform && owner.Current() == before &&
                owner.World().SaveScene(owner.Scene()) == scene &&
                owner.Resolve(NetworkEntityID{1, 1}) == local,
            "invalid typed frame consumes no actual World/map/view/fence state");
  }
  frame = Small(1, 2, {1, 1}, {6, 7, 8});
  Require(owner.Apply(EncodeEntityViewFrame(schema, frame)).error == ReplicatedWorldError::None &&
              owner.Resolve(NetworkEntityID{1, 1}) == local,
          "corrected same frame retains existing local ID");
  CheckPoses(owner);
  EntityViewLimits cap;
  cap.maximum_entities = 1;
  cap.maximum_history_indices = 1;
  ReplicatedTransformWorld history(1, cap);
  Require(history.Apply(EncodeEntityViewFrame(schema, Small(1, 1, {1, 1}), cap)).error ==
              ReplicatedWorldError::None,
          "history initial World");
  const auto original = history.Resolve(NetworkEntityID{1, 1});
  Require(history.Apply(EncodeEntityViewFrame(schema, {1, 2, {}}, cap)).error ==
              ReplicatedWorldError::None,
          "interest departure keeps history");
  const auto failed = history.Apply(EncodeEntityViewFrame(schema, Small(1, 3, {2, 1}), cap));
  Require(failed.error == ReplicatedWorldError::ViewRejected &&
              failed.view_error == EntityViewError::Capacity &&
              history.World().ActiveEntityCount() == 0 && history.Current().id == 2,
          "late receiver history refusal discards already staged World creation");
  Require(history.ResetEpoch(2) &&
              history.Apply(EncodeEntityViewFrame(schema, Small(2, 1, {2, 1}), cap)).error ==
                  ReplicatedWorldError::None &&
              history.Resolve(NetworkEntityID{2, 1}) == *original + 1,
          "late refusal consumes no local ID and fresh epoch recovers history");
  auto malformed = EncodeEntityViewFrame(schema, Small(1, 3, {3, 1}));
  malformed[0] = std::byte{};
  bool allocated = false;
  allocation_failure_after = 0;
  try {
    const auto error = owner.Apply(malformed).error;
    allocation_failure_after = -1;
    Require(error == ReplicatedWorldError::ViewRejected, "malformed World preflight refusal");
  } catch (const std::bad_alloc &) {
    allocated = true;
  }
  allocation_failure_after = -1;
  Require(!allocated, "malformed World preflight allocates no state");
  AllocationRollback();
  ReplicatedTransformWorld terminal(std::numeric_limits<std::uint64_t>::max());
  const auto last =
      EncodeEntityViewFrame(schema, Small(std::numeric_limits<std::uint64_t>::max(),
                                          std::numeric_limits<std::uint64_t>::max(), {7, 1}));
  Require(terminal.Apply(last).error == ReplicatedWorldError::None && !terminal.ResetEpoch(1) &&
              terminal.Apply(last).view_error == EntityViewError::StaleFrame,
          "terminal frame/epoch never wraps World publication");
  std::cout << "NETWORK_REPLICATED_WORLD_LIMITS finite=1 bounds=1 typed_retry=1 history=1 "
               "rollback=1 local_ids=1 allocation=1 preflight=1 uint64_max=1\n";
}
void Emit(std::string_view mode) {
  std::vector<std::byte> bytes;
  if (mode == "schema")
    bytes = EncodeEntityViewFrame(ReplicatedTransformSchema(), {1, 1, {}});
  else
    bytes = EncodeReplicatedTransform({-0.0, 2.5, -3, 0, 0, 0, 1, -2, 3, 0.5});
  std::cout.write(reinterpret_cast<const char *>(bytes.data()),
                  static_cast<std::streamsize>(bytes.size()));
}
void Decode() {
  std::vector<std::byte> bytes;
  char c;
  while (bytes.size() <= 80 && std::cin.get(c))
    bytes.push_back(static_cast<std::byte>(static_cast<unsigned char>(c)));
  runtime::Transform value{42, 43, 44};
  const auto saved = value;
  if (!DecodeReplicatedTransform(bytes, value)) {
    Require(value == saved, "process typed refusal preserves output");
    std::cout << "REFUSED\n";
    return;
  }
  const auto wire = EncodeReplicatedTransform(value);
  std::cout.write(reinterpret_cast<const char *>(wire.data()),
                  static_cast<std::streamsize>(wire.size()));
}
} // namespace
int main(int argc, char **argv) {
  try {
    const std::string_view mode = argc > 1 ? argv[1] : "model";
    if (mode == "model")
      Model();
    else if (mode == "limits")
      Limits();
    else if (mode == "--emit") {
      Require(argc == 3, "typed emit mode required");
      Emit(argv[2]);
    } else if (mode == "--decode")
      Decode();
    else
      Require(false, "unknown replicated World mode");
    return 0;
  } catch (const std::exception &e) {
    allocation_failure_after = -1;
    std::cerr << e.what() << '\n';
    return 1;
  }
}
