#include "Nexora/Animation/RootTranslationTrack.h"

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
