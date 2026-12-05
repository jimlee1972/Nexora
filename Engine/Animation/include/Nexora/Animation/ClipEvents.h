#pragma once

#include "Nexora/Animation/Api.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace nexora::animation {
struct ClipEventKey final {
  double seconds{};
  std::uint64_t id{}, payload{};
};
struct ClipEventOccurrence final {
  std::uint64_t id{}, payload{};
  double clip_seconds{}, elapsed_seconds{};
  // Relative to this interval's normalized beginning, not a persistent playback epoch.
  std::uint32_t cycle{};
  friend bool operator==(const ClipEventOccurrence &, const ClipEventOccurrence &) = default;
};

// Owning authored data only. Collect has no cursor, callbacks or gameplay side effects.
class NEXORA_ANIMATION_API ClipEventTrack final {
public:
  static constexpr std::size_t MaximumKeys = 4096;
  static constexpr std::size_t MaximumEvents = 4096;
  static constexpr std::uint32_t MaximumCycles = 1000000;
  // Unique nonzero key IDs, canonical (time,ID) ordering. Invalid builds preserve old data.
  bool Build(double duration, bool looping, std::span<const ClipEventKey> keys);
  // (begin,end], normalized begin, bounded unwrapped end. Refuses overflow without truncation.
  [[nodiscard]] std::optional<std::vector<ClipEventOccurrence>>
  Collect(double begin, double end, std::size_t maximum_events = 256) const;
  [[nodiscard]] double Duration() const noexcept { return duration_; }
  [[nodiscard]] bool Looping() const noexcept { return looping_; }
  [[nodiscard]] std::size_t KeyCount() const noexcept { return keys_.size(); }

private:
  double duration_{};
  bool looping_{};
  std::vector<ClipEventKey> keys_;
};
} // namespace nexora::animation
