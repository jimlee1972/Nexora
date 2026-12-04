#include "Nexora/Animation/ClipEvents.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace nexora::animation {
bool ClipEventTrack::Build(double duration, bool looping, std::span<const ClipEventKey> keys) {
  if (!std::isfinite(duration) || duration < 1e-6 || duration > 86400 || keys.size() > MaximumKeys)
    return false;
  std::vector<ClipEventKey> owned(keys.begin(), keys.end());
  std::vector<std::uint64_t> ids;
  ids.reserve(owned.size());
  for (auto &key : owned) {
    if (!key.id || !std::isfinite(key.seconds) || key.seconds < 0 || key.seconds > duration ||
        (looping && key.seconds == duration))
      return false;
    if (key.seconds == 0)
      key.seconds = 0; // Canonicalize signed zero.
    ids.push_back(key.id);
  }
  std::ranges::sort(ids);
  if (std::ranges::adjacent_find(ids) != ids.end())
    return false;
  std::ranges::sort(owned, [](const auto &a, const auto &b) {
    return a.seconds < b.seconds || (a.seconds == b.seconds && a.id < b.id);
  });
  keys_ = std::move(owned);
  duration_ = duration;
  looping_ = looping;
  return true;
}
std::optional<std::vector<ClipEventOccurrence>>
ClipEventTrack::Collect(double begin, double end, std::size_t maximum_events) const {
  if (!duration_ || !std::isfinite(begin) || !std::isfinite(end) || begin < 0 || end < begin ||
      begin > duration_ || (looping_ && begin == duration_) || !maximum_events ||
      maximum_events > MaximumEvents || (!looping_ && end > duration_) ||
      (looping_ && end > duration_ * MaximumCycles))
    return std::nullopt;
  auto last = looping_ ? static_cast<std::uint32_t>(std::floor(end / duration_)) : 0;
  // Correct the division's boundary rounding against the actual double occurrence timestamps.
  if (last && double(last) * duration_ > end)
    --last;
  if (looping_ && last < MaximumCycles && double(last + 1) * duration_ <= end)
    ++last;
  const auto middle = last > 0 ? last - 1 : 0;
  if (!keys_.empty() && middle > maximum_events / keys_.size())
    return std::nullopt;
  std::size_t count = middle * keys_.size();
  for (const auto &key : keys_) {
    if (key.seconds > begin && key.seconds <= end)
      ++count;
    if (last && std::fma(double(last), duration_, key.seconds) <= end)
      ++count;
  }
  if (count > maximum_events)
    return std::nullopt;
  std::vector<ClipEventOccurrence> result;
  result.reserve(count);
  if (!count)
    return result;
  // Nonempty output limits bound all visited full cycles before this loop starts.
  for (std::uint32_t cycle = 0; cycle <= last; ++cycle)
    for (const auto &key : keys_) {
      const double at = std::fma(double(cycle), duration_, key.seconds);
      if (at > begin && at <= end)
        result.push_back({key.id, key.payload, key.seconds, at - begin, cycle});
    }
  return result;
}
} // namespace nexora::animation
