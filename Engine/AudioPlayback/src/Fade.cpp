#include "Fade.h"
#include <algorithm>
#include <cmath>
namespace nexora::runtime::audio::detail {
void GraphTransition::Begin(std::unique_ptr<DspGraph> graph, std::unique_ptr<DspChain> chain,
                            std::uint32_t frames, bool previous_silence) noexcept {
  Clear();
  previous_graph_ = std::move(graph);
  previous_chain_ = std::move(chain);
  frames_ = frames;
  previous_silence_ = previous_silence;
}
bool GraphTransition::Process(DspGraph &current, std::span<float> stereo,
                              std::span<const DspAutomationEvent> events) noexcept {
  if (!Active())
    return current.Process(stereo, events);
  const auto count = std::min<std::size_t>(stereo.size() / 2, frames_ - elapsed_);
  std::copy_n(stereo.begin(), count * 2, input_.begin());
  if (!current.Process(stereo, events))
    return false;
  auto previous = std::span(input_).first(count * 2);
  if (previous_graph_) {
    if (!previous_graph_->Process(previous))
      return false;
  } else if (previous_chain_) {
    if (!previous_chain_->Process(previous))
      return false;
  } else
    for (auto &v : previous)
      v = previous_silence_ ? 0.F : std::clamp(v, -1.F, 1.F);
  for (std::size_t frame = 0; frame < count; ++frame) {
    const double alpha = double(++elapsed_) / frames_;
    for (std::size_t channel = 0; channel < 2; ++channel) {
      const auto i = frame * 2 + channel;
      stereo[i] = static_cast<float>(std::lerp(double(previous[i]), double(stereo[i]), alpha));
    }
  }
  return true;
}
DspFadeInfo GraphTransition::Info() const noexcept {
  DspFadeInfo result;
  result.frames = frames_;
  result.elapsed = elapsed_;
  result.scratch_bytes = sizeof(input_);
  if (!frames_)
    return result;
  result.source = previous_graph_     ? DspFadeSource::Graph
                  : previous_chain_   ? DspFadeSource::Chain
                  : previous_silence_ ? DspFadeSource::Silence
                                      : DspFadeSource::Bypass;
  if (previous_graph_) {
    result.retiring_nodes = previous_graph_->NodeCount();
    result.retiring_delay_bytes = previous_graph_->DelayBytes();
    result.retiring_convolution_bytes = previous_graph_->ConvolutionBytes();
    result.retiring_scratch_bytes = previous_graph_->ScratchBytes();
  } else if (previous_chain_) {
    result.retiring_nodes = previous_chain_->NodeCount();
    result.retiring_delay_bytes = previous_chain_->DelayBytes();
    result.retiring_convolution_bytes = previous_chain_->ConvolutionBytes();
    result.retiring_scratch_bytes = DspChain::MaximumFrames * 2 * sizeof(double);
  }
  return result;
}
void GraphTransition::Finish() noexcept {
  if (frames_ && elapsed_ == frames_)
    Clear();
}
void GraphTransition::Clear() noexcept {
  previous_graph_.reset();
  previous_chain_.reset();
  frames_ = elapsed_ = 0;
  previous_silence_ = false;
}
} // namespace nexora::runtime::audio::detail
