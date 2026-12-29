#pragma once
#include "Nexora/Math/Math.h"
#include "Nexora/Presentation/RenderSurface.h"
#include "Nexora/Runtime/Runtime.h"
#include "Nexora/TwoD/AnimationStateMachine.h"
#include "Nexora/TwoD/Assets.h"
#include "Nexora/TwoD/Queries.h"
#include "Nexora/TwoD/SpriteMasks.h"
#if defined(NEXORA_HAS_PHYSICS_2D)
#include "Nexora/Physics2D/Codec.h"
#endif
#include "nexora/gameplay_mesh_fx.h"
#include <array>
#include <functional>
#include <map>
#include <memory>

namespace nexora::twod {
enum class SpriteDrawMode : std::uint8_t { Simple = 0, Sliced = 1, Tiled = 2 };
struct SpriteRenderSettings final {
  SpriteDrawMode mode{SpriteDrawMode::Simple};
  math::Vector2 size{1, 1};
  // A live group anchor; zero inherits the scene hierarchy (ungrouped for pooled values).
  runtime::Id sortingGroup{};
  friend bool operator==(const SpriteRenderSettings &a, const SpriteRenderSettings &b) {
    return a.mode == b.mode && a.size.x == b.size.x && a.size.y == b.size.y &&
           a.sortingGroup == b.sortingGroup;
  }
};
struct SortingGroupSettings final {
  std::int32_t layer{}, order{};
  bool sortY{};
  friend bool operator==(const SortingGroupSettings &, const SortingGroupSettings &) = default;
};
struct Sprite final {
  AssetId atlas;
  std::uint32_t region{};
  math::Vector2 size{1, 1}, pivot{0.5F, 0.5F};
  std::array<float, 4> color{1, 1, 1, 1};
  std::int32_t layer{}, order{};
  bool flipX{}, flipY{}, sortY{}, visible{true};
  // Stable optional source identity. Source geometry overrides Atlas/region/size/pivot
  // during source-aware extraction; styles and the World/Y-sort anchor remain authored.
  std::optional<AssetId> source{};
  SpriteRenderSettings render{};
  SpriteMaskReceiver mask{};
};
[[nodiscard]] NEXORA_2D_API bool ValidateSprite(const Sprite &sprite) noexcept;
struct Camera final {
  math::Vector2 center{};
  float verticalSize{20}, rotationRadians{};
  std::uint32_t width{1280}, height{720};
};
struct AtlasBinding final {
  std::shared_ptr<const Atlas> atlas;
  std::uint64_t texture{};
};
using SpriteAssetResolver = std::function<std::shared_ptr<const SpriteAsset>(AssetId)>;
using AtlasResolver = std::function<std::optional<AtlasBinding>(AssetId)>;
using SpriteAssetResolver = std::function<std::shared_ptr<const SpriteAsset>(AssetId)>;
struct FrameStatistics final {
  std::size_t input{}, visible{}, culled{}, unavailable{}, batches{}, vertices{}, indices{};
  double coveredPixels{};
};
struct NEXORA_2D_API SpriteFrame final {
  std::vector<Nexora::Presentation::UiVertex> vertices;
  std::vector<std::uint32_t> indices;
  std::vector<Nexora::Presentation::UiDrawCommand> batches;
  std::vector<AtlasBinding> retainedAtlases;
  std::vector<Nexora::Presentation::TwoDLightingStyle> lightingStyles;
  FrameStatistics statistics;
  bool hasMesh{};
  [[nodiscard]] std::vector<Nexora::Presentation::UiTextureUpload> Uploads() const;
  void OffsetViewport(std::uint32_t x, std::uint32_t y);
  [[nodiscard]] Nexora::Presentation::SurfaceStatus
  Draw(Nexora::Presentation::RenderSurface &surface,
       const Nexora::Presentation::UiDrawData &overlay = {},
       std::uint32_t background = 0xFF29140A) const;
  [[nodiscard]] Nexora::Presentation::SurfaceStatus DrawLinear(
      Nexora::Presentation::RenderSurface &, const Nexora::Presentation::TwoDLightingUniform &,
      const Nexora::Presentation::UiDrawData &overlay = {},
      const std::array<std::uint32_t, 4> &viewport = {}, std::uint32_t background = 0xFF000000,
      std::span<const Nexora::Presentation::TwoDShadowEdge> edges = {},
      std::uint64_t effectsRevision = 0,
      const std::vector<Nexora::Presentation::UiTextureUpload> *prepared = nullptr) const;
};
struct Collider final {
  ShapeKind kind{ShapeKind::Circle};
  math::Vector2 offset{}, halfExtent{0.5F, 0.5F};
  float radius{0.5F};
  std::uint32_t group{1}, mask{UINT32_MAX};
};
[[nodiscard]] NEXORA_2D_API bool ValidateCollider(const Collider &) noexcept;
struct SpriteLocalQuad final {
  math::Vector2 minimum{}, maximum{};
};
// Optional frame-local override; source canvas Pivot and Border/PPU remain authoritative.
struct SpriteDraw final {
  std::uint64_t instance{};
  SpriteDrawMode mode{SpriteDrawMode::Sliced};
  math::Vector2 size{1, 1};
};
struct SpritePatch final {
  SpriteLocalQuad quad;
  // Normalized within the original source region, in top-left texture coordinates.
  math::Vector2 uvMinimum{}, uvMaximum{1, 1};
  math::Vector2 sampleMinimum{}, sampleMaximum{1, 1};
};
[[nodiscard]] NEXORA_2D_API bool ValidateSpriteDraw(const SpriteDraw &) noexcept;
// Requires an untrimmed source. Border widths shrink proportionally if necessary.
// Tiled centers/edges repeat at source PPU and crop partial final tiles. No asset IO.
[[nodiscard]] NEXORA_2D_API std::optional<std::vector<SpritePatch>>
BuildSpritePatches(const SpriteAsset &, const SpriteDraw &, bool flipX = false, bool flipY = false,
                   std::size_t maximumQuads = 4096);
struct EmissionSource final {
  AssetId atlas;
  std::uint32_t region{};
  std::array<float, 3> color{1, 1, 1};
  float intensity{};
};
inline bool ValidMeshVertex(const NexoraMeshFxVertexV1 &v) noexcept {
  const auto coordinate = [](float value) { return value >= -1e12F && value <= 1e12F; };
  return coordinate(v.x) && coordinate(v.y) && coordinate(v.z) && v.u >= 0 && v.u <= 1 &&
         v.v >= 0 && v.v <= 1;
}
using MeshFxTriangles = std::vector<std::array<NexoraMeshFxVertexV1, 3>>;
struct SpriteInstance final {
  std::uint64_t id{};
  Sprite sprite;
  runtime::TransformMatrix matrix;
  // Optional pivot-relative geometry. Existing instances keep their historical size/pivot
  // behavior. World matrix and Y-sort anchor remain unchanged by source trimming.
  std::optional<SpriteLocalQuad> localQuad{};
  // Associated before sorting; never resolved through the resulting batch/array index.
  Nexora::Presentation::TwoDLightingStyle lighting{};
  std::optional<EmissionSource> emission{};
  std::shared_ptr<const MeshFxTriangles> mesh{};
  // Zero keeps independent draws. Only adjacent meshes with matching sort keys can share depth.
  std::uint32_t meshDepthGroup{};
};
// Explicit frame-local groups: a group is one sortable unit in its parent. Members
// retain their own layer/order/Y keys inside that unit. IDs have separate namespaces.
struct SortingGroup final {
  std::uint64_t id{}, parent{};
  std::int32_t layer{}, order{};
  double worldY{};
  bool sortY{};
};
struct SortingGroupMember final {
  std::uint64_t instance{}, group{};
};
struct SpriteSorting final {
  std::span<const SortingGroup> groups;
  std::span<const SortingGroupMember> members;
};
struct SceneSorting final {
  std::vector<SortingGroup> groups;
  std::vector<SortingGroupMember> members;
};
struct SpriteIdentity final {
  runtime::Id entity{};
  std::uint64_t instance{};
};
// Copies a styled instance, replaces Atlas/region/size and supplies source-derived geometry.
// Flip mirrors source geometry around the original Pivot and also uses existing UV flips.
// No input is retained or changed. Missing/mismatched Atlas regions reject; resolve again
// after an asset generation changes. Public C++ consumers rebuild; C/Zig wires are unchanged.
[[nodiscard]] NEXORA_2D_API std::optional<SpriteInstance>
ResolveSpriteAsset(const SpriteAsset &, const Atlas &, SpriteInstance instance);
[[nodiscard]] NEXORA_2D_API std::optional<SpriteFrame>
ExtractSprites(std::span<const SpriteInstance>, const Camera &, const AtlasResolver &);
// Resolves each source and Atlas once per call. Missing dependencies count as unavailable;
// invalid or mismatched published data rejects the frame. No cache survives the call.
[[nodiscard]] NEXORA_2D_API std::optional<SpriteFrame>
ExtractSprites(std::span<const SpriteInstance>, const Camera &, const AtlasResolver &,
               const SpriteAssetResolver &);
// At most 4096 groups, 32 group levels and one membership per input instance.
// Validates the complete graph (including hidden inputs) before asset callbacks.
// No caller memory is retained; no scene, pool, asset or wire format is modified.
[[nodiscard]] NEXORA_2D_API std::optional<SpriteFrame>
ExtractSprites(std::span<const SpriteInstance>, const Camera &, const AtlasResolver &,
               const SpriteAssetResolver &, const SpriteSorting &);
// Draw overrides require source-bound inputs. Filtered patches clamp samples within each slice.
// All prepared geometry, including culled parts, shares a 100,000-quad frame budget.
[[nodiscard]] NEXORA_2D_API std::optional<SpriteFrame>
ExtractSprites(std::span<const SpriteInstance>, const Camera &, const AtlasResolver &,
               const SpriteAssetResolver &, const SpriteSorting &, std::span<const SpriteDraw>);
[[nodiscard]] NEXORA_2D_API std::optional<SpriteFrame>
ExtractSprites(std::span<const SpriteInstance>, const Camera &, const AtlasResolver &,
               const SpriteAssetResolver &, const SpriteSorting &, std::span<const SpriteDraw>,
               const SpriteMasks &);
// Sprite state augments an existing World/scene. The World must outlive this owner; methods
// serialize with World mutations. No duplicate transforms or native backend objects are stored.
class NEXORA_2D_API SpriteScene final {
public:
  SpriteScene(runtime::World &world, runtime::Id scene);
  bool Set(runtime::Id entity, Sprite sprite);
  bool Remove(runtime::Id entity);
  void ForgetEntity(runtime::Id entity);
  bool SetSortingGroup(runtime::Id entity, SortingGroupSettings);
  bool RemoveSortingGroup(runtime::Id entity);
  [[nodiscard]] const SortingGroupSettings *FindSortingGroup(runtime::Id entity) const noexcept;
  [[nodiscard]] const std::map<runtime::Id, SortingGroupSettings> &SortingGroups() const noexcept {
    return groups_;
  }
  // Read the exact live/candidate World without retaining it. Groups inherit hierarchy anchors.
  [[nodiscard]] std::optional<SceneSorting> CollectSorting(const runtime::World &) const;
#if defined(NEXORA_HAS_PHYSICS_2D)
  bool SetBody(runtime::Id, physics2d::BodyDef);
  bool RemoveBody(runtime::Id);
  [[nodiscard]] const physics2d::BodyDef *FindBody(runtime::Id) const noexcept;
  [[nodiscard]] const std::map<runtime::Id, physics2d::BodyDef> &Bodies() const noexcept {
    return bodies_;
  }
#endif
  bool SetMask(runtime::Id, SpriteMaskSettings,
               std::span<const SpriteMaskReceiver> externalReceivers = {});
  bool RemoveMask(runtime::Id);
  [[nodiscard]] const std::map<runtime::Id, SpriteMaskSettings> &Masks() const noexcept {
    return masks_;
  }
  bool SetAnimator(runtime::Id, const AnimationGraph &);
  bool RemoveAnimator(runtime::Id);
  [[nodiscard]] const std::map<runtime::Id, std::shared_ptr<const AnimationGraph>> &
  Animators() const noexcept {
    return animators_;
  }
  bool SetCollider(runtime::Id entity, Collider collider);
  bool RemoveCollider(runtime::Id entity);
  [[nodiscard]] const Collider *FindCollider(runtime::Id entity) const noexcept;
  [[nodiscard]] std::optional<std::vector<Shape>> CollisionShapes() const;
  [[nodiscard]] const Sprite *Find(runtime::Id entity) const noexcept;
  [[nodiscard]] const std::map<runtime::Id, Sprite> &Sprites() const noexcept { return sprites_; }
  [[nodiscard]] std::optional<SpriteFrame> Extract(const Camera &camera,
                                                   const AtlasResolver &resolve) const;
  [[nodiscard]] std::optional<SpriteFrame> Extract(const Camera &camera,
                                                   const AtlasResolver &resolve,
                                                   const SpriteAssetResolver &sources) const;
  [[nodiscard]] std::optional<SpriteFrame> Extract(const Camera &camera,
                                                   const AtlasResolver &resolve,
                                                   const SpriteAssetResolver &sources,
                                                   const SpriteSorting &sorting) const;
  [[nodiscard]] std::optional<SpriteFrame>
  Extract(const Camera &camera, const AtlasResolver &resolve, const SpriteAssetResolver &sources,
          const SpriteSorting &sorting, std::span<const SpriteDraw> draws) const;
  [[nodiscard]] std::optional<Bytes> Snapshot() const;
  // Editor-only atomic replacement; parse/validate in a staging World before publishing.
  bool Restore(std::span<const std::byte> snapshot);
  [[nodiscard]] static std::optional<SpriteScene> Load(runtime::World &world,
                                                       std::span<const std::byte> snapshot);
  [[nodiscard]] runtime::Id SceneId() const noexcept { return scene_; }
  [[nodiscard]] runtime::World &WorldOwner() const noexcept { return *world_; }
  // Copies only metadata into an unpublished, already cloned Play World; no World writes.
  // Allocation can throw. Rejects an absent scene/entity or an Editor World.
  [[nodiscard]] std::optional<SpriteScene> ForkForReload(runtime::World &world) const;
  // Retarget after the embedding moves the identical World state during commit/retirement.
  // Validates membership without allocation; metadata/Find pointers remain unchanged.
  [[nodiscard]] bool RebindForReload(runtime::World &world) noexcept;

private:
  friend class SceneSession;
  friend class GameplayGeneration;
  friend class GameSpriteSession;
  friend class PhysicsSession;
  // Player checkpoints already carry the World in the enclosing session.
  [[nodiscard]] std::optional<Bytes> EncodeSnapshot(bool includeWorld) const;
  static std::optional<SpriteScene> LoadSnapshot(runtime::World &, std::span<const std::byte>,
                                                 std::optional<runtime::Id> existing);
  [[nodiscard]] bool CanRebindForReload(const runtime::World &) const noexcept;
  // Unpublished metadata is bound to the final World object, without inspecting/mutating its
  // current contents. GameSpriteSession validates against a separate read-only candidate view.
  struct PreparedMetadata {};
  SpriteScene(runtime::World &world, runtime::Id scene, PreparedMetadata) noexcept
      : world_(&world), scene_(scene) {}
  runtime::World *world_;
  runtime::Id scene_;
  std::map<runtime::Id, Sprite> sprites_;
  std::map<runtime::Id, Collider> colliders_;
  std::map<runtime::Id, SortingGroupSettings> groups_;
  std::map<runtime::Id, SpriteMaskSettings> masks_;
  std::map<runtime::Id, std::shared_ptr<const AnimationGraph>> animators_;
#if defined(NEXORA_HAS_PHYSICS_2D)
  std::map<runtime::Id, physics2d::BodyDef> bodies_;
#endif
};
// Translate scene entity memberships into the caller's combined scene/pool/tile draw namespace.
[[nodiscard]] NEXORA_2D_API std::optional<SceneSorting>
CollectFrameSorting(std::span<const SpriteScene *const>, const runtime::World &,
                    std::span<const SpriteIdentity>);
[[nodiscard]] NEXORA_2D_API std::optional<SceneSpriteMasks>
CollectFrameMasks(std::span<const SpriteScene *const>, const runtime::World &,
                  std::span<const SpriteIdentity>, std::span<const SpriteInstance>);

} // namespace nexora::twod
