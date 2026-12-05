#pragma once
#include "Nexora/NetworkIntegration/ReplicatedWorld.h"
namespace nexora::network::integration {
struct ReplicatedPose final {
  ReplicatedEntityBinding binding;
  runtime::Transform transform;
  friend bool operator==(const ReplicatedPose &, const ReplicatedPose &) = default;
};
struct ReplicatedInterpolationOptions final {
  std::size_t maximum_frames{4};
};
enum class ReplicatedInterpolationError : std::uint8_t {
  None,
  NoPublishedFrame,
  NoFrames,
  EpochMismatch,
  StaleFrame,
  InvalidTimestamp,
  SourceNotCaptured,
  InvalidSource
};
struct ReplicatedInterpolationState final {
  std::uint64_t epoch{}, last_frame{}, oldest_timestamp{}, newest_timestamp{};
  std::size_t frames{}, maximum_frames{};
  friend bool operator==(const ReplicatedInterpolationState &,
                         const ReplicatedInterpolationState &) = default;
};
struct ReplicatedPoseSample final {
  ReplicatedInterpolationError error{ReplicatedInterpolationError::None};
  std::uint64_t epoch{}, frame{}, requested_timestamp{}, left_timestamp{}, right_timestamp{};
  bool clamped{};
  std::size_t snapped_entities{};
  std::vector<ReplicatedPose> entities;
};
// Borrows one nonmovable source owner, which outlives this buffer. Serialize every call/destruction
// with source mutation. Only owning pose/local-lifetime values are retained, not World storage.
// Options require2..32 frames; invalid options throw invalid_argument. No
// clock/worker/callback/I/O.
class NEXORA_NETWORK_INTEGRATION_API ReplicatedTransformInterpolation final {
public:
  explicit ReplicatedTransformInterpolation(const ReplicatedTransformWorld &,
                                            ReplicatedInterpolationOptions = {});
  ~ReplicatedTransformInterpolation();
  ReplicatedTransformInterpolation(const ReplicatedTransformInterpolation &) = delete;
  ReplicatedTransformInterpolation &operator=(const ReplicatedTransformInterpolation &) = delete;
  // Explicit host timestamp in one agreed unit/namespace (0 allowed first). Requires a new accepted
  // source frame and strictly newer timestamp. Stage allocations before nonthrowing ring eviction.
  ReplicatedInterpolationError Capture(std::uint64_t timestamp);
  // Latest captured membership/local lifetime only. Changed source must be captured first.
  // Clamp outside history, never extrapolate. Position/scale lerp, shortest-arc quaternion SLERP;
  // missing/replaced/re-entered lifetime or opposite bracket scale signs snap latest pose.
  // Owning output; no authoritative World writes or history changes, including on exceptions.
  [[nodiscard]] ReplicatedPoseSample Sample(std::uint64_t timestamp) const;
  // Host resets the source first; then this buffer to the same strictly newer epoch.
  bool ResetEpoch(std::uint64_t) noexcept;
  [[nodiscard]] ReplicatedInterpolationState State() const noexcept;

private:
  struct Implementation;
  std::unique_ptr<Implementation> implementation_;
};
} // namespace nexora::network::integration
