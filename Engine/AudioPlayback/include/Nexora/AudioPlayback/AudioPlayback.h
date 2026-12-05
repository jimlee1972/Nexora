#pragma once
#include "Nexora/Runtime/GameplayAudio.h"
#include "Nexora/Runtime/PresentationV2.h"

#include "Nexora/AudioPlayback/Dsp.h"
#include "Nexora/AudioPlayback/Spatial.h"
namespace nexora::runtime::audio {
inline constexpr std::uint32_t MaximumDspFadeFrames = 1048576;
enum class DspFadeSource : std::uint8_t { None, Bypass, Chain, Graph, Silence };
inline constexpr std::size_t MaximumAuxiliaryNodes =
    GameplayAudio::MaximumAuxiliaryBuses * DspChain::MaximumNodes;
inline constexpr std::size_t MaximumAuxiliaryDelayBytes = 16U * 1024U * 1024U,
                             MaximumAuxiliaryConvolutionBytes = 64U * 1024U * 1024U,
                             MaximumAuxiliaryScratchBytes =
                                 GameplayAudio::MaximumAuxiliaryBuses * MaximumDspGraphScratchBytes;
struct AuxiliaryStats final {
  std::size_t graphs{}, nodes{}, delay_bytes{}, convolution_bytes{}, scratch_bytes{},
      send_scratch_bytes{GameplayAudio::AuxiliaryScratchBytes};
  std::size_t retiring_graphs{};
  std::size_t fade_scratch_bytes{GameplayAudio::MaximumAuxiliaryBuses * DspChain::MaximumFrames *
                                 2 * sizeof(float)};
};
struct DspFadeInfo final {
  std::uint32_t frames{}, elapsed{};
  DspFadeSource source{DspFadeSource::None};
  std::size_t retiring_nodes{}, retiring_delay_bytes{}, retiring_convolution_bytes{},
      retiring_scratch_bytes{}, scratch_bytes{};
};
// Owns both event residency and PCM voices. All calls/destruction are serialized on the
// construction thread; sinks borrow samples synchronously and must never reenter this owner.
class NEXORA_AUDIO_PLAYBACK_API AudioPlayback final {
public:
  explicit AudioPlayback(std::uint32_t sample_rate = 48000, std::uint32_t maximum_voices = 64,
                         GameplayAudio::Limits limits = {});
  ~AudioPlayback();
  AudioPlayback(const AudioPlayback &) = delete;
  AudioPlayback &operator=(const AudioPlayback &) = delete;
  bool RegisterPcm(presentation::ResourceId resource, std::uint32_t sample_rate,
                   std::uint32_t channels, std::span<const float> samples);
  bool RegisterWave(presentation::ResourceId resource, std::span<const std::byte> bytes);
  bool RemoveAsset(presentation::ResourceId resource);
  // Up to 64 named buses, including Master. Names are bounded opaque keys, not paths.
  bool SetBusGain(std::string bus, float gain);
  // Resident PCM/WAV only: streaming events reject before any voice is published.
  [[nodiscard]] std::optional<std::uint64_t> Play(const presentation::AudioEvent &event,
                                                  bool loop = false);
  bool Stop(std::uint64_t voice);
  void StopAll();
  bool SetPaused(std::uint64_t voice, bool paused);
  bool SetGain(std::uint64_t voice, float gain);
  bool SetAttenuation(std::uint64_t voice, float attenuation);
  // Copied host snapshots. Listener changes stage every active emitter before publication.
  bool SetListener(const SpatialListener &listener);
  [[nodiscard]] SpatialListener Listener() const noexcept;
  bool SetSpatial(std::uint64_t voice, const SpatialEmitter &emitter);
  bool ClearSpatial(std::uint64_t voice);
  [[nodiscard]] std::optional<SpatialMix> Spatial(std::uint64_t voice) const noexcept;
  // Samples transmission now; does not retain the graph or automatically track its changes.
  bool SetRoomRoute(std::uint64_t voice, const presentation_v2::RoomAudioGraph &graph,
                    std::uint64_t source_room, std::uint64_t listener_room);
  bool SetVoiceSend(std::uint64_t voice, GameplayAudio::VoiceSend send) noexcept;
  [[nodiscard]] std::optional<GameplayAudio::VoiceSend>
  VoiceSends(std::uint64_t voice) const noexcept;
  // Four independent post-gain send returns, before master DSP; explicit owner handoff.
  bool SetPreparedAuxiliaryGraph(std::size_t slot, std::unique_ptr<DspGraph> &graph) noexcept;
  // Independent per-slot fade; empty returns begin from silence. Peak retiring/current payload
  // counts against the same rack quotas until owner cleanup after the mixer/sink returns.
  bool SetPreparedAuxiliaryGraph(std::size_t slot, std::unique_ptr<DspGraph> &graph,
                                 std::uint32_t fade_frames) noexcept;
  [[nodiscard]] DspFadeInfo AuxiliaryFadeInfo(std::size_t slot) const noexcept;
  bool SetAuxiliaryReturnGain(std::size_t slot, float gain) noexcept;
  bool ClearAuxiliaryGraph(std::size_t slot) noexcept;
  bool ResetAuxiliaryGraph(std::size_t slot) noexcept;
  [[nodiscard]] AuxiliaryStats AuxiliaryUsage() const noexcept;
  // Prepare/install resets DSP history only; invalid graphs preserve the old chain and all voices.
  bool SetDsp(std::span<const DspNode> nodes, DspLimits limits = {});
  bool SetDspGraph(std::span<const DspGraphNode> nodes, std::span<const DspGraphEdge> edges,
                   DspGraphLimits limits = {});
  // Transfer a completely prepared graph on this audio owner's construction thread. False
  // preserves both owners (empty/mismatched rate/thread); success takes the exact state.
  bool SetPreparedDspGraph(std::unique_ptr<DspGraph> &graph) noexcept;
  // Zero replaces immediately;1..MaximumDspFadeFrames blends normalized outputs linearly.
  // A nonzero request during another fade refuses without taking the prepared pointer.
  bool SetPreparedDspGraph(std::unique_ptr<DspGraph> &graph, std::uint32_t fade_frames) noexcept;
  [[nodiscard]] DspFadeInfo FadeInfo() const noexcept;
  void ClearDsp() noexcept;
  void ResetDsp() noexcept;
  [[nodiscard]] std::size_t DspNodes() const noexcept;
  [[nodiscard]] std::size_t DspDelayBytes() const noexcept;
  [[nodiscard]] std::size_t DspConvolutionBytes() const noexcept;
  [[nodiscard]] std::size_t DspEdges() const noexcept; // Zero for a serial chain or no processor.
  [[nodiscard]] std::size_t DspScratchBytes() const noexcept;
  void SetOutput(GameplayAudio::Sink sink, void *context);
  bool OpenDefaultOutput(std::string &error);
  // Drops pending device copies; preserves voice positions and resource references.
  void CloseOutput();
  // Reaps completed voices even after a failed write consumed a block. No replay on reopen.
  bool Pump(std::uint32_t frames);
  bool Pump(std::uint32_t frames, std::span<const DspAutomationEvent> events);
  [[nodiscard]] bool
  ValidateDspAutomation(std::uint32_t frames,
                        std::span<const DspAutomationEvent> events) const noexcept;
  [[nodiscard]] std::uint32_t SampleRate() const noexcept;
  [[nodiscard]] std::uint64_t MixedFrames() const noexcept;
  void CancelDspAutomation() noexcept;
  [[nodiscard]] std::size_t DspActiveRamps() const noexcept;
  [[nodiscard]] std::optional<double> DspParameterValue(DspAutomationTarget target) const noexcept;
  [[nodiscard]] bool OutputAvailable() const;
  [[nodiscard]] bool Playing(std::uint64_t voice) const;
  [[nodiscard]] std::size_t ActiveVoices() const noexcept;
  [[nodiscard]] std::size_t ResourceReferences(presentation::ResourceId resource) const;
  [[nodiscard]] NexoraAudioUsageV1 Usage() const;
  // Successfully accepted sink frames only; never a physical playback or A/V clock.
  [[nodiscard]] std::uint64_t SubmittedFrames() const noexcept;
  [[nodiscard]] double SubmittedSeconds() const noexcept;

private:
  struct Implementation;
  std::unique_ptr<Implementation> implementation_;
};
} // namespace nexora::runtime::audio
