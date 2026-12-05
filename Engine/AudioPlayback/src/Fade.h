#pragma once
#include "Nexora/AudioPlayback/AudioPlayback.h"
#include <array>
namespace nexora::runtime::audio::detail {
class GraphTransition final {
public:
  void Begin(std::unique_ptr<DspGraph> previous_graph, std::unique_ptr<DspChain> previous_chain,
             std::uint32_t frames, bool previous_silence = false) noexcept;
  bool Process(DspGraph &current, std::span<float> stereo,
               std::span<const DspAutomationEvent> events) noexcept;
  [[nodiscard]] bool Active() const noexcept { return frames_ && elapsed_ < frames_; }
  [[nodiscard]] DspFadeInfo Info() const noexcept;
  void Finish() noexcept; // Only after mixer/sink return, never in Process.
  void Clear() noexcept;

private:
  std::unique_ptr<DspGraph> previous_graph_;
  std::unique_ptr<DspChain> previous_chain_;
  std::uint32_t frames_{}, elapsed_{};
  bool previous_silence_{};
  std::array<float, DspChain::MaximumFrames * 2> input_{};
};
} // namespace nexora::runtime::audio::detail
