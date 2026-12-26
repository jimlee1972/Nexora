#include "../../Apps/TwoDPlayer/GenerationServices.h"
#include "../../Apps/TwoDPlayer/MeshFx.h"
#include "../../Engine/TwoD/src/MeshFxOrdering.h"
#include <limits>
#include <stdexcept>

using namespace nexora;
namespace {
void Check(bool condition, const char *message) {
  if (!condition)
    throw std::runtime_error(message);
}
// Both windings must produce the same seam, including alpha.
static_assert([] {
  constexpr NexoraMeshFxVertexV1 a{-1, 0, -1, 0, 0, 0}, b{1, 0, 1, 1, 1, 0xffffffff};
  const auto forward = twod::detail::meshfx::Intersect(a, b, -1, 1);
  const auto reverse = twod::detail::meshfx::Intersect(b, a, 1, -1);
  return forward.x == 0 && forward.z == 0 && forward.u == .5F && forward.v == .5F &&
         forward.rgba == 0x80808080 && forward.x == reverse.x && forward.u == reverse.u &&
         forward.rgba == reverse.rgba;
}());

void CheckOrdering() {
  using Triangle = twod::MeshFxTriangles::value_type;
  const Triangle ground{
      {{-2, -2, 0, 0, 0, 0xff0000ff}, {2, -2, 0, 1, 0, 0xff0000ff}, {0, 2, 0, 0, 1, 0xff0000ff}}};
  const Triangle crossing{
      {{-1, 0, -1, 0, 0, 0}, {1, 0, 1, 1, 1, 0xffffffff}, {0, 1, 0, 0, 1, 0xff00ff00}}};
  for (auto plane : {ground, Triangle{ground[2], ground[1], ground[0]}}) {
    const auto ordered = twod::detail::OrderMeshFaces({{plane, 0}, {crossing, 1}}, 0, 1);
    Check(ordered.size() == 3 && ordered[1].vertices[0].rgba == 0xff0000ff,
          "plane between cut pieces");
    Check(ordered.front().source == 1 && ordered[1].source == 0 && ordered.back().source == 1,
          "split retains source draw");
    Check(ordered.front().vertices[0].z == -1 && ordered.back().vertices[1].z == 1,
          "far and near sides");
    for (const auto &cut : {ordered.front().vertices[1], ordered.back().vertices[0]})
      Check(cut.x == 0 && cut.z == 0 && cut.u == .5F && cut.v == .5F && cut.rgba == 0x80808080,
            "shared edge interpolates all channels");
  }
  auto tilted = crossing;
  tilted[2].z = 1;
  auto pieces = twod::detail::OrderMeshFaces({{ground, 0}, {tilted, 1}}, 0, 1);
  Check(pieces.size() == 4 && pieces[1].vertices[0].rgba == 0xff0000ff, "triangulate clipped quad");
  auto flat = ground;
  flat[0].rgba = 7;
  auto same = twod::detail::OrderMeshFaces({{ground, 0}, {flat, 1}}, 0, 1);
  Check(same.size() == 2 && same.back().vertices[0].rgba == 7, "coplanar submission order");
  twod::detail::meshfx::Faces large(513, {ground, 0});
  for (auto &v : large.front().vertices)
    v.z = 2;
  large.front().source = 99;
  auto fallback = twod::detail::OrderMeshFaces(large, 0, 1);
  Check(fallback.size() == large.size() && fallback.back().vertices[0].z == 2 &&
            fallback.back().source == 99,
        "bounded depth fallback");
  twod::detail::meshfx::Ordering limited{0, 1, 1};
  limited.Visit({{crossing, 0}, {ground, 1}, {tilted, 2}}, 0);
  Check(limited.output.size() == 3 && limited.splits == 0,
        "discard incomplete partition on exhaustion");
}
} // namespace

int main() {
  CheckOrdering();
  auto atlas = std::make_shared<twod::Atlas>();
  atlas->id = {1, 2};
  atlas->width = atlas->height = 3;
  atlas->rgba.resize(36, std::byte{255});
  atlas->regions.push_back({1, 1, 1, 1, 1});
  auto second = std::make_shared<twod::Atlas>(*atlas);
  second->id = {1, 3};
  second->width = 6;
  second->rgba.resize(72, std::byte{255});
  second->regions = {{2, 1, 1, 2, 1}};
  const twod::AtlasResolver resolve = [&](auto id) -> std::optional<twod::AtlasBinding> {
    if (id == second->id)
      return twod::AtlasBinding{second, 8};
    if (id != atlas->id)
      return {};
    return twod::AtlasBinding{atlas, 7};
  };
  namespace detail = nexora::player::detail;
  detail::GenerationServiceStats stats{};
  detail::GenerationAdmission admission{detail::GenerationPhase::Active, stats};
  detail::ServiceGate<NexoraMeshFxApiV1> gate(admission);
  detail::MeshFxFrame frame;
  const auto api = detail::GuardService(gate, frame.Api());
  Check(api.submit(api.context, nullptr, 0) == NEXORA_GAMEPLAY_ERROR_LIFECYCLE, "outside update");
  frame.Begin(resolve);
  NexoraMeshFxVertexV1 vertices[] = {{0, 0, 2, 0, 0, 0xff0000ff}, {1, 0, 2, 1, 0, 0xffffffff},
                                     {0, 1, 2, 0, 1, 0xffffffff}, {0, 0, 0, 0, 0, 0xff00ff00},
                                     {1, 0, 0, 1, 0, 0xffffffff}, {0, 1, 0, 0, 1, 0xffffffff}};
  NexoraMeshFxDrawV1 draw{1, 2, 1, 0, 0, 100, vertices, 6};
  Check(api.submit(api.context, &draw, 1) == 0, "valid triangle pair");
  vertices[0].z = std::numeric_limits<float>::quiet_NaN();
  Check(api.submit(api.context, &draw, 1) == -1, "reject NaN and preserve copied geometry");
  draw.vertex_count = 4;
  Check(api.submit(api.context, &draw, 1) == -1, "incomplete triangle");
  draw.vertex_count = NEXORA_MESH_FX_MAX_VERTICES + 3;
  Check(api.submit(api.context, &draw, 1) == -1, "budget checked before read");
  admission.phase = detail::GenerationPhase::Retired;
  Check(api.submit(api.context, nullptr, 0) == -2, "retired generation");
  admission.phase = detail::GenerationPhase::Active;
  frame.End();
  twod::SpriteInstance actor{};
  actor.id = 1;
  actor.sprite.atlas = atlas->id;
  actor.sprite.region = 1;
  actor.matrix = runtime::ToMatrix({});
  std::vector<twod::SpriteInstance> instances{actor};
  uint64_t id = actor.id;
  frame.Append(instances, id);
  twod::Camera camera{{}, 10, 0, 100, 100};
  auto result = twod::ExtractSprites(instances, camera, resolve);
  Check(result && result->hasMesh && result->statistics.visible == 2 &&
            result->vertices.size() == 10 && result->indices.size() == 12,
        "offscreen sort anchor must not cull world geometry");
  Check(result->vertices[0].color == 0xff00ff00 && result->vertices[3].color == 0xff0000ff &&
            result->vertices[3].position[1] == 30 && result->vertices[3].uv[0] == .5F,
        "depth, height and atlas mapping before actor");
  auto uploads = result->Uploads();
  Check(bool(Nexora::Presentation::PrepareSpriteDraws({result->vertices,
                                                       std::as_bytes(std::span(result->indices)),
                                                       result->batches, uploads, true},
                                                      {}, 100, 100, !result->hasMesh)),
        "mixed packet");
  auto rotated = camera;
  rotated.rotationRadians = 1.57079633F;
  result = twod::ExtractSprites(instances, rotated, resolve);
  Check(result && result->vertices[4].position[1] == 40, "rotate ground but keep height upright");
  auto distant = camera;
  distant.center.x = 100;
  result = twod::ExtractSprites(instances, distant, resolve);
  Check(result && !result->hasMesh && result->statistics.culled == 2, "cull complete mesh");
  auto crossing = std::make_shared<twod::MeshFxTriangles>(*instances.back().mesh);
  (*crossing)[0][0].z = -1;
  (*crossing)[0][1].z = 1;
  (*crossing)[0][2].z = 0;
  std::swap(crossing->front(), crossing->back());
  auto mixed = instances;
  mixed.back().mesh = crossing;
  result = twod::ExtractSprites(mixed, camera, resolve);
  Check(result && result->vertices.size() == 13 && result->indices.size() == 15 &&
            result->vertices[3].color == 0xff00ff00 && result->vertices[9].color == 0xffffffff,
        "split geometry stays inside the draw's sprite ordering slot");
  // Two different atlas bindings cross at z=0. The second draw appears on both sides.
  detail::ServiceGate<NexoraMeshFxApiV1> sharedGate(admission);
  const auto shared = detail::GuardService(sharedGate, frame.Api<true>());
  NexoraMeshFxDrawV1 pair[] = {{1, 2, 1, 0, 0, 0, crossing->front().data(), 3},
                               {1, 3, 2, 0, 0, 0, crossing->back().data(), 3}};
  const auto submitPair = [&](const NexoraMeshFxApiV1 &table) {
    frame.Begin(resolve);
    Check(table.submit(table.context, pair, 2) == 0, "pair submission");
    frame.End();
    std::vector<twod::SpriteInstance> entries;
    uint64_t next = 0;
    frame.Append(entries, next);
    return entries;
  };
  auto separate = submitPair(api);
  result = twod::ExtractSprites(separate, camera, resolve);
  Check(result && result->vertices.size() == 6 && result->batches.size() == 2 &&
            result->batches.front().textureId == 7,
        "legacy independent draws");
  auto together = submitPair(shared);
  result = twod::ExtractSprites(together, camera, resolve);
  Check(result && result->statistics.visible == 2 && result->statistics.culled == 0 &&
            result->vertices.size() == 9 && result->batches.size() == 3 &&
            result->batches[0].textureId == 8 && result->batches[1].textureId == 7 &&
            result->batches[2].textureId == 8 && result->batches[2].indexOffset == 6 &&
            result->vertices[0].uv[0] == .25F && result->vertices[3].uv[0] == .5F &&
            result->vertices[6].uv[0] == result->vertices[1].uv[0],
        "cross-atlas split preserves region UV, batch order and per-draw counts");
  auto between = together;
  between[1].id = 3;
  between.push_back(actor);
  between.back().id = 2;
  result = twod::ExtractSprites(between, camera, resolve);
  Check(result && result->vertices.size() == 10 && result->vertices[3].color == 0xffffffff,
        "intervening actor stops shared depth");
  const twod::SortingGroup groups[] = {{11}, {12}};
  const twod::SortingGroupMember members[] = {{1, 11}, {2, 12}};
  result = twod::ExtractSprites(together, camera, resolve, {}, twod::SpriteSorting{groups, members},
                                {}, {});
  Check(result && result->vertices.size() == 6, "explicit sorting groups isolate effects");
  pair[1].sort_y = 1;
  auto shifted = submitPair(shared);
  Check(shifted[0].meshDepthGroup != shifted[1].meshDepthGroup, "different Y starts a new group");
  result = twod::ExtractSprites(shifted, camera, resolve);
  Check(result && result->vertices.size() == 6 && result->batches.front().textureId == 8,
        "Y sort supersedes shared depth");
  frame.Begin(resolve);
  admission.phase = detail::GenerationPhase::Retired;
  Check(shared.submit(shared.context, pair, 2) == NEXORA_GAMEPLAY_ERROR_UNSUPPORTED,
        "shared depth rejects a retired generation");
  admission.phase = detail::GenerationPhase::Active;
  frame.End();

  instances.back().sprite.layer = 1;
  result = twod::ExtractSprites(instances, camera, resolve);
  Check(result && result->vertices[4].color == 0xff00ff00, "layer overrides Y");
  frame.Begin(resolve);
  frame.End();
  instances.resize(1);
  frame.Append(instances, id);
  result = twod::ExtractSprites(instances, camera, resolve);
  Check(result && !result->hasMesh && result->vertices.size() == 4, "next frame restores quads");
}
