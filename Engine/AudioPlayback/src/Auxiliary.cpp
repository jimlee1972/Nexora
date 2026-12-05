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
  return s;
}
bool AuxiliaryRack::Install(std::size_t slot, std::unique_ptr<DspGraph> &graph,
                            std::uint32_t rate) noexcept {
  if (slot >= graphs_.size() || !graph || graph->SampleRate() != rate)
    return false;
  auto usage = Stats();
  const auto &old = graphs_[slot];
  usage.delay_bytes = usage.delay_bytes - (old ? old->DelayBytes() : 0) + graph->DelayBytes();
  usage.convolution_bytes =
      usage.convolution_bytes - (old ? old->ConvolutionBytes() : 0) + graph->ConvolutionBytes();
  usage.scratch_bytes =
      usage.scratch_bytes - (old ? old->ScratchBytes() : 0) + graph->ScratchBytes();
  if (usage.delay_bytes > MaximumAuxiliaryDelayBytes ||
      usage.convolution_bytes > MaximumAuxiliaryConvolutionBytes ||
      usage.scratch_bytes > MaximumAuxiliaryScratchBytes)
    return false;
  graphs_[slot] = std::move(graph);
  return true;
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
  graphs_[slot].reset();
  return true;
}
bool AuxiliaryRack::Reset(std::size_t slot) noexcept {
  if (slot >= graphs_.size())
    return false;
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
      if (graph.SampleRate() != rate || !graph.Process(sends[slot]))
        return false;
      for (std::size_t i = 0; i < dry.size(); ++i)
        dry[i] = static_cast<float>(double(dry[i]) + double(sends[slot][i]) * gains_[slot]);
    }
  return true;
}
} // namespace nexora::runtime::audio::detail
