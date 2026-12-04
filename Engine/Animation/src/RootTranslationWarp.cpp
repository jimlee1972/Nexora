#include "Nexora/Animation/RootTranslationWarp.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace nexora::animation {
namespace {
bool Finite(math::Vector3 v) {
  return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}
} // namespace

std::array<double, 3> RootTranslationWarp::Rotate(math::Vector3 value) const noexcept {
  return {cosine_ * value.x + sine_ * value.z, value.y, -sine_ * value.x + cosine_ * value.z};
}

bool RootTranslationWarp::Bind(const RootTranslationTrack &track, double window_begin,
                               double window_end, bool looping, math::Vector3 world_start,
                               math::Vector3 world_target, double yaw) {
  if (!std::isfinite(window_begin) || !std::isfinite(window_end) || window_end <= window_begin ||
      !Finite(world_start) || !Finite(world_target) || !std::isfinite(yaw))
    return false;
  const auto authored = track.Displacement(window_begin, window_end, looping);
  if (!authored)
    return false;
  RootTranslationWarp candidate;
  candidate.cosine_ = std::cos(yaw);
  candidate.sine_ = std::sin(yaw);
  const auto rotated = candidate.Rotate(*authored);
  const std::array<double, 3> desired{double(world_target.x) - world_start.x,
                                      double(world_target.y) - world_start.y,
                                      double(world_target.z) - world_start.z};
  for (std::size_t i = 0; i < desired.size(); ++i) {
    candidate.correction_[i] = desired[i] - rotated[i];
    if (!std::isfinite(candidate.correction_[i]))
      return false;
  }
  candidate.track_ = track;
  candidate.begin_ = window_begin;
  candidate.end_ = window_end;
  candidate.looping_ = looping;
  candidate.bound_ = true;
  *this = std::move(candidate);
  return true;
}

std::array<double, 2> RootTranslationWarp::Weights(double seconds) const noexcept {
  const double u = std::clamp((seconds - begin_) / (end_ - begin_), 0.0, 1.0);
  return {u * u * (3 - 2 * u), u * (1 - u) * (1 - u)};
}

bool RootTranslationWarp::Retarget(double seconds, std::array<double, 3> world_start,
                                   std::array<double, 3> world_target) {
  if (!bound_ || !std::isfinite(seconds) || seconds < begin_ || seconds >= end_)
    return false;
  const auto authored = track_.Displacement(seconds, end_, looping_);
  if (!authored)
    return false;
  const auto rotated = Rotate(*authored);
  const double duration = end_ - begin_, remaining = end_ - seconds;
  const double u = (seconds - begin_) / duration;
  std::array<double, 3> correction{}, tangent{};
  for (std::size_t i = 0; i < correction.size(); ++i) {
    if (!std::isfinite(world_start[i]) || !std::isfinite(world_target[i]))
      return false;
    correction[i] = (world_target[i] - world_start[i]) - rotated[i];
    // The old polynomial's derivative, scaled by the new duration. Computing the ratio
    // first avoids overflowing a velocity solely because the remaining window is tiny.
    tangent[i] = (remaining / duration) *
                 (correction_[i] * (6 * u * (1 - u)) + tangent_[i] * ((1 - u) * (1 - 3 * u)));
    if (!std::isfinite(correction[i]) || !std::isfinite(tangent[i]))
      return false;
  }
  auto candidate = *this;
  candidate.begin_ = seconds;
  candidate.minimum_time_ = seconds;
  candidate.correction_ = correction;
  candidate.tangent_ = tangent;
  // A newly requested endpoint must fit the same finite-float displacement channel as Tick.
  // Interior samples still retain the ordinary overflow refusal contract.
  if (!candidate.Displacement(seconds, end_))
    return false;
  *this = std::move(candidate);
  return true;
}

std::optional<math::Vector3> RootTranslationWarp::Displacement(double begin, double end) const {
  if (!bound_ || begin < minimum_time_)
    return std::nullopt;
  const auto authored = track_.Displacement(begin, end, looping_);
  if (!authored)
    return std::nullopt;
  const auto base = Rotate(*authored);
  const auto first = Weights(begin), last = Weights(end);
  std::array<float, 3> result{};
  for (std::size_t i = 0; i < result.size(); ++i) {
    const double value =
        base[i] + correction_[i] * (last[0] - first[0]) + tangent_[i] * (last[1] - first[1]);
    if (!std::isfinite(value) || std::abs(value) > std::numeric_limits<float>::max())
      return std::nullopt;
    result[i] = static_cast<float>(value);
  }
  return math::Vector3{result[0], result[1], result[2]};
}
} // namespace nexora::animation
