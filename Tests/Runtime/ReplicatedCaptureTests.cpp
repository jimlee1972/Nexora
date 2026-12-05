#include "ReplicatedCaptureTestData.h"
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
using namespace replicated_capture_test;
namespace {
runtime::Transform Decode(const EntityViewFrame &frame, std::size_t index = 0) {
  runtime::Transform t;
  Require(index < frame.entities.size() && frame.entities[index].fields.size() == 1 &&
              frame.entities[index].unknown_fields.empty() &&
              DecodeReplicatedTransform(frame.entities[index].fields[0].payload, t),
          "actual typed source capture payload");
  return t;
}
void Model() {
  Source source;
  const auto interest = source.Interest();
  EntityViewFrame output;
  const auto before = source.world.SaveScene(source.scene);
  const auto result = CaptureReplicatedTransformView(source.world, source.scene, source.mapping,
                                                     std::array{source.child, source.parent},
                                                     *interest, 7, 1, 10, output);
  Require(result.error == CaptureError::None && output.epoch == 1 && output.id == 10 &&
              output.entities.size() == 1 && output.entities[0].entity == source.child_network,
          "real World/server map/interest extraction");
  auto pose = Decode(output);
  Near(pose.x, 12, "composed affine source x");
  Near(pose.y, 26, "composed affine source y");
  Near(pose.z, 42, "composed affine source z");
  Near(pose.sx, 2, "composed source scale");
  Require(source.world.SaveScene(source.scene) == before && source.mapping.Size() == 2,
          "capture never mutates authority or identity mapping");
  const auto owning = output;
  EntityViewFrame reordered;
  Require(CaptureReplicatedTransformView(source.world, source.scene, source.mapping,
                                         std::array{source.parent, source.child}, *interest, 7, 1,
                                         10, reordered)
                      .error == CaptureError::None &&
              reordered == output,
          "candidate order cannot change canonical selected output");
  auto both = source.Interest(true);
  Require(CaptureReplicatedTransformView(source.world, source.scene, source.mapping,
                                         std::array{source.child, source.parent}, *both, 7, 1, 11,
                                         reordered)
                      .error == CaptureError::None &&
              reordered.entities.size() == 2 &&
              reordered.entities[0].entity == source.parent_network &&
              reordered.entities[1].entity == source.child_network,
          "complete canonical multi-entity view");
  ReplicatedTransformWorld remote(1);
  ReplicatedTransformInterpolation presentation(remote);
  Require(remote.Apply(EncodeEntityViewFrame(ReplicatedTransformSchema(), output)).error ==
                  ReplicatedWorldError::None &&
              presentation.Capture(0) == Error::None,
          "actual source to remote World to presentation");
  const auto local = remote.Resolve(source.child_network);
  Require(local && remote.World().Parent(*local) == 0,
          "source hierarchy is explicitly flattened to remote roots");
  source.Set({20, 20, 30, 0, 0, 0, 1, 2, 3, 4}, {1, 2, 3});
  Require(CaptureReplicatedTransformView(source.world, source.scene, source.mapping,
                                         std::array{source.child, source.parent}, *interest, 7, 1,
                                         12, output)
                      .error == CaptureError::None &&
              remote.Apply(EncodeEntityViewFrame(ReplicatedTransformSchema(), output)).error ==
                  ReplicatedWorldError::None &&
              remote.Resolve(source.child_network) == local &&
              presentation.Capture(100) == Error::None,
          "real source update preserves same remote local lifetime");
  Near(presentation.Sample(50).entities[0].transform.x, 17,
       "end-to-end actual source presentation midpoint");
  Require(Decode(owning).x == 12 && Decode(output).x == 22,
          "owning captured output survives authoritative mutation");
  const auto old_network = source.child_network;
  Require(source.mapping.Despawn(old_network), "host explicitly retires old server identity");
  runtime::WorldCommandBuffer remove;
  remove.DestroyEntity(source.child);
  Require(remove.Apply(source.world), "host explicitly destroys old source lifetime");
  source.child = source.world.CreateEntity(source.scene).id;
  source.child_network = *source.mapping.Spawn(source.child);
  Require(source.child_network.index == old_network.index &&
              source.child_network.generation > old_network.generation,
          "real ServerEntityMap replacement advances generation");
  auto replaced = source.Interest();
  Require(
      CaptureReplicatedTransformView(source.world, source.scene, source.mapping,
                                     std::array{source.child}, *replaced, 7, 1, 13, output)
                  .error == CaptureError::None &&
          remote.Apply(EncodeEntityViewFrame(ReplicatedTransformSchema(), output)).spawned.size() ==
              1 &&
          !remote.Resolve(old_network) && remote.Resolve(source.child_network) != local,
      "captured generation replacement reaches actual remote World");
  const auto none = Select({}, std::array{source.parent_network, source.child_network});
  Require(CaptureReplicatedTransformView(source.world, source.scene, source.mapping,
                                         std::array{source.child, source.parent}, *none, 7, 1, 14,
                                         output)
                      .error == CaptureError::None &&
              output.entities.empty() &&
              remote.Apply(EncodeEntityViewFrame(ReplicatedTransformSchema(), output))
                      .departed.size() == 1,
          "empty complete interest view departs remote member");
  auto reenter = source.Interest();
  Require(
      CaptureReplicatedTransformView(source.world, source.scene, source.mapping,
                                     std::array{source.child}, *reenter, 7, 1, 15, output)
                  .error == CaptureError::None &&
          remote.Apply(EncodeEntityViewFrame(ReplicatedTransformSchema(), output)).spawned.size() ==
              1,
      "same source generation can re-enter remote interest");
  for (bool role : {false, true})
    for (unsigned i = 0; i < 10; ++i)
      Require(Captured(i, role) == Expected(i, role), "actual sender World transition reference");
  std::cout
      << "NETWORK_REPLICATED_CAPTURE_MODEL actual_world=1 server_map=1 scoped=1 hierarchy=1 "
         "canonical=1 owning=1 generation=1 reentry=1 empty=1 presentation=1 no_source_write=1\n";
}
class BadInterest final : public IInterestProvider {
public:
  InterestQuery Query(ConnectionID, std::size_t cursor, std::size_t) const override {
    return {{NetworkEntityID{999, 1}}, cursor + 1, true};
  }
};
void AllocationRollback() {
  bool complete = false;
  std::size_t failures = 0;
  for (long point = 0; point < 256; ++point) {
    Source source;
    const auto interest = source.Interest(true);
    const auto before = source.world.SaveScene(source.scene);
    EntityViewFrame output{9, 8, {Record({19, 1}, {77, 88, 99}, 11)}};
    const auto saved = output;
    bool accepted = false, threw = false;
    allocation_failure_after = point;
    try {
      accepted = CaptureReplicatedTransformView(source.world, source.scene, source.mapping,
                                                std::array{source.child, source.parent}, *interest,
                                                7, 1, 1, output)
                     .error == CaptureError::None;
    } catch (const std::bad_alloc &) {
      threw = true;
    } catch (...) {
      allocation_failure_after = -1;
      throw;
    }
    allocation_failure_after = -1;
    if (accepted && !threw) {
      complete = true;
      break;
    }
    ++failures;
    Require(output == saved && source.world.SaveScene(source.scene) == before &&
                source.mapping.Size() == 2 &&
                source.mapping.Resolve(source.child) == source.child_network,
            "every allocation refusal preserves output/authority/map");
    Require(CaptureReplicatedTransformView(source.world, source.scene, source.mapping,
                                           std::array{source.child, source.parent}, *interest, 7, 1,
                                           1, output)
                        .error == CaptureError::None &&
                output.id == 1 && output.entities.size() == 2,
            "same source/fences retry after allocation failure");
  }
  Require(complete && failures > 10,
          "complete actual hierarchy/codec/interest/NEV1 allocation sweep");
}
void Limits() {
  Source source;
  const auto interest = source.Interest();
  EntityViewFrame output{8, 9, {}};
  auto saved = output;
  auto capture = [&](std::span<const runtime::Id> ids, const IInterestProvider &provider,
                     EntityViewLimits limits = {}) {
    return CaptureReplicatedTransformView(source.world, source.scene, source.mapping, ids, provider,
                                          7, 1, 1, output, limits);
  };
  Require(capture(std::array{source.child, source.child}, *interest).error ==
                  CaptureError::InvalidSource &&
              capture(std::array{runtime::Id{0}}, *interest).error == CaptureError::InvalidSource &&
              capture(std::array{runtime::Id{9999}}, *interest).error ==
                  CaptureError::InvalidSource &&
              output == saved,
          "duplicate/zero/missing local IDs refuse transactionally");
  const auto unmapped = source.world.CreateEntity(source.scene).id;
  Require(capture(std::array{unmapped}, *interest).error == CaptureError::InvalidSource &&
              output == saved,
          "source candidate must be mapped by actual server owner");
  const auto other_scene = source.world.LoadScene("Other");
  Require(source.world.Activate(other_scene), "other active scene");
  const auto foreign = source.world.CreateEntity(other_scene).id;
  Require(bool(source.mapping.Spawn(foreign)) &&
              capture(std::array{foreign}, *interest).error == CaptureError::InvalidSource,
          "mapped candidate from another scene refuses");
  const auto inactive = source.world.LoadScene("Inactive source");
  Require(CaptureReplicatedTransformView(source.world, inactive, source.mapping, {}, *interest, 7,
                                         1, 1, output)
                      .error == CaptureError::InvalidSource &&
              CaptureReplicatedTransformView(source.world, 99999, source.mapping, {}, *interest, 7,
                                             1, 1, output)
                      .error == CaptureError::InvalidSource,
          "inactive/missing scenes cannot act as authoritative source");
  runtime::World editor;
  const auto editor_scene = editor.LoadScene("Editor is not authority");
  Require(editor.Activate(editor_scene) &&
              CaptureReplicatedTransformView(editor, editor_scene, source.mapping, {}, *interest, 7,
                                             1, 1, output)
                      .error == CaptureError::InvalidSource,
          "Editor World cannot be admitted as Play authority");
  std::vector<runtime::Id> oversized(4097, source.child);
  Require(capture(oversized, *interest).error == CaptureError::InvalidSource,
          "candidate count preflight bounds source work");
  BadInterest invalid;
  Require(capture(std::array{source.child}, invalid).view_error ==
                  EntityViewError::InvalidInterest &&
              output == saved,
          "unknown provider IDs reject through exact existing selection contract");
  EntityViewLimits limits;
  limits.maximum_bytes = 40;
  Require(capture(std::array{source.child}, *interest, limits).view_error ==
                  EntityViewError::Capacity &&
              output == saved,
          "selected transform cannot silently truncate at byte budget");
  limits.maximum_bytes = 39;
  Require(capture(std::array{source.child}, *interest, limits).view_error ==
              EntityViewError::InvalidLimits,
          "invalid view options reject explicitly");
  source.Set({1e9, 0, 0}, {1, 0, 0});
  Require(capture(std::array{source.child, source.parent}, *interest).error ==
                  CaptureError::InvalidTransform &&
              output == saved,
          "valid Runtime hierarchy outside network TRS bound refuses");
  source.Set({0, 0, 0}, {1, 0, 0});
  const auto none = Select({}, std::array{source.parent_network, source.child_network});
  source.Set({1e9 + 1, 0, 0}, {0, 0, 0});
  Require(capture(std::array{source.parent}, *none).error == CaptureError::InvalidTransform &&
              output == saved,
          "all explicit candidates must be encodable even outside interest");
  source.Set({}, {});
  const auto maximum = std::numeric_limits<std::uint64_t>::max();
  Require(CaptureReplicatedTransformView(source.world, source.scene, source.mapping,
                                         std::array{source.child}, *interest, 7, maximum, maximum,
                                         output)
                      .error == CaptureError::None &&
              output.epoch == maximum && output.id == maximum,
          "terminal host identities are values without implicit increment/wrap");
  saved = output;
  Require(CaptureReplicatedTransformView(source.world, source.scene, source.mapping,
                                         std::array{source.child}, *interest, 0, 1, 1, output)
                      .view_error == EntityViewError::Malformed &&
              output == saved,
          "zero viewer refuses without global fallback");
  Require(source.world.RequestUnload(source.scene) &&
              capture(std::array{source.child}, *interest).error == CaptureError::InvalidSource &&
              output == saved,
          "unloading source cannot publish stale scene poses");
  AllocationRollback();
  Source many;
  std::vector<runtime::Id> locals;
  std::vector<NetworkEntityID> networks;
  for (unsigned i = 0; i < 4094; ++i) {
    auto id = many.world.CreateEntity(many.scene).id;
    locals.push_back(id);
    networks.push_back(*many.mapping.Spawn(id));
  }
  auto few = Select(std::span<const NetworkEntityID>(networks).first(64), networks);
  Require(CaptureReplicatedTransformView(many.world, many.scene, many.mapping, locals, *few, 7, 1,
                                         1, output)
                      .error == CaptureError::None &&
              output.entities.size() == 64,
          "4096-entity source and inspected scan with exact64 complete selected records");
  auto too_many = Select(std::span<const NetworkEntityID>(networks).first(65), networks);
  saved = output;
  Require(CaptureReplicatedTransformView(many.world, many.scene, many.mapping, locals, *too_many, 7,
                                         1, 2, output)
                      .view_error == EntityViewError::Capacity &&
              output == saved,
          "65 selected entities refuse whole view");
  (void)many.world.CreateEntity(many.scene);
  Require(CaptureReplicatedTransformView(many.world, many.scene, many.mapping, locals, *few, 7, 1,
                                         2, output)
                      .error == CaptureError::InvalidSource &&
              output == saved,
          "scene cardinality bounded even when explicit candidate list is smaller");
  std::cout << "NETWORK_REPLICATED_CAPTURE_LIMITS candidates4096=1 selected64=1 mapping=1 scene=1 "
               "typed_bounds=1 interest=1 bytes=1 uint64_max=1 allocation=1 rollback=1\n";
}
void Emit() {
  Source source;
  const auto interest = source.Interest();
  EntityViewFrame output;
  std::cout << '[';
  for (unsigned i = 0; i < 3; ++i) {
    if (i)
      std::cout << ',';
    const double half = std::sqrt(0.5);
    if (i == 1)
      source.Set({10, 20, 30, 0, 0, half, half, 2, 2, 4}, {1, 2, 3});
    if (i == 2)
      source.Set({-10, -20, -30, 0, 0, 0, 1, -2, 3, 0.5}, {1, -2, 4});
    Require(CaptureReplicatedTransformView(source.world, source.scene, source.mapping,
                                           std::array{source.child}, *interest, 7, 2, i + 1, output)
                    .error == CaptureError::None,
            "independent process actual source hierarchy capture");
    std::cout << '"';
    for (auto b : output.entities[0].fields[0].payload)
      std::cout << std::hex << std::setw(2) << std::setfill('0') << std::to_integer<unsigned>(b);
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
      Require(false, "unknown capture mode");
    return 0;
  } catch (const std::exception &e) {
    allocation_failure_after = -1;
    std::cerr << e.what() << '\n';
    return 1;
  }
}
