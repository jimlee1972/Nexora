#pragma once
#include "Fade.h"
#include "Nexora/AudioPlayback/AudioPlayback.h"
#include "Nexora/AudioPlayback/Dsp.h"
#include <array>
namespace nexora::runtime::audio::detail {
class AuxiliaryRack final {
public:
  bool Install(std::size_t slot, std::unique_ptr<DspGraph> &graph, std::uint32_t rate,
               std::uint32_t fade_frames) noexcept;
  DspFadeInfo FadeInfo(std::size_t slot) const noexcept;
  void Finish() noexcept;
  bool ReturnGain(std::size_t slot, float gain) noexcept;
  bool Clear(std::size_t slot) noexcept;
  bool Reset(std::size_t slot) noexcept;
  AuxiliaryStats Stats() const noexcept;
  bool Process(std::span<float> dry, std::span<const std::span<float>> sends,
               std::uint32_t rate) noexcept;

private:
  std::array<std::unique_ptr<DspGraph>, GameplayAudio::MaximumAuxiliaryBuses> graphs_;
  std::array<GraphTransition, GameplayAudio::MaximumAuxiliaryBuses> transitions_;
  std::array<float, GameplayAudio::MaximumAuxiliaryBuses> gains_{1, 1, 1, 1};
};
} // namespace nexora::runtime::audio::detail
