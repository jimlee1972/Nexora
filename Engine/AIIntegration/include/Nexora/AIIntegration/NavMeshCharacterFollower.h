#pragma once

#include "Nexora/AIIntegration/NavMeshCellStreamer.h"
#include "Nexora/Runtime/GameplaySimulation.h"

namespace nexora::runtime {
class World;
}
namespace nexora::ai::integration {
enum class NavMeshFollowStatus {
  Idle,
  Following,
  Arrived,
  Paused,
  WaitingForCollision,
  NeedsPath,
  Blocked
};
struct NavMeshFollowSettings final {
  double speed{3};               // Normal locomotion only, 0..5 world units/second.
  double arrival_distance{0.05}; // Positive 3D distance, at most one world unit.
};
struct NavMeshFollowFrame final {
  NavMeshFollowStatus status{NavMeshFollowStatus::Idle};
  // Present only after an actual collision-resolved motor tick, including a blocked tick.
  std::optional<runtime::CharacterMoveResult> movement;
};
// Caller-thread/non-reentrant surface consumer bound to one navigation/world lifetime. Owns a
// copied corridor and motor, never the character/physics/controller or query/source jobs.
class NEXORA_AI_INTEGRATION_API NavMeshCharacterFollower final {
public:
  explicit NavMeshCharacterFollower(const NavMeshCellStreamer &navigation)
      : navigation_(navigation) {}
  NavMeshCharacterFollower(const NavMeshCharacterFollower &) = delete;
  NavMeshCharacterFollower &operator=(const NavMeshCharacterFollower &) = delete;
  // Demand-aware full surface validation before owning replacement. Policy/action paths refuse.
  // Adoption/cancellation never move an actor or reset accepted tick identity.
  bool Adopt(const NavigationPath &path, Vec3 start, Vec3 goal);
  void Cancel();
  // Finite bounded actor/parameters, dt in (0,.25], strictly increasing accepted tick IDs.
  // Invalid input is nullopt without mutation. A valid hold clears velocity without displacement;
  // collision readiness is host-supplied, separate from selected resident navigation geometry.
  [[nodiscard]] std::optional<NavMeshFollowFrame>
  Tick(runtime::CharacterState &state, double seconds, const runtime::PhysicsWorld &physics,
       const runtime::CharacterController &controller, std::uint64_t tick,
       NavMeshFollowSettings settings = {}, bool collision_ready = true);
  // Same follower/motor decisions plus one parentless World root in a single transaction.
  // Retains destination rotation and scale; World publication is the last fallible operation.
  // Host serializes actor/navigation/World access and owns their association and lifetimes.
  [[nodiscard]] std::optional<NavMeshFollowFrame>
  TickWorld(runtime::World &world, std::uint64_t root_entity, runtime::CharacterState &state,
            double seconds, const runtime::PhysicsWorld &physics,
            const runtime::CharacterController &controller, std::uint64_t tick,
            NavMeshFollowSettings settings = {}, bool collision_ready = true);
  [[nodiscard]] std::optional<std::uint64_t> LastTick() const noexcept { return last_tick_; }

private:
  [[nodiscard]] std::optional<NavMeshFollowFrame>
  TickImpl(runtime::CharacterState &state, double seconds, const runtime::PhysicsWorld &physics,
           const runtime::CharacterController &controller, std::uint64_t tick,
           NavMeshFollowSettings settings, bool collision_ready, runtime::World *world,
           std::uint64_t root_entity);
  const NavMeshCellStreamer &navigation_;
  std::optional<NavigationPath> path_;
  Vec3 goal_{};
  std::size_t first_{};
  runtime::StandardCharacterMotor motor_;
  std::optional<std::uint64_t> last_tick_;
};
} // namespace nexora::ai::integration
