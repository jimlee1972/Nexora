#include "Nexora/MotionMatchingIntegration/CharacterRuntime.h"
#include "Nexora/MotionMatching/MotionFeatureBaker.h"

#include <cmath>
#include <type_traits>
#include <utility>

namespace nexora::animation::integration {
bool MotionMatchingCharacterRuntime::BindBaked(std::uint64_t generation, std::uint64_t skeleton,
                                               std::span<const std::int32_t> parents,
                                               std::span<const math::Matrix4> inverse_bind,
                                               std::span<const MotionMatchingClip> clips,
                                               const MotionFeatureBaker &features,
                                               MotionMatchingConfig config,
                                               math::Vector3 root_translation) {
  if (!features.Schema() || !features.MatchesSources(parents, clips))
    return false;
  return Bind(generation, skeleton, parents, inverse_bind, clips, *features.Schema(),
              features.Samples(), config, root_translation);
}
namespace {
bool Finite(runtime::SimulationVector value) {
  return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}
static_assert(std::is_nothrow_move_assignable_v<std::optional<MotionMatchingFrame>>);
static_assert(std::is_nothrow_copy_assignable_v<runtime::CharacterState>);
} // namespace
bool MotionMatchingCharacterRuntime::Bind(
    std::uint64_t generation, std::uint64_t skeleton, std::span<const std::int32_t> parents,
    std::span<const math::Matrix4> inverse_bind, std::span<const MotionMatchingClip> clips,
    PoseSearchSchema schema, std::span<const PoseSample> samples, MotionMatchingConfig config,
    math::Vector3 root_translation) {
  if (generation <= Generation())
    return false;
  auto playback = std::make_unique<MotionMatchingRuntime>();
  if (!playback->Bind(generation, skeleton, parents, inverse_bind, clips, std::move(schema),
                      samples, config, root_translation))
    return false;
  playback_ = std::move(playback);
  motor_ = {};
  visible_.reset();
  maximum_step_seconds_ = config.maximum_step_seconds;
  return true;
}
void MotionMatchingCharacterRuntime::Reset() noexcept {
  if (playback_)
    playback_->Reset();
  motor_ = {};
  visible_.reset();
}
std::uint64_t MotionMatchingCharacterRuntime::Generation() const noexcept {
  return playback_ ? playback_->Generation() : 0;
}
std::optional<std::uint64_t> MotionMatchingCharacterRuntime::CurrentClip() const noexcept {
  return playback_ ? playback_->CurrentClip() : std::nullopt;
}
double MotionMatchingCharacterRuntime::CurrentTime() const noexcept {
  return playback_ ? playback_->CurrentTime() : 0;
}
std::optional<MotionMatchingCharacterFrame> MotionMatchingCharacterRuntime::Tick(
    runtime::CharacterState &state, const PoseQuery &query, std::uint64_t tick, double seconds,
    double yaw, const runtime::PhysicsWorld &physics,
    const runtime::CharacterController &controller, bool ground_ready,
    runtime::SimulationVector external_velocity) {
  if (!playback_ || (last_tick_ && tick <= *last_tick_) || !std::isfinite(seconds) || seconds < 0 ||
      seconds > maximum_step_seconds_ || !std::isfinite(yaw) || !Finite(state.position) ||
      !Finite(state.velocity) || !Finite(external_velocity) ||
      (!visible_ && (!ground_ready || seconds != 0)))
    return std::nullopt;
  auto candidate = state;
  if (!ground_ready) {
    MotionMatchingCharacterFrame output{tick, *visible_, {}, {}, true};
    output.animation.clip_displacement = {};
    output.animation.events.clear();
    output.animation.searched = output.animation.switched = false;
    candidate.velocity = {};
    output.movement = controller.Move(candidate, {}, physics, false);
    state = candidate;
    motor_ = {};
    last_tick_ = tick;
    return output;
  }
  auto playback = playback_->Clone();
  auto animation = playback->Update(query, tick, seconds);
  if (!animation)
    return std::nullopt;
  const double cosine = std::cos(yaw), sine = std::sin(yaw);
  const auto delta = animation->clip_displacement;
  runtime::SimulationVector world_delta{cosine * delta.x + sine * delta.z, delta.y,
                                        -sine * delta.x + cosine * delta.z};
  auto motor = motor_;
  runtime::CharacterMoveResult movement;
  if (seconds > 0) {
    const auto result = motor.TickRootMotion(candidate, world_delta, external_velocity, seconds,
                                             physics, controller);
    if (!result)
      return std::nullopt;
    movement = *result;
  } else {
    movement.ground = candidate.ground;
  }
  MotionMatchingCharacterFrame output{tick, std::move(*animation), world_delta, movement, false};
  // Allocate the retained snapshot before publishing playback, actor, motor or accepted tick.
  std::optional<MotionMatchingFrame> visible{output.animation};
  playback_ = std::move(playback);
  visible_ = std::move(visible);
  motor_ = motor;
  state = candidate;
  last_tick_ = tick;
  return output;
}
} // namespace nexora::animation::integration
