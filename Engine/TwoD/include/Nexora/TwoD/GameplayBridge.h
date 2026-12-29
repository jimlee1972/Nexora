#pragma once
#include "Nexora/TwoD/Lifecycle.h"
#include "Nexora/TwoD/Tilemap.h"
#include "nexora/nexora.h"
#include <memory>

namespace nexora::twod {
class SceneSession;
class GameSpriteSession;
class GameSpriteAssets;
using ClipResolver = std::function<std::shared_ptr<const Clip>(AssetId)>;
// Borrowed scene/World/Tilemap must outlive this owner and every module using its API.
// API callbacks serialize on the construction thread and never expose C++ storage.
class NEXORA_2D_API GameplayBridge final {
public:
  GameplayBridge(runtime::World &, SpriteScene &, ClipResolver = {}, Tilemap * = nullptr,
                 InstancePool * = nullptr);
  // Catalog mode routes entity access/queries across all live instances; Tilemap operations
  // address the primary scene. Session and World must outlive this stable API context.
  GameplayBridge(runtime::World &, SceneSession &, ClipResolver = {}, InstancePool * = nullptr);
  // Main packaged games retain the Runtime scene service and the same World. This optional
  // metadata router provides no second scene loader or Tilemap capability.
  GameplayBridge(runtime::World &, GameSpriteSession &, ClipResolver = {},
                 InstancePool * = nullptr);
  ~GameplayBridge();
  // Single-scene embedding: bind the optional Tilemap's local grid to a live entity.
  [[nodiscard]] bool SetTilemapAnchor(runtime::Id) noexcept;
  [[nodiscard]] bool PrepareAnimations();
  // Authored game graphs on a freshly prepared session. Runtime API edits,
  // pooled targets and simulated bodies require a separate owner checkpoint.
  // Returns no value after a successful API borrow or full state import.
  // Preserve the full owner checkpoint on subsequent saves in that case.
  [[nodiscard]] std::optional<Bytes> SaveAuthoredPlayback() const;
  [[nodiscard]] bool RestoreAuthoredPlayback(std::span<const std::byte> bytes);
  [[nodiscard]] bool AdvanceSimulation(double, std::string *error = nullptr);
#if defined(NEXORA_HAS_PHYSICS_2D)
  [[nodiscard]] bool AdvancePhysics(double, std::string *error = nullptr);
#endif
  GameplayBridge(const GameplayBridge &) = delete;
  GameplayBridge &operator=(const GameplayBridge &) = delete;
  // Optional owner-thread veto runs before synchronization for every cached API entry.
  // The borrowed context must outlive this bridge. The callback must not reenter the bridge.
  using ApiVeto = bool (*)(void *) noexcept;
  [[nodiscard]] bool SetApiVeto(void *context, ApiVeto) noexcept;
  // Caller sets output->struct_size. Failure leaves output unchanged.
  [[nodiscard]] int32_t GetApi(NexoraTwoDApiV1 *output) noexcept;
  [[nodiscard]] int32_t GetSourceApi(NexoraTwoDSourceApiV1 *output) noexcept;
  [[nodiscard]] int32_t GetExtensionApi(std::uint64_t kind, std::uint32_t version, void *output,
                                        std::uint32_t capacity) noexcept;
  // Rendering remains host-owned. Width/height are supplied by the current surface.
  [[nodiscard]] Camera RenderCamera(std::uint32_t width, std::uint32_t height) const;
  // Call for each WorldCommandBuffer::LastDestroyed(), including descendants, before teardown.
  void ForgetEntity(runtime::Id);
  // Owner-thread unpublished branch over identical cloned World/scene/pool/tile state.
  // Copies camera, animation clocks and query snapshots, plus the host-owned clip resolver.
  // All borrowed owners/resolver captures outlive this branch; allocation may throw.
  // These single-scene operations reject scene-session/main-game bridges without changing owners.
  [[nodiscard]] std::unique_ptr<GameplayBridge> ForkForReload(runtime::World &, SpriteScene &,
                                                              Tilemap * = nullptr,
                                                              InstancePool * = nullptr) const;
  // Retarget only after the embedding moves identical state at commit/retirement. Keeps the
  // API context address and animation clocks; fails without writes on invalid bindings/reentry.
  [[nodiscard]] bool RebindForReload(runtime::World &, SpriteScene &, Tilemap * = nullptr,
                                     InstancePool * = nullptr) noexcept;

private:
  friend class GameplayGeneration;
  [[nodiscard]] std::optional<Bytes> Checkpoint() const;
  bool RestoreCheckpoint(std::span<const std::byte>);
  friend class GameSpriteSession;
  struct AssetUpdate;
  [[nodiscard]] std::shared_ptr<AssetUpdate>
  StageAssets(const GameSpriteAssets &, std::unordered_map<runtime::Id, Sprite> &, std::string *);
  void CommitAssets(AssetUpdate &) noexcept;
  [[nodiscard]] bool HasPlayback(runtime::Id) const noexcept;
  [[nodiscard]] std::vector<AssetId> PlaybackRoots() const;
  [[nodiscard]] const Sprite *StagedPoolSprite(const AssetUpdate &, const Sprite *) const noexcept;
  [[nodiscard]] bool CanStage() const noexcept;
  void CopyStagedState(GameplayBridge &) const;
  void RebindGameWorld(runtime::World &) noexcept;
  struct State;
  std::unique_ptr<State> state_;
};
} // namespace nexora::twod
