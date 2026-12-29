#pragma once
#include "Nexora/Runtime/Api.h"
#include "nexora/gameplay_audio.h"
#include "nexora/gameplay_audio_state.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace nexora::runtime {
// All calls, including destruction, must be serialized on the owner thread.
// Sink callbacks must consume/copy the borrowed stereo samples synchronously.
class NEXORA_RUNTIME_API GameplayAudio final {
public:
  struct Limits final {
    std::uint32_t assets{256};
    std::uint64_t active_bytes{64ULL * 1024 * 1024};
    std::uint64_t live_bytes{128ULL * 1024 * 1024};
  };
  using Sink = bool (*)(void *, const float *, std::uint32_t frames, std::uint32_t sample_rate);
  // Optional host-owned processor runs after voice sums and before finite validation/final
  // clipping. Must not reenter; context outlives Pump. False consumes the block and disables
  // output.
  using Processor = bool (*)(void *, float *, std::uint32_t frames,
                             std::uint32_t sample_rate) noexcept;
  void SetProcessor(Processor processor, void *context) noexcept;
  static constexpr std::size_t MaximumAuxiliaryBuses = 4;
  static constexpr std::size_t AuxiliaryScratchBytes = MaximumAuxiliaryBuses * 8192 * sizeof(float);
  struct VoiceSend final {
    float dry{1};
    std::array<float, MaximumAuxiliaryBuses> gains{};
  };
  // Post voice/bus/spatial gain, before master processing/final clip. Metadata and samples
  // are borrowed for this call; no reentry/throw. Send histories belong to the host context.
  using AuxiliaryProcessor = bool (*)(void *, std::span<float> dry,
                                      std::span<const std::span<float>> sends,
                                      std::uint32_t sample_rate) noexcept;
  void SetAuxiliaryProcessor(AuxiliaryProcessor processor, void *context) noexcept;
  bool SetVoiceSend(std::uint64_t voice, VoiceSend send) noexcept;
  [[nodiscard]] std::optional<VoiceSend> VoiceSends(std::uint64_t voice) const noexcept;
  struct VoiceRender final {
    bool downmix{};
    float left{1}, right{1};
    double rate{1};
  };
  // C++ host-only coefficients, copied with voice state on reload. Invalid input preserves
  // coefficients/cursor; downmix folds stereo to mono before channel gains. Owner thread only.
  bool SetVoiceRender(std::uint64_t voice, VoiceRender render) noexcept;
  // Owner-thread snapshots of ordinary music/SFX voices on current assets.
  // The host restores matching source registrations. Legacy snapshots inherit current bus gains.
  struct PlaybackVoice final {
    std::uint64_t id{}, asset{};
    std::uint32_t slot{}, bus{};
    bool loop{}, paused{};
    float gain{};
    double cursor{};
  };
  struct Playback final {
    std::uint64_t next_id{};
    std::uint32_t rate{};
    std::vector<PlaybackVoice> voices;
    std::optional<std::array<float, 4>> gains{};
  };
  [[nodiscard]] std::optional<double> VoiceCursor(std::uint64_t voice) const noexcept;
  [[nodiscard]] std::optional<Playback> CapturePlayback() const;
  // Owner-thread comparison only. Includes retired sample generations and non-default routing.
  // The first probe of each immutable generation scans its PCM. No device or sink calls.
  [[nodiscard]] std::optional<std::uint64_t> ReplayFingerprint() const;
  // Full owner-thread mixer checkpoint, including retired generations. Restore keeps
  // borrowed API contexts, device handles and processor callbacks with the destination.
  [[nodiscard]] std::optional<std::vector<std::byte>> Checkpoint() const;
  [[nodiscard]] bool RestoreCheckpoint(std::span<const std::byte> bytes);
  // Requires a fresh mixer. Restores all slots together without calling the sink.
  bool RestorePlayback(const Playback &state);
  explicit GameplayAudio(std::uint32_t sample_rate = 48000, std::uint32_t maximum_voices = 64);
  GameplayAudio(std::uint32_t sample_rate, std::uint32_t maximum_voices, Limits limits);
  ~GameplayAudio();
  GameplayAudio(const GameplayAudio &) = delete;
  GameplayAudio &operator=(const GameplayAudio &) = delete;
  // Copies mono or stereo interleaved normalized finite samples. Active voices
  // retain their original sample generation if the asset is replaced/removed.
  bool RegisterPcm(std::uint64_t asset, std::uint32_t sample_rate, std::uint32_t channels,
                   std::span<const float> samples);
  // Strict little-endian RIFF/WAVE PCM16 mono/stereo or IEEE float32 input.
  bool RegisterWave(std::uint64_t asset, std::span<const std::byte> bytes);
  bool RemoveAsset(std::uint64_t asset);
  void SetOutput(Sink sink, void *context);
  // Linux ALSA or Windows waveOut default device, dynamically loaded. Fails
  // when unavailable; other platforms require an application-provided sink.
  // ALSA owns a private configuration snapshot until close/reopen; it never
  // replaces or frees another client's global configuration cache.
  bool OpenDefaultOutput(std::string &error);
  void CloseOutput();
  // Mixes and submits up to 4096 stereo frames. No Zig callbacks or asset IO.
  // Failure disables output; play then returns unsupported until reconfigured.
  bool Pump(std::uint32_t frames);
  // Mixed/consumed frames, including processor/sink failure. Not a device clock.
  // Stays with the output owner on reload; new forks start at zero.
  [[nodiscard]] std::uint64_t MixedFrames() const noexcept;
  [[nodiscard]] NexoraGameplayAudioApiV1 Api() noexcept;
  [[nodiscard]] NexoraGameplayAudioStateApiV1 StateApi() noexcept;
  // Unpublished owner-thread mixer branch: copies voice IDs/cursors, assets/generations,
  // gains, counters and budgets without opening/copying a native device or invoking a sink.
  // Playback may be staged against the source's output availability; Pump needs a real sink.
  // Master/auxiliary processors and contexts are not copied; swaps keep them with the output owner.
  // Allocation may throw and leaves the source unchanged.
  [[nodiscard]] std::unique_ptr<GameplayAudio> ForkForReload() const;
  // Exchanges only mixer state with a related branch; native output stays with each owner.
  // The embedding MUST route generation-owned API proxies before retirement/commit: raw API
  // contexts remain attached to their original mixer object, rather than following voices.
  [[nodiscard]] bool SwapReloadMixer(GameplayAudio &branch) noexcept;

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};
} // namespace nexora::runtime
