#include "../../Apps/TwoDPlayer/GenerationServices.h"
#include "../../Apps/TwoDPlayer/MeshFx.h"
#include <limits>
#include <stdexcept>

using namespace nexora;
namespace {
void Check(bool condition, const char *message) {
  if (!condition)
    throw std::runtime_error(message);
}
} // namespace

int main() {
  auto atlas = std::make_shared<twod::Atlas>();
  atlas->id = {1, 2};
  atlas->width = atlas->height = 3;
  atlas->rgba.resize(36, std::byte{255});
  atlas->regions.push_back({1, 1, 1, 1, 1});
  const twod::AtlasResolver resolve = [&](auto id) -> std::optional<twod::AtlasBinding> {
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
