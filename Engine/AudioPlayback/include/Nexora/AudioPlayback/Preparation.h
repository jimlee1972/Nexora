#pragma once
#include "Nexora/AudioPlayback/AudioPlayback.h"
#include "Nexora/AudioPlayback/Impulse.h"
#include "Nexora/Core/JobSystem.h"
namespace nexora::runtime::audio {
enum class DspPreparationStatus : std::uint8_t {
  Submitted,
  Pending,
  Ready,
  Applied,
  Cancelled,
  Stale,
  Invalid,
  Capacity,
  Unavailable,
  Failed,
  Unknown,
  Incompatible
};
struct DspPreparationResult final {
  DspPreparationStatus status{DspPreparationStatus::Unknown};
  std::uint64_t request{};
  bool prepared_on_worker{};
  ImpulseReadError impulse_error{ImpulseReadError::None};
};
struct DspPreparationConfig final {
  std::size_t maximum_pending{8}, maximum_copied_bytes{16U * 1024U * 1024U},
      maximum_prepared_bytes{64U * 1024U * 1024U};
};
struct DspPreparationStats final {
  std::size_t outstanding{}, copied_bytes{}, prepared_bytes{};
  std::uint64_t submitted{}, applied{}, superseded{}, cancelled{}, failed{}, unavailable{},
      capacity_refusals{};
};
// Borrowed Core pool and VFS must outlive all submitted jobs. No private threads.
// All calls/destruction serialized on construction thread, outside realtime callbacks.
class NEXORA_AUDIO_PLAYBACK_API DspPreparationQueue final {
public:
  static constexpr std::size_t MaximumPending = 8, History = 64,
                               MaximumCopiedBytes = 64U * 1024U * 1024U,
                               MaximumPreparedBytes = 256U * 1024U * 1024U;
  explicit DspPreparationQueue(core::JobSystem &jobs, DspPreparationConfig config = {});
  ~DspPreparationQueue();
  DspPreparationQueue(const DspPreparationQueue &) = delete;
  DspPreparationQueue &operator=(const DspPreparationQueue &) = delete;
  [[nodiscard]] DspPreparationResult Submit(std::uint32_t rate, std::span<const DspGraphNode> nodes,
                                            std::span<const DspGraphEdge> edges,
                                            DspGraphLimits limits = {});
  [[nodiscard]] DspPreparationResult SubmitImpulse(const core::VirtualFileSystem &files,
                                                   const DspImpulseRequest &request);
  [[nodiscard]] DspPreparationResult Poll(std::uint64_t request);
  [[nodiscard]] DspPreparationResult Wait(std::uint64_t request); // Explicit blocking owner call.
  [[nodiscard]] DspPreparationResult ApplyLatest(AudioPlayback &audio);
  [[nodiscard]] DspPreparationResult ApplyLatest(AudioPlayback &audio, std::uint32_t fade_frames);
  [[nodiscard]] DspPreparationResult ApplyLatestAuxiliary(AudioPlayback &audio, std::size_t slot);
  [[nodiscard]] DspPreparationResult ApplyLatestAuxiliary(AudioPlayback &audio, std::size_t slot,
                                                          std::uint32_t fade_frames);
  bool Cancel(std::uint64_t request);
  void Collect(); // Releases terminal discarded jobs; unapplied Ready remains charged.
  [[nodiscard]] std::uint64_t LatestRequest() const noexcept;
  [[nodiscard]] DspPreparationStats Stats() const noexcept;

private:
  struct Implementation;
  std::unique_ptr<Implementation> implementation_;
};
} // namespace nexora::runtime::audio
