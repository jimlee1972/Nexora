#include "Nexora/AIIntegration/NavMeshCharacterFollower.h"

#include <algorithm>
#include <cmath>

namespace nexora::ai::integration {
namespace {
bool Finite(runtime::SimulationVector v) {
  return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z) &&
         std::abs(v.x) <= 1000000 && std::abs(v.y) <= 1000000 && std::abs(v.z) <= 1000000;
}
Vec3 Position(const runtime::CharacterState &state) {
  return {state.position.x, state.position.y, state.position.z};
}
double Distance(Vec3 a, Vec3 b) { return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z); }
} // namespace
bool NavMeshCharacterFollower::Adopt(const NavigationPath &path, Vec3 start, Vec3 goal) {
  if (!navigation_.Resolve(path, start, goal))
    return false;
  auto owned = path;
  path_ = std::move(owned);
  goal_ = goal;
  first_ = 0;
  return true;
}
void NavMeshCharacterFollower::Cancel() {
  path_.reset();
  first_ = 0;
}
NavMeshFollowFrame NavMeshCharacterFollower::Hold(runtime::CharacterState &state,
                                                  std::uint64_t tick, NavMeshFollowStatus status) {
  state.velocity = {};
  if (status == NavMeshFollowStatus::WaitingForCollision) {
    state.ground = runtime::CharacterGroundState::StreamingPending;
    state.ground_body = 0;
  }
  motor_ = {};
  last_tick_ = tick;
  return {status, {}};
}
std::optional<NavMeshFollowFrame>
NavMeshCharacterFollower::Tick(runtime::CharacterState &state, double seconds,
                               const runtime::PhysicsWorld &physics,
                               const runtime::CharacterController &controller, std::uint64_t tick,
                               NavMeshFollowSettings settings, bool collision_ready) {
  if (!Finite(state.position) || !Finite(state.velocity) || !std::isfinite(seconds) ||
      seconds <= 0 || seconds > .25 || !std::isfinite(settings.speed) || settings.speed < 0 ||
      settings.speed > 5 || !std::isfinite(settings.arrival_distance) ||
      settings.arrival_distance <= 0 || settings.arrival_distance > 1 ||
      (last_tick_ && tick <= *last_tick_))
    return {};
  if (!path_)
    return Hold(state, tick, NavMeshFollowStatus::Idle);
  if (path_->generation != navigation_.Mesh().World().Generation())
    return Hold(state, tick, NavMeshFollowStatus::NeedsPath);
  const auto remaining = std::span(path_->nodes).subspan(first_);
  NavigationPath suffix{
      {path_->nodes.begin() + static_cast<std::ptrdiff_t>(first_), path_->nodes.end()},
      path_->generation,
      {}};
  const auto surface = navigation_.Resolve(suffix, Position(state), goal_);
  if (!surface)
    return Hold(state, tick, NavMeshFollowStatus::NeedsPath);
  if (!collision_ready)
    return Hold(state, tick, NavMeshFollowStatus::WaitingForCollision);
  const auto destination = surface->waypoints.back();
  if (Distance(Position(state), destination) <= settings.arrival_distance)
    return Hold(state, tick, NavMeshFollowStatus::Arrived);
  if (settings.speed == 0)
    return Hold(state, tick, NavMeshFollowStatus::Paused);
  // Never spend leftover distance around a corner in the same tick. Re-funnel only from actual
  // position; no planned-distance cursor advancement when the controller blocks or steps.
  const auto targets = std::span(surface->waypoints).subspan(1);
  const auto target = std::ranges::find_if(
      targets, [&](Vec3 p) { return p.x != state.position.x || p.z != state.position.z; });
  if (target == targets.end())
    return Hold(state, tick, NavMeshFollowStatus::Blocked);
  const auto dx = target->x - state.position.x, dz = target->z - state.position.z;
  const auto distance = std::hypot(dx, dz);
  const auto travel = (std::min)(settings.speed * seconds, distance);
  const auto origin = surface->waypoints.front();
  const auto fraction = travel / distance;
  const Vec3 planned{origin.x + (target->x - origin.x) * fraction,
                     origin.y + (target->y - origin.y) * fraction,
                     origin.z + (target->z - origin.z) * fraction};
  const auto planned_node = navigation_.Mesh().Locate(planned, remaining);
  if (!planned_node)
    return Hold(state, tick, NavMeshFollowStatus::NeedsPath);
  const auto planned_count =
      static_cast<std::size_t>(std::ranges::find(remaining, *planned_node) - remaining.begin()) + 1;
  runtime::CharacterInput input;
  input.move_x = dx / distance * travel / seconds / 5;
  input.move_z = dz / distance * travel / seconds / 5;
  auto candidate = state;
  auto motor = motor_;
  const auto movement = motor.Tick(candidate, input, seconds, physics, controller);
  if (!Finite(candidate.position) || !Finite(candidate.velocity) ||
      !Finite(movement.requested_motion) || !Finite(movement.actual_motion) ||
      !Finite(movement.motion_error) || !Finite(movement.desired_velocity) ||
      !Finite(movement.resolved_velocity) || !Finite(movement.ground_normal))
    return {}; // Motor math refusal never publishes an actor/cursor/tick update.
  // A step/collision correction cannot jump to a later overlapping floor/loop in the corridor.
  const auto admitted = remaining.first(planned_count);
  const auto actual_node = navigation_.Mesh().Locate(Position(candidate), admitted);
  if (!actual_node)
    return Hold(state, tick, NavMeshFollowStatus::NeedsPath);
  const auto actual_index =
      first_ +
      static_cast<std::size_t>(std::ranges::find(admitted, *actual_node) - admitted.begin());
  const bool arrived = Distance(Position(candidate), destination) <= settings.arrival_distance;
  const bool blocked = movement.actual_motion.x == 0 && movement.actual_motion.z == 0;
  state = candidate;
  if (arrived)
    state.velocity = {};
  motor_ = std::move(motor);
  first_ = actual_index;
  last_tick_ = tick;
  return NavMeshFollowFrame{arrived   ? NavMeshFollowStatus::Arrived
                            : blocked ? NavMeshFollowStatus::Blocked
                                      : NavMeshFollowStatus::Following,
                            movement};
}
} // namespace nexora::ai::integration
