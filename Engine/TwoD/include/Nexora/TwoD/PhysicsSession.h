#pragma once
#include "Nexora/TwoD/GameplayBridge.h"
#if defined(NEXORA_HAS_PHYSICS_2D)
namespace nexora::twod {
struct PhysicsSceneView final {
  const SpriteScene *scene{};
  const Tilemap *tiles{};
  runtime::Id tileAnchor{};
};
struct PhysicsOwner final {
  enum class Kind : std::uint32_t { Entity, Instance, Tilemap };
  Kind kind{};
  runtime::Id entity{};
  InstanceHandle instance{};
};
// Optional live solver binding on an existing Play World. No scene/asset/native draw owner.
class NEXORA_2D_API PhysicsSession final {
public:
  PhysicsSession(runtime::World &, InstancePool * = nullptr);
  ~PhysicsSession();
  PhysicsSession(const PhysicsSession &) = delete;
  PhysicsSession &operator=(const PhysicsSession &) = delete;
  [[nodiscard]] bool Synchronize(const runtime::World &, std::span<const PhysicsSceneView>,
                                 std::string *error = nullptr);
  [[nodiscard]] bool Advance(double, std::span<const PhysicsSceneView>,
                             std::string *error = nullptr);
  [[nodiscard]] bool SetEntityBody(SpriteScene &, runtime::Id, std::optional<physics2d::BodyDef>,
                                   std::span<const PhysicsSceneView>);
  [[nodiscard]] bool SetInstanceBody(InstanceHandle, std::optional<physics2d::BodyDef>);
  [[nodiscard]] std::optional<physics2d::Handle> EntityBody(runtime::Id) const;
  [[nodiscard]] std::optional<physics2d::Handle> InstanceBody(InstanceHandle) const;
  [[nodiscard]] std::optional<PhysicsOwner> Describe(physics2d::Handle) const;
  [[nodiscard]] physics2d::World *Solver() noexcept;
  [[nodiscard]] const physics2d::World *Solver() const noexcept;
  [[nodiscard]] physics2d::WorldDef Settings() const;
  bool Configure(physics2d::WorldDef);
  [[nodiscard]] std::unique_ptr<PhysicsSession> Fork(runtime::World &, InstancePool *) const;
  bool Rebind(runtime::World &, InstancePool *) noexcept;
  void ForgetEntity(runtime::Id);

private:
  friend class GameSpriteSession;
  [[nodiscard]] std::optional<Bytes> Checkpoint() const;
  bool RestoreCheckpoint(std::span<const std::byte>);
  struct State;
  std::unique_ptr<State> state_;
};
} // namespace nexora::twod
#endif
