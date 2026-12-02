#include "Nexora/Animation/CharacterPoseRuntime.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <utility>

namespace nexora::animation {
namespace {
using Rotation = std::array<double, 4>;
using Channels = std::array<double, 9>;

bool Finite(math::Vector3 v) {
  return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}
bool Valid(const JointPose &p) {
  return Finite(p.translation) && Finite(p.scale) && p.scale.x > 0 && p.scale.y > 0 &&
         p.scale.z > 0 && std::isfinite(p.rotation.x) && std::isfinite(p.rotation.y) &&
         std::isfinite(p.rotation.z) && std::isfinite(p.rotation.w) &&
         std::hypot(std::hypot(double(p.rotation.x), double(p.rotation.y)),
                    std::hypot(double(p.rotation.z), double(p.rotation.w))) > 1e-12;
}
Rotation Normalize(Rotation q) {
  const double norm = std::hypot(std::hypot(q[0], q[1]), std::hypot(q[2], q[3]));
  for (auto &v : q)
    v /= norm;
  for (std::size_t i : {3U, 2U, 1U, 0U}) {
    if (q[i] == 0)
      continue;
    if (q[i] < 0)
      for (auto &v : q)
        v = -v;
    break;
  }
  return q;
}
Rotation RotationOf(const JointPose &p) {
  return Normalize({p.rotation.x, p.rotation.y, p.rotation.z, p.rotation.w});
}
Channels Residual(const JointPose &outgoing, const JointPose &target) {
  const auto a = RotationOf(outgoing), b = RotationOf(target);
  const auto q = Normalize({a[0] * b[3] - a[3] * b[0] - a[1] * b[2] + a[2] * b[1],
                            a[1] * b[3] - a[3] * b[1] - a[2] * b[0] + a[0] * b[2],
                            a[2] * b[3] - a[3] * b[2] - a[0] * b[1] + a[1] * b[0],
                            a[3] * b[3] + a[0] * b[0] + a[1] * b[1] + a[2] * b[2]});
  const double sine = std::hypot(q[0], q[1], q[2]);
  const double angle = 2 * std::atan2(sine, q[3]);
  return {double(outgoing.translation.x) - target.translation.x,
          double(outgoing.translation.y) - target.translation.y,
          double(outgoing.translation.z) - target.translation.z,
          sine == 0 ? 0 : q[0] / sine * angle,
          sine == 0 ? 0 : q[1] / sine * angle,
          sine == 0 ? 0 : q[2] / sine * angle,
          std::log(double(outgoing.scale.x)) - std::log(double(target.scale.x)),
          std::log(double(outgoing.scale.y)) - std::log(double(target.scale.y)),
          std::log(double(outgoing.scale.z)) - std::log(double(target.scale.z))};
}
bool Same(std::span<const JointPose> a, std::span<const JointPose> b) {
  if (a.size() != b.size())
    return false;
  for (std::size_t i = 0; i < a.size(); ++i) {
    const auto &x = a[i];
    const auto &y = b[i];
    if (x.translation.x != y.translation.x || x.translation.y != y.translation.y ||
        x.translation.z != y.translation.z || x.rotation.x != y.rotation.x ||
        x.rotation.y != y.rotation.y || x.rotation.z != y.rotation.z ||
        x.rotation.w != y.rotation.w || x.scale.x != y.scale.x || x.scale.y != y.scale.y ||
        x.scale.z != y.scale.z)
      return false;
  }
  return true;
}
bool Finite(const math::Matrix4 &m) {
  return std::ranges::all_of(m.values, [](float v) { return std::isfinite(v); });
}
std::optional<math::Matrix4> Product(const math::Matrix4 &a, const math::Matrix4 &b) {
  math::Matrix4 result;
  for (std::size_t r = 0; r < 4; ++r)
    for (std::size_t c = 0; c < 4; ++c) {
      double value = 0;
      for (std::size_t k = 0; k < 4; ++k)
        value += double(a(r, k)) * b(k, c);
      if (!std::isfinite(value) || std::abs(value) > std::numeric_limits<float>::max())
        return std::nullopt;
      result(r, c) = static_cast<float>(value);
    }
  return result;
}
} // namespace

bool CharacterPoseRuntime::Bind(std::uint64_t skeleton, std::span<const std::int32_t> parents,
                                std::span<const math::Matrix4> inverse_bind,
                                math::Vector3 root_translation) {
  if (!skeleton || parents.empty() || parents.size() > AnimationPoseStorage::MaximumJoints ||
      inverse_bind.size() != parents.size() || parents[0] != -1 || !Finite(root_translation))
    return false;
  for (std::size_t i = 0; i < parents.size(); ++i) {
    if ((i > 0 && (parents[i] < 0 || std::size_t(parents[i]) >= i)) || !Finite(inverse_bind[i]) ||
        inverse_bind[i](3, 0) != 0 || inverse_bind[i](3, 1) != 0 || inverse_bind[i](3, 2) != 0 ||
        inverse_bind[i](3, 3) != 1)
      return false;
  }
  std::vector<std::int32_t> owned_parents(parents.begin(), parents.end());
  std::vector<math::Matrix4> owned_bind(inverse_bind.begin(), inverse_bind.end());
  skeleton_ = skeleton;
  parents_ = std::move(owned_parents);
  inverse_bind_ = std::move(owned_bind);
  root_translation_ = root_translation;
  ResetHistory();
  return true;
}

std::optional<std::vector<JointPose>>
CharacterPoseRuntime::Prepare(std::span<const JointPose> poses) const {
  if (!skeleton_ || poses.size() != parents_.size() || !std::ranges::all_of(poses, Valid))
    return std::nullopt;
  std::vector<JointPose> result(poses.begin(), poses.end());
  result[0].translation = root_translation_;
  return result;
}

bool CharacterPoseRuntime::BeginTransition(std::uint64_t skeleton,
                                           std::span<const JointPose> target,
                                           std::span<const JointPose> previous_target,
                                           double duration) {
  if (skeleton != skeleton_ || visible_.empty())
    return false;
  auto incoming = Prepare(target);
  auto previous =
      previous_target.empty() ? std::optional<std::vector<JointPose>>{} : Prepare(previous_target);
  if (!incoming || (!previous_target.empty() && !previous))
    return false;
  std::vector<JointInertialVelocity> velocities;
  if (previous && HasVelocityHistory()) {
    velocities.resize(visible_.size());
    for (std::size_t i = 0; i < visible_.size(); ++i) {
      auto current = Residual(visible_[i], (*incoming)[i]);
      const auto old = Residual(previous_visible_[i], (*previous)[i]);
      // Principal rotation vectors jump at pi. Discard this joint's rotational derivative rather
      // than inventing a full-turn velocity; translation/log-scale history remains usable.
      const bool branch_jump = std::hypot(current[3] - old[3], current[4] - old[4],
                                          current[5] - old[5]) > std::numbers::pi;
      std::array<float, 9> velocity{};
      for (std::size_t j = 0; j < current.size(); ++j) {
        const double v =
            branch_jump && j >= 3 && j < 6 ? 0 : (current[j] - old[j]) / history_seconds_;
        if (!std::isfinite(v) || std::abs(v) > std::numeric_limits<float>::max())
          return false;
        velocity[j] = static_cast<float>(v);
      }
      velocities[i] = {{velocity[0], velocity[1], velocity[2]},
                       {velocity[3], velocity[4], velocity[5]},
                       {velocity[6], velocity[7], velocity[8]}};
    }
  }
  auto candidate = blend_;
  if (!candidate.Begin(visible_, *incoming, duration, velocities))
    return false;
  blend_ = std::move(candidate);
  return true;
}

std::optional<CharacterPoseFrame> CharacterPoseRuntime::Update(std::uint64_t skeleton,
                                                               std::span<const JointPose> target,
                                                               double seconds,
                                                               math::Vector3 root_motion) {
  if (skeleton != skeleton_ || !std::isfinite(seconds) || seconds < 0 || !Finite(root_motion) ||
      (seconds == 0 && (root_motion.x != 0 || root_motion.y != 0 || root_motion.z != 0)))
    return std::nullopt;
  auto incoming = Prepare(target);
  if (!incoming)
    return std::nullopt;
  auto blend = blend_;
  auto pose = blend.Update(*incoming, seconds);
  if (!pose)
    return std::nullopt;
  CharacterPoseFrame result;
  result.skeleton = skeleton_;
  result.joints = std::move(*pose);
  result.skinning_matrices.reserve(parents_.size());
  std::vector<math::Matrix4> global;
  global.reserve(parents_.size());
  for (std::size_t i = 0; i < parents_.size(); ++i) {
    const auto &joint = result.joints[i];
    auto matrix = math::Compose({joint.translation, joint.rotation, joint.scale});
    if (!Finite(matrix))
      return std::nullopt;
    if (i > 0) {
      const auto combined = Product(global[std::size_t(parents_[i])], matrix);
      if (!combined)
        return std::nullopt;
      matrix = *combined;
    }
    const auto skin = Product(matrix, inverse_bind_[i]);
    if (!skin)
      return std::nullopt;
    global.push_back(matrix);
    result.skinning_matrices.push_back(skin->values);
  }
  auto previous = previous_visible_;
  double history_seconds = history_seconds_;
  if (seconds > 0 && !visible_.empty()) {
    previous = visible_;
    history_seconds = seconds;
  } else if (seconds == 0 && !Same(visible_, result.joints)) {
    previous.clear();
    history_seconds = 0;
  }
  auto visible = result.joints;
  if (!visible_.empty() && seconds > 0)
    result.root_motion = root_motion;
  blend_ = std::move(blend);
  previous_visible_ = std::move(previous);
  visible_ = std::move(visible);
  history_seconds_ = history_seconds;
  return result;
}

void CharacterPoseRuntime::ResetHistory() noexcept {
  blend_.Reset();
  visible_.clear();
  previous_visible_.clear();
  history_seconds_ = 0;
}
} // namespace nexora::animation
