#include "Auxiliary.h"
#include <algorithm>
#include <cmath>
namespace nexora::runtime::audio::detail {
AuxiliaryStats AuxiliaryRack::Stats() const noexcept {
  AuxiliaryStats s;
  for (const auto &graph : graphs_)
    if (graph) {
      ++s.graphs;
      s.nodes += graph->NodeCount();
      s.delay_bytes += graph->DelayBytes();
      s.convolution_bytes += graph->ConvolutionBytes();
      s.scratch_bytes += graph->ScratchBytes();
    }
  for (const auto &transition : transitions_) {
    const auto retiring = transition.Info();
    s.retiring_graphs += retiring.source == DspFadeSource::Graph ? 1U : 0U;
    s.nodes += retiring.retiring_nodes;
    s.delay_bytes += retiring.retiring_delay_bytes;
    s.convolution_bytes += retiring.retiring_convolution_bytes;
    s.scratch_bytes += retiring.retiring_scratch_bytes;
  }
  return s;
}
bool AuxiliaryRack::Install(std::size_t slot, std::unique_ptr<DspGraph> &graph, std::uint32_t rate,
                            std::uint32_t fade_frames) noexcept {
  if (slot >= graphs_.size() || !graph || graph->SampleRate() != rate ||
      fade_frames > MaximumDspFadeFrames || (fade_frames && transitions_[slot].Active()))
    return false;
  auto usage = Stats();
  const auto &old = graphs_[slot];
  if (!fade_frames) {
    const auto retiring = transitions_[slot].Info();
    usage.nodes -= (old ? old->NodeCount() : 0) + retiring.retiring_nodes;
    usage.delay_bytes -= (old ? old->DelayBytes() : 0) + retiring.retiring_delay_bytes;
    usage.convolution_bytes -=
        (old ? old->ConvolutionBytes() : 0) + retiring.retiring_convolution_bytes;
    usage.scratch_bytes -= (old ? old->ScratchBytes() : 0) + retiring.retiring_scratch_bytes;
  }
  usage.nodes += graph->NodeCount();
  usage.delay_bytes += graph->DelayBytes();
  usage.convolution_bytes += graph->ConvolutionBytes();
  usage.scratch_bytes += graph->ScratchBytes();
  if (usage.nodes > MaximumAuxiliaryNodes || usage.delay_bytes > MaximumAuxiliaryDelayBytes ||
      usage.convolution_bytes > MaximumAuxiliaryConvolutionBytes ||
      usage.scratch_bytes > MaximumAuxiliaryScratchBytes)
    return false;
  if (fade_frames)
    transitions_[slot].Begin(std::move(graphs_[slot]), {}, fade_frames, true);
  else
    transitions_[slot].Clear();
  graphs_[slot] = std::move(graph);
  return true;
}
DspFadeInfo AuxiliaryRack::FadeInfo(std::size_t slot) const noexcept {
  return slot < transitions_.size() ? transitions_[slot].Info() : DspFadeInfo{};
}
void AuxiliaryRack::Finish() noexcept {
  for (auto &transition : transitions_)
    transition.Finish();
}
bool AuxiliaryRack::ReturnGain(std::size_t slot, float gain) noexcept {
  if (slot >= graphs_.size() || !std::isfinite(gain) || gain < 0 || gain > 16)
    return false;
  gains_[slot] = gain;
  return true;
}
bool AuxiliaryRack::Clear(std::size_t slot) noexcept {
  if (slot >= graphs_.size())
    return false;
  transitions_[slot].Clear();
  graphs_[slot].reset();
  return true;
}
bool AuxiliaryRack::Reset(std::size_t slot) noexcept {
  if (slot >= graphs_.size())
    return false;
  transitions_[slot].Clear();
  if (graphs_[slot])
    graphs_[slot]->Reset();
  return true;
}
bool AuxiliaryRack::Process(std::span<float> dry, std::span<const std::span<float>> sends,
                            std::uint32_t rate) noexcept {
  if (sends.size() != graphs_.size() || dry.empty() || dry.size() % 2 || dry.size() > 8192)
    return false;
  for (const auto send : sends)
    if (send.size() != dry.size())
      return false;
  for (std::size_t slot = 0; slot < graphs_.size(); ++slot)
    if (graphs_[slot]) {
      auto &graph = *graphs_[slot];
      if (graph.SampleRate() != rate || !transitions_[slot].Process(graph, sends[slot], {}))
        return false;
      for (std::size_t i = 0; i < dry.size(); ++i)
        dry[i] = static_cast<float>(double(dry[i]) + double(sends[slot][i]) * gains_[slot]);
    }
  return true;
}
} // namespace nexora::runtime::audio::detail
