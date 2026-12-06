#include "Nexora/Animation/RootTranslationTrack.h"
#include "Nexora/Animation/RootRotationTrack.h"
#include "Nexora/Animation/RootRotationWarp.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <utility>

namespace nexora::animation {
std::uint64_t RootTranslationTrack::Fingerprint() const noexcept {
  if (keys_.empty())
    return 0;
  std::uint64_t hash = 14695981039346656037ULL;
  auto integer = [&hash](std::uint64_t value, unsigned bytes) {
    for (unsigned i = 0; i < bytes; ++i) {
      hash ^= (value >> (8 * i)) & 255U;
      hash *= 1099511628211ULL;
    }
  };
  integer(1, 4);
  integer(std::bit_cast<std::uint64_t>(duration_), 8);
  integer(keys_.size(), 4);
  for (const auto &key : keys_) {
    integer(std::bit_cast<std::uint64_t>(key.seconds == 0 ? 0.0 : key.seconds), 8);
    for (float v : {key.translation.x, key.translation.y, key.translation.z})
      integer(std::bit_cast<std::uint32_t>(v == 0 ? 0.F : v), 4);
  }
  return hash;
}
namespace {
bool Finite(math::Vector3 v) {
  return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}
std::array<long double, 3> Channels(math::Vector3 v) { return {v.x, v.y, v.z}; }
} // namespace

bool RootTranslationTrack::Build(double duration, std::span<const RootTranslationKey> keys) {
  if (!std::isfinite(duration) || duration < 1e-6 || duration > 86400 || keys.size() < 2 ||
      keys.size() > MaximumKeys || keys.front().seconds != 0 || keys.back().seconds != duration)
    return false;
  for (std::size_t i = 0; i < keys.size(); ++i) {
    if (!std::isfinite(keys[i].seconds) || !Finite(keys[i].translation) ||
        (i > 0 && keys[i].seconds <= keys[i - 1].seconds))
      return false;
  }
  std::vector<RootTranslationKey> owned(keys.begin(), keys.end());
  keys_ = std::move(owned);
  duration_ = duration;
  return true;
}

bool RootTranslationTrack::BuildFromPoseStorage(double duration,
                                                const AnimationPoseStorage &poses) {
  if (!std::isfinite(duration) || duration < 1e-6 || duration > 86400 || !poses.JointCount() ||
      !poses.FrameCount() || poses.FrameCount() > MaximumKeys)
    return false;
  std::vector<RootTranslationKey> keys;
  keys.reserve(std::max<std::size_t>(2, poses.FrameCount()));
  for (std::uint32_t frame = 0; frame < poses.FrameCount(); ++frame) {
    const auto sampled = poses.Sample(frame);
    if (!sampled || sampled->empty())
      return false;
    const double time = frame == 0 ? 0
                        : frame + 1 == poses.FrameCount()
                            ? duration
                            : duration * (double(frame) / (poses.FrameCount() - 1));
    keys.push_back({time, sampled->front().translation});
  }
  if (keys.size() == 1)
    keys.push_back({duration, keys.front().translation});
  return Build(duration, keys);
}

std::array<long double, 3> RootTranslationTrack::At(long double seconds) const {
  if (seconds <= 0)
    return Channels(keys_.front().translation);
  if (seconds >= duration_)
    return Channels(keys_.back().translation);
  const auto right = std::upper_bound(
      keys_.begin(), keys_.end(), seconds,
      [](long double value, const RootTranslationKey &key) { return value < key.seconds; });
  const auto &left = *(right - 1);
  const auto a = Channels(left.translation), b = Channels(right->translation);
  const long double fraction = (seconds - left.seconds) / (right->seconds - left.seconds);
  std::array<long double, 3> result{};
  for (std::size_t i = 0; i < result.size(); ++i)
    result[i] = a[i] + (b[i] - a[i]) * fraction;
  return result;
}

std::optional<math::Vector3> RootTranslationTrack::Displacement(double begin, double end,
                                                                bool looping) const {
  if (keys_.size() < 2 || !std::isfinite(begin) || !std::isfinite(end) || begin < 0 || end < begin)
    return std::nullopt;
  const long double duration = duration_;
  const long double limit = looping ? duration * MaximumCycles : duration;
  if (static_cast<long double>(end) > limit)
    return std::nullopt;
  const long double first_cycle =
      looping ? std::floor(static_cast<long double>(begin) / duration) : 0;
  const long double last_cycle = looping ? std::floor(static_cast<long double>(end) / duration) : 0;
  const auto first = At(static_cast<long double>(begin) - first_cycle * duration);
  const auto last = At(static_cast<long double>(end) - last_cycle * duration);
  const auto start = Channels(keys_.front().translation),
             finish = Channels(keys_.back().translation);
  std::array<float, 3> result{};
  for (std::size_t i = 0; i < result.size(); ++i) {
    // Subtract the cycle indices first; never construct two large accumulated positions.
    const long double delta =
        (last_cycle - first_cycle) * (finish[i] - start[i]) + last[i] - first[i];
    if (!std::isfinite(delta) || std::abs(delta) > std::numeric_limits<float>::max())
      return std::nullopt;
    result[i] = static_cast<float>(delta);
  }
  return math::Vector3{result[0], result[1], result[2]};
}
} // namespace nexora::animation

namespace nexora::animation {
namespace {
using RootQuaternion = std::array<double, 4>;
RootQuaternion RotationChannels(math::Quaternion q) noexcept { return {q.x, q.y, q.z, q.w}; }
RootQuaternion RotationUnit(RootQuaternion q) noexcept {
  const double norm = std::hypot(std::hypot(q[0], q[1]), std::hypot(q[2], q[3]));
  for (auto &v : q)
    v /= norm;
  return q;
}
math::Quaternion RotationCanonical(RootQuaternion q) noexcept {
  q = RotationUnit(q);
  std::array<float, 4> values{};
  for (unsigned n = 0; n < 4; ++n)
    values[n] = static_cast<float>(q[n]);
  // Choose the hemisphere after float rounding, which can underflow a leading component.
  for (unsigned n : {3U, 2U, 1U, 0U}) {
    if (values[n] == 0)
      continue;
    if (values[n] < 0)
      for (auto &v : values)
        v = -v;
    break;
  }
  for (auto &v : values)
    if (v == 0)
      v = 0;
  return {values[0], values[1], values[2], values[3]};
}
RootQuaternion RotationProduct(RootQuaternion a, RootQuaternion b) noexcept {
  return RotationUnit({a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1],
                       a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
                       a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3],
                       a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]});
}
RootQuaternion RotationInverse(RootQuaternion q) noexcept { return {-q[0], -q[1], -q[2], q[3]}; }
RootQuaternion RotationPower(RootQuaternion q, std::uint32_t cycles) noexcept {
  RootQuaternion result{0, 0, 0, 1};
  while (cycles) {
    if (cycles & 1U)
      result = RotationProduct(result, q);
    cycles >>= 1U;
    if (cycles)
      q = RotationProduct(q, q);
  }
  return result;
}
} // namespace
RootRotationTrack::RootRotationTrack(RootRotationTrack &&other) noexcept
    : duration_(std::exchange(other.duration_, 0)), keys_(std::move(other.keys_)) {
  other.keys_.clear();
}
RootRotationTrack &RootRotationTrack::operator=(RootRotationTrack &&other) noexcept {
  if (this != &other) {
    keys_ = std::move(other.keys_);
    duration_ = std::exchange(other.duration_, 0);
    other.keys_.clear();
  }
  return *this;
}
RootRotationTrack &RootRotationTrack::operator=(const RootRotationTrack &other) {
  if (this != &other) {
    RootRotationTrack owned(other);
    *this = std::move(owned);
  }
  return *this;
}
bool RootRotationTrack::Build(double duration, std::span<const RootRotationKey> keys) {
  if (!std::isfinite(duration) || duration < 1e-6 || duration > 86400 || keys.size() < 2 ||
      keys.size() > MaximumKeys || keys.front().seconds != 0 || keys.back().seconds != duration)
    return false;
  for (std::size_t n = 0; n < keys.size(); ++n) {
    const auto &key = keys[n];
    const auto q = RotationChannels(key.rotation);
    if (!std::isfinite(key.seconds) || (n && key.seconds <= keys[n - 1].seconds) ||
        !std::all_of(q.begin(), q.end(), [](double v) { return std::isfinite(v); }) ||
        std::hypot(std::hypot(q[0], q[1]), std::hypot(q[2], q[3])) <= 1e-12)
      return false;
  }
  std::vector<RootRotationKey> owned(keys.begin(), keys.end());
  for (auto &key : owned) {
    key.seconds = key.seconds == 0 ? 0 : key.seconds;
    key.rotation = RotationCanonical(RotationChannels(key.rotation));
  }
  keys_ = std::move(owned);
  duration_ = duration;
  return true;
}
bool RootRotationTrack::BuildFromPoseStorage(double duration, const AnimationPoseStorage &poses) {
  if (!std::isfinite(duration) || duration < 1e-6 || duration > 86400 || !poses.JointCount() ||
      !poses.FrameCount() || poses.FrameCount() > MaximumKeys)
    return false;
  std::vector<RootRotationKey> keys;
  keys.reserve(std::max<std::size_t>(2, poses.FrameCount()));
  for (std::uint32_t frame = 0; frame < poses.FrameCount(); ++frame) {
    const auto sample = poses.Sample(frame);
    if (!sample || sample->empty())
      return false;
    const double time = frame == 0 ? 0
                        : frame + 1 == poses.FrameCount()
                            ? duration
                            : duration * (double(frame) / (poses.FrameCount() - 1));
    keys.push_back({time, sample->front().rotation});
  }
  if (keys.size() == 1)
    keys.push_back({duration, keys.front().rotation});
  return Build(duration, keys);
}
std::array<double, 4> RootRotationTrack::At(long double seconds) const noexcept {
  if (seconds <= 0)
    return RotationUnit(RotationChannels(keys_.front().rotation));
  if (seconds >= duration_)
    return RotationUnit(RotationChannels(keys_.back().rotation));
  const auto right =
      std::upper_bound(keys_.begin(), keys_.end(), seconds,
                       [](long double t, const RootRotationKey &k) { return t < k.seconds; });
  const auto &left = *(right - 1);
  auto a = RotationUnit(RotationChannels(left.rotation));
  auto b = RotationUnit(RotationChannels(right->rotation));
  double dot = 0;
  for (unsigned n = 0; n < 4; ++n)
    dot += a[n] * b[n];
  if (dot < 0) {
    for (auto &v : b)
      v = -v;
    dot = -dot;
  }
  dot = std::clamp(dot, 0.0, 1.0);
  const double t = static_cast<double>((seconds - left.seconds) / (right->seconds - left.seconds));
  double x = 1 - t, y = t;
  if (dot < 1 - 1e-12) {
    const double angle = std::acos(dot), sine = std::sin(angle);
    x = std::sin((1 - t) * angle) / sine;
    y = std::sin(t * angle) / sine;
  }
  RootQuaternion result{};
  for (unsigned n = 0; n < 4; ++n)
    result[n] = a[n] * x + b[n] * y;
  return RotationUnit(result);
}
std::optional<math::Quaternion> RootRotationTrack::Delta(double begin, double end,
                                                         bool looping) const noexcept {
  if (keys_.size() < 2 || !duration_ || !std::isfinite(begin) || !std::isfinite(end) || begin < 0 ||
      end < begin ||
      static_cast<long double>(end) >
          static_cast<long double>(duration_) * (looping ? MaximumCycles : 1))
    return std::nullopt;
  if (begin == end)
    return math::Quaternion{};
  const long double duration = duration_;
  const auto first_cycle = looping ? std::floor(static_cast<long double>(begin) / duration) : 0;
  const auto last_cycle = looping ? std::floor(static_cast<long double>(end) / duration) : 0;
  const auto initial = RotationInverse(At(0));
  const auto first =
      RotationProduct(initial, At(static_cast<long double>(begin) - first_cycle * duration));
  const auto last =
      RotationProduct(initial, At(static_cast<long double>(end) - last_cycle * duration));
  const auto cycle = RotationProduct(initial, At(duration));
  const auto loops = RotationPower(cycle, static_cast<std::uint32_t>(last_cycle - first_cycle));
  return RotationCanonical(RotationProduct(RotationProduct(RotationInverse(first), loops), last));
}
std::uint64_t RootRotationTrack::Fingerprint() const noexcept {
  if (keys_.empty())
    return 0;
  std::uint64_t hash = 14695981039346656037ULL;
  auto integer = [&](std::uint64_t value, unsigned bytes) {
    for (unsigned n = 0; n < bytes; ++n) {
      hash ^= (value >> (8 * n)) & 255U;
      hash *= 1099511628211ULL;
    }
  };
  integer(1, 4);
  integer(std::bit_cast<std::uint64_t>(duration_), 8);
  integer(keys_.size(), 4);
  for (const auto &key : keys_) {
    integer(std::bit_cast<std::uint64_t>(key.seconds), 8);
    for (float v : {key.rotation.x, key.rotation.y, key.rotation.z, key.rotation.w})
      integer(std::bit_cast<std::uint32_t>(v), 4);
  }
  return hash;
}
namespace {
std::optional<RootQuaternion> WarpOrientation(math::Quaternion value) noexcept {
  const auto q = RotationChannels(value);
  if (!std::all_of(q.begin(), q.end(), [](double v) { return std::isfinite(v); }) ||
      std::hypot(std::hypot(q[0], q[1]), std::hypot(q[2], q[3])) <= 1e-12)
    return std::nullopt;
  return RotationUnit(q);
}
struct WarpRotationCorrection final {
  std::array<double, 3> axis;
  double angle;
};
using RotationVector = std::array<double, 3>;
RotationVector RotationCross(RotationVector a, RotationVector b) noexcept {
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
RotationVector RotationHermiteLog(RotationVector axis, double angle, RotationVector tangent,
                                  double u) noexcept {
  const double weight = u * u * (3 - 2 * u), velocity = u * (1 - u) * (1 - u);
  RotationVector value{};
  for (unsigned n = 0; n < 3; ++n)
    value[n] = axis[n] * angle * weight + tangent[n] * velocity;
  return value;
}
RotationVector RotationHermiteDerivative(RotationVector axis, double angle, RotationVector tangent,
                                         double u) noexcept {
  RotationVector value{};
  for (unsigned n = 0; n < 3; ++n)
    value[n] = axis[n] * angle * (6 * u * (1 - u)) + tangent[n] * ((1 - u) * (1 - 3 * u));
  return value;
}
RotationVector RotationRightJacobian(RotationVector log, RotationVector derivative) noexcept {
  const double theta = std::hypot(std::hypot(log[0], log[1]), log[2]), square = theta * theta;
  // J_r(log) maps log derivatives to correction BODY angular velocity. Omitting it would
  // incorrectly preserve a coordinate derivative when consecutive target axes do not commute.
  const double a =
      theta < 1e-4 ? .5 - square / 24 + square * square / 720 : (1 - std::cos(theta)) / square;
  const double b = theta < 1e-4 ? 1. / 6 - square / 120 + square * square / 5040
                                : (theta - std::sin(theta)) / (square * theta);
  const auto first = RotationCross(log, derivative), second = RotationCross(log, first);
  RotationVector result{};
  for (unsigned n = 0; n < 3; ++n)
    result[n] = derivative[n] - a * first[n] + b * second[n];
  return result;
}
std::optional<WarpRotationCorrection> RotationCorrection(const RootRotationTrack &source,
                                                         double begin, double end, bool looping,
                                                         math::Quaternion world_start,
                                                         math::Quaternion world_target) noexcept {
  const auto start = WarpOrientation(world_start), target = WarpOrientation(world_target);
  const auto a = source.Delta(0, begin, looping), b = source.Delta(0, end, looping);
  if (!start || !target || !a || !b)
    return std::nullopt;
  // W(t)=world_start*inverse(A(begin))*P(t), P(t)=correction(t)*A(t).
  // A left correction is essential: after the window it cancels from local interval deltas.
  auto correction = RotationProduct(
      RotationProduct(RotationProduct(RotationUnit(RotationChannels(*a)), RotationInverse(*start)),
                      *target),
      RotationInverse(RotationUnit(RotationChannels(*b))));
  for (unsigned n : {3U, 2U, 1U, 0U}) {
    if (correction[n] == 0)
      continue;
    if (correction[n] < 0)
      for (auto &v : correction)
        v = -v;
    break;
  }
  const double sine = std::hypot(std::hypot(correction[0], correction[1]), correction[2]);
  const double angle = 2 * std::atan2(sine, correction[3]);
  std::array<double, 3> axis{1, 0, 0};
  if (sine > 0)
    for (unsigned n = 0; n < 3; ++n)
      axis[n] = correction[n] / sine;
  return WarpRotationCorrection{axis, angle};
}
} // namespace
bool RootRotationWarp::Bind(const RootRotationTrack &source, double begin, double end, bool looping,
                            math::Quaternion world_start, math::Quaternion world_target) {
  if (!std::isfinite(begin) || !std::isfinite(end) || begin < 0 || end <= begin)
    return false;
  const auto correction =
      RotationCorrection(source, begin, end, looping, world_start, world_target);
  if (!correction)
    return false;
  auto owned = source; // Last fallible operation; scalar/move publication below cannot throw.
  track_ = std::move(owned);
  axis_ = correction->axis;
  angle_ = correction->angle;
  begin_ = begin;
  end_ = end;
  looping_ = looping;
  minimum_time_ = 0;
  tangent_ = {};
  return true;
}
bool RootRotationWarp::Retarget(double seconds, math::Quaternion world_start,
                                math::Quaternion world_target) noexcept {
  if (!track_.Duration() || !std::isfinite(seconds) || seconds < begin_ ||
      seconds < minimum_time_ || seconds >= end_)
    return false;
  const auto correction =
      RotationCorrection(track_, seconds, end_, looping_, world_start, world_target);
  if (!correction)
    return false;
  // Source remains owned in place. All validation/math precedes no-throw scalar publication.
  axis_ = correction->axis;
  angle_ = correction->angle;
  begin_ = seconds;
  minimum_time_ = seconds;
  tangent_ = {};
  return true;
}
bool RootRotationWarp::RetargetContinuous(double seconds, math::Quaternion world_start,
                                          math::Quaternion world_target) noexcept {
  if (!track_.Duration() || !std::isfinite(seconds) || seconds < begin_ ||
      seconds < minimum_time_ || seconds >= end_)
    return false;
  const auto correction =
      RotationCorrection(track_, seconds, end_, looping_, world_start, world_target);
  if (!correction)
    return false;
  const double duration = end_ - begin_, u = (seconds - begin_) / duration;
  const auto log = RotationHermiteLog(axis_, angle_, tangent_, u);
  const auto derivative = RotationHermiteDerivative(axis_, angle_, tangent_, u);
  auto tangent = RotationRightJacobian(log, derivative);
  // Form the duration ratio first: avoid manufacturing an overflowing velocity for a tiny
  // remaining window. Source/world anchors cancel, leaving the old correction body velocity.
  const double ratio = (end_ - seconds) / duration;
  for (auto &v : tangent) {
    v *= ratio;
    if (!std::isfinite(v))
      return false;
  }
  axis_ = correction->axis;
  angle_ = correction->angle;
  tangent_ = tangent;
  begin_ = seconds;
  minimum_time_ = seconds;
  return true;
}
std::optional<std::array<double, 4>> RootRotationWarp::Path(double seconds) const noexcept {
  const auto authored = track_.Delta(0, seconds, looping_);
  if (!authored)
    return std::nullopt;
  if (std::any_of(tangent_.begin(), tangent_.end(), [](double v) { return v != 0; })) {
    const double u = seconds >= end_     ? 1
                     : seconds <= begin_ ? 0
                                         : (seconds - begin_) / (end_ - begin_);
    const auto log = RotationHermiteLog(axis_, angle_, tangent_, u);
    const double theta = std::hypot(std::hypot(log[0], log[1]), log[2]), square = theta * theta;
    const double scale =
        theta < 1e-6 ? .5 - square / 48 + square * square / 3840 : std::sin(theta / 2) / theta;
    return RotationProduct({log[0] * scale, log[1] * scale, log[2] * scale, std::cos(theta / 2)},
                           RotationUnit(RotationChannels(*authored)));
  }
  double weight = 0;
  if (seconds >= end_)
    weight = 1;
  else if (seconds > begin_) {
    const double u = (seconds - begin_) / (end_ - begin_);
    weight = u * u * (3 - 2 * u);
  }
  const double half = angle_ * weight / 2, sine = std::sin(half);
  return RotationProduct({axis_[0] * sine, axis_[1] * sine, axis_[2] * sine, std::cos(half)},
                         RotationUnit(RotationChannels(*authored)));
}
std::optional<math::Quaternion> RootRotationWarp::Delta(double begin, double end) const noexcept {
  if (!track_.Duration() || !std::isfinite(begin) || !std::isfinite(end) || begin < minimum_time_ ||
      begin < 0 || end < begin ||
      static_cast<long double>(end) > static_cast<long double>(track_.Duration()) *
                                          (looping_ ? RootRotationTrack::MaximumCycles : 1))
    return std::nullopt;
  if (begin == end)
    return math::Quaternion{};
  if (end <= begin_ || begin >= end_)
    return track_.Delta(begin, end, looping_);
  const auto a = Path(begin), b = Path(end);
  if (!a || !b)
    return std::nullopt;
  return RotationCanonical(RotationProduct(RotationInverse(*a), *b));
}
} // namespace nexora::animation
