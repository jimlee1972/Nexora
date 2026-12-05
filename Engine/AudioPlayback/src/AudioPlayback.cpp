#include "Nexora/AudioPlayback/AudioPlayback.h"
#include "Auxiliary.h"
#include "Fade.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <thread>

namespace nexora::runtime::audio {
namespace {
bool Gain(float gain) { return std::isfinite(gain) && gain >= 0 && gain <= 16; }
bool Name(std::string_view name) {
  return !name.empty() && name.size() <= 64 &&
         std::ranges::all_of(name, [](unsigned char c) { return c >= 32 && c != 127; });
}
} // namespace
struct AudioPlayback::Implementation final {
  struct Voice final {
    std::uint64_t logical{}, mixed{};
    presentation::ResourceId resource{};
    float attenuation{1};
    std::optional<SpatialEmitter> spatial{};
    SpatialMix resolved{};
  };
  presentation::ResidencyTracker residency;
  presentation::AudioEngine events;
  GameplayAudio mixer;
  std::vector<Voice> voices;
  std::uint32_t rate;
  SpatialListener listener;
  const std::thread::id thread{std::this_thread::get_id()};
  std::uint64_t submitted{};
  std::unique_ptr<DspChain> dsp;
  std::unique_ptr<DspGraph> graph;
  detail::GraphTransition transition;
  detail::AuxiliaryRack auxiliary;
  std::array<DspAutomationEvent, MaximumDspAutomationEvents> automation{};
  std::size_t automation_count{};
  Implementation(std::uint32_t sample_rate, std::uint32_t maximum, GameplayAudio::Limits limits)
      : events(maximum, residency), mixer(sample_rate, maximum, limits), rate(sample_rate) {
    voices.reserve(maximum);
  }
  void RefreshAuxiliary() noexcept {
    if (auxiliary.Stats().graphs)
      mixer.SetAuxiliaryProcessor(
          [](void *p, std::span<float> dry, std::span<const std::span<float>> sends,
             std::uint32_t rate) noexcept {
            return static_cast<detail::AuxiliaryRack *>(p)->Process(dry, sends, rate);
          },
          &auxiliary);
    else
      mixer.SetAuxiliaryProcessor(nullptr, nullptr);
  }
  auto Find(std::uint64_t voice) { return std::ranges::find(voices, voice, &Voice::logical); }
  void Apply(const Voice &voice) {
    const auto api = mixer.Api();
    if (api.set_gain(api.context, voice.mixed,
                     events.EffectiveGain(voice.logical) * voice.attenuation))
      throw std::logic_error("owned audio voice invariant violated");
    const auto render = voice.spatial
                            ? GameplayAudio::VoiceRender{true, voice.resolved.left,
                                                         voice.resolved.right, voice.resolved.rate}
                            : GameplayAudio::VoiceRender{};
    if (!mixer.SetVoiceRender(voice.mixed, render))
      throw std::logic_error("owned audio render invariant violated");
  }
  void Reap() {
    const auto api = mixer.Api();
    for (auto at = voices.begin(); at != voices.end();) {
      std::uint32_t playing{};
      if (api.is_playing(api.context, at->mixed, &playing))
        throw std::logic_error("owned audio query invariant violated");
      if (!playing) {
        events.Stop(at->logical);
        at = voices.erase(at);
      } else {
        ++at;
      }
    }
  }
};
AudioPlayback::AudioPlayback(std::uint32_t rate, std::uint32_t maximum,
                             GameplayAudio::Limits limits) {
  if (rate < 8000 || rate > 192000 || maximum == 0 || maximum > 256)
    throw std::invalid_argument("invalid audio playback rate or voice limit");
  implementation_ = std::make_unique<Implementation>(rate, maximum, limits);
}
AudioPlayback::~AudioPlayback() {
  implementation_->mixer.SetAuxiliaryProcessor(nullptr, nullptr);
  ClearDsp();
  StopAll();
}
bool AudioPlayback::RegisterPcm(presentation::ResourceId resource, std::uint32_t rate,
                                std::uint32_t channels, std::span<const float> samples) {
  return implementation_->mixer.RegisterPcm(resource, rate, channels, samples);
}
bool AudioPlayback::RegisterWave(presentation::ResourceId resource,
                                 std::span<const std::byte> bytes) {
  return implementation_->mixer.RegisterWave(resource, bytes);
}
bool AudioPlayback::RemoveAsset(presentation::ResourceId resource) {
  return implementation_->mixer.RemoveAsset(resource);
}
bool AudioPlayback::SetBusGain(std::string bus, float gain) {
  auto &s = *implementation_;
  if (!Name(bus) || !std::isfinite(gain) || gain < 0 || gain > 1 ||
      (!s.events.BusGain(bus) && s.events.BusCount() >= 64))
    return false;
  if (!s.events.SetBusGain(std::move(bus), gain))
    return false;
  for (const auto &voice : s.voices)
    s.Apply(voice);
  return true;
}
std::optional<std::uint64_t> AudioPlayback::Play(const presentation::AudioEvent &event, bool loop) {
  auto &s = *implementation_;
  if (event.streaming || !event.resource || !Name(event.bus) || !Gain(event.gain) ||
      !s.events.BusGain(event.bus))
    return std::nullopt;
  const auto api = s.mixer.Api();
  const NexoraAudioPlayDesc desc{event.resource, NEXORA_AUDIO_BUS_SFX, loop ? 1U : 0U, 0};
  std::uint64_t mixed{};
  if (api.play(api.context, &desc, &mixed))
    return std::nullopt;
  std::optional<std::uint64_t> logical;
  try {
    logical = s.events.Play(event);
  } catch (...) {
    api.stop(api.context, mixed);
    throw;
  }
  if (!logical) {
    api.stop(api.context, mixed);
    return std::nullopt;
  }
  s.voices.push_back({*logical, mixed, event.resource, 1}); // Constructor reserved the full cap.
  s.Apply(s.voices.back());
  return logical;
}
bool AudioPlayback::Stop(std::uint64_t voice) {
  auto &s = *implementation_;
  const auto at = s.Find(voice);
  if (at == s.voices.end())
    return false;
  const auto api = s.mixer.Api();
  if (api.stop(api.context, at->mixed) || !s.events.Stop(voice))
    throw std::logic_error("owned audio stop invariant violated");
  s.voices.erase(at);
  return true;
}
void AudioPlayback::StopAll() {
  auto &s = *implementation_;
  const auto api = s.mixer.Api();
  api.stop_all(api.context);
  for (const auto &voice : s.voices)
    s.events.Stop(voice.logical);
  s.voices.clear();
}
bool AudioPlayback::SetPaused(std::uint64_t voice, bool paused) {
  auto &s = *implementation_;
  const auto at = s.Find(voice);
  if (at == s.voices.end())
    return false;
  const auto api = s.mixer.Api();
  return api.set_paused(api.context, at->mixed, paused ? 1 : 0) == 0;
}
bool AudioPlayback::SetGain(std::uint64_t voice, float gain) {
  auto &s = *implementation_;
  const auto at = s.Find(voice);
  if (at == s.voices.end() || !Gain(gain) || !s.events.SetVoiceGain(voice, gain))
    return false;
  s.Apply(*at);
  return true;
}
bool AudioPlayback::SetAttenuation(std::uint64_t voice, float attenuation) {
  auto &s = *implementation_;
  const auto at = s.Find(voice);
  if (at == s.voices.end() || !std::isfinite(attenuation) || attenuation < 0 || attenuation > 1)
    return false;
  at->attenuation = attenuation;
  s.Apply(*at);
  return true;
}
bool AudioPlayback::SetListener(const SpatialListener &listener) {
  auto &s = *implementation_;
  if (!ResolveSpatial(listener, SpatialEmitter{}))
    return false;
  std::array<SpatialMix, 256> staged{};
  for (std::size_t i = 0; i < s.voices.size(); ++i) {
    if (!s.voices[i].spatial)
      continue;
    const auto resolved = ResolveSpatial(listener, *s.voices[i].spatial);
    if (!resolved)
      return false;
    staged[i] = *resolved;
  }
  s.listener = listener;
  for (std::size_t i = 0; i < s.voices.size(); ++i) {
    auto &voice = s.voices[i];
    if (!voice.spatial)
      continue;
    voice.resolved = staged[i];
    s.Apply(voice);
  }
  return true;
}
SpatialListener AudioPlayback::Listener() const noexcept { return implementation_->listener; }
bool AudioPlayback::SetSpatial(std::uint64_t id, const SpatialEmitter &emitter) {
  auto &s = *implementation_;
  auto voice = s.Find(id);
  if (voice == s.voices.end())
    return false;
  const auto resolved = ResolveSpatial(s.listener, emitter);
  if (!resolved)
    return false;
  voice->spatial = emitter;
  voice->resolved = *resolved;
  s.Apply(*voice);
  return true;
}
bool AudioPlayback::ClearSpatial(std::uint64_t id) {
  auto &s = *implementation_;
  auto voice = s.Find(id);
  if (voice == s.voices.end())
    return false;
  voice->spatial.reset();
  voice->resolved = {};
  s.Apply(*voice);
  return true;
}
std::optional<SpatialMix> AudioPlayback::Spatial(std::uint64_t id) const noexcept {
  const auto &s = *implementation_;
  const auto voice = std::ranges::find(s.voices, id, &Implementation::Voice::logical);
  return voice == s.voices.end() || !voice->spatial ? std::nullopt : std::optional{voice->resolved};
}
bool AudioPlayback::SetRoomRoute(std::uint64_t voice, const presentation_v2::RoomAudioGraph &graph,
                                 std::uint64_t source, std::uint64_t listener) {
  if (!source || !listener)
    return false;
  return SetAttenuation(voice, graph.Transmission(source, listener));
}
bool AudioPlayback::SetVoiceSend(std::uint64_t voice, GameplayAudio::VoiceSend send) noexcept {
  auto &s = *implementation_;
  if (s.thread != std::this_thread::get_id())
    return false;
  const auto found = s.Find(voice);
  return found != s.voices.end() && s.mixer.SetVoiceSend(found->mixed, send);
}
std::optional<GameplayAudio::VoiceSend>
AudioPlayback::VoiceSends(std::uint64_t voice) const noexcept {
  const auto &s = *implementation_;
  if (s.thread != std::this_thread::get_id())
    return {};
  const auto found = std::ranges::find(s.voices, voice, &Implementation::Voice::logical);
  return found == s.voices.end() ? std::nullopt : s.mixer.VoiceSends(found->mixed);
}
bool AudioPlayback::SetPreparedAuxiliaryGraph(std::size_t slot,
                                              std::unique_ptr<DspGraph> &graph) noexcept {
  return SetPreparedAuxiliaryGraph(slot, graph, 0);
}
bool AudioPlayback::SetPreparedAuxiliaryGraph(std::size_t slot, std::unique_ptr<DspGraph> &graph,
                                              std::uint32_t fade_frames) noexcept {
  auto &s = *implementation_;
  if (s.thread != std::this_thread::get_id() ||
      !s.auxiliary.Install(slot, graph, s.rate, fade_frames))
    return false;
  s.RefreshAuxiliary();
  return true;
}
DspFadeInfo AudioPlayback::AuxiliaryFadeInfo(std::size_t slot) const noexcept {
  return implementation_->auxiliary.FadeInfo(slot);
}
bool AudioPlayback::SetAuxiliaryReturnGain(std::size_t slot, float gain) noexcept {
  auto &s = *implementation_;
  return s.thread == std::this_thread::get_id() && s.auxiliary.ReturnGain(slot, gain);
}
bool AudioPlayback::ClearAuxiliaryGraph(std::size_t slot) noexcept {
  auto &s = *implementation_;
  if (s.thread != std::this_thread::get_id() || !s.auxiliary.Clear(slot))
    return false;
  s.RefreshAuxiliary();
  return true;
}
bool AudioPlayback::ResetAuxiliaryGraph(std::size_t slot) noexcept {
  auto &s = *implementation_;
  return s.thread == std::this_thread::get_id() && s.auxiliary.Reset(slot);
}
AuxiliaryStats AudioPlayback::AuxiliaryUsage() const noexcept {
  return implementation_->auxiliary.Stats();
}
bool AudioPlayback::SetDsp(std::span<const DspNode> nodes, DspLimits limits) {
  auto &s = *implementation_;
  auto chain = DspChain::Create(s.rate, nodes, limits);
  if (!chain)
    return false;
  s.transition.Clear();
  s.mixer.SetProcessor(
      [](void *context, float *samples, std::uint32_t frames, std::uint32_t rate) noexcept {
        auto &dsp = *static_cast<DspChain *>(context);
        return dsp.SampleRate() == rate && dsp.Process({samples, std::size_t(frames) * 2});
      },
      chain.get());
  s.dsp = std::move(chain);
  s.graph.reset();
  return true;
}
bool AudioPlayback::SetDspGraph(std::span<const DspGraphNode> nodes,
                                std::span<const DspGraphEdge> edges, DspGraphLimits limits) {
  auto &s = *implementation_;
  auto graph = DspGraph::Create(s.rate, nodes, edges, limits);
  return SetPreparedDspGraph(graph);
}
bool AudioPlayback::SetPreparedDspGraph(std::unique_ptr<DspGraph> &graph) noexcept {
  return SetPreparedDspGraph(graph, 0);
}
bool AudioPlayback::SetPreparedDspGraph(std::unique_ptr<DspGraph> &graph,
                                        std::uint32_t fade_frames) noexcept {
  auto &s = *implementation_;
  if (!graph || graph->SampleRate() != s.rate || s.thread != std::this_thread::get_id() ||
      fade_frames > MaximumDspFadeFrames || (fade_frames && s.transition.Active()))
    return false;
  if (fade_frames)
    s.transition.Begin(std::move(s.graph), std::move(s.dsp), fade_frames);
  else
    s.transition.Clear();
  s.mixer.SetProcessor(
      [](void *context, float *samples, std::uint32_t frames, std::uint32_t rate) noexcept {
        auto &owner = *static_cast<Implementation *>(context);
        return owner.graph && owner.graph->SampleRate() == rate &&
               owner.transition.Process(*owner.graph, {samples, std::size_t(frames) * 2},
                                        std::span(owner.automation).first(owner.automation_count));
      },
      &s);
  s.graph = std::move(graph);
  s.dsp.reset();
  return true;
}
DspFadeInfo AudioPlayback::FadeInfo() const noexcept { return implementation_->transition.Info(); }
void AudioPlayback::ClearDsp() noexcept {
  implementation_->mixer.SetProcessor(nullptr, nullptr);
  implementation_->transition.Clear();
  implementation_->dsp.reset();
  implementation_->graph.reset();
}
void AudioPlayback::ResetDsp() noexcept {
  implementation_->transition.Clear();
  if (implementation_->dsp)
    implementation_->dsp->Reset();
  if (implementation_->graph)
    implementation_->graph->Reset();
}
std::size_t AudioPlayback::DspNodes() const noexcept {
  const auto &s = *implementation_;
  return s.graph ? s.graph->NodeCount() : s.dsp ? s.dsp->NodeCount() : 0;
}
std::size_t AudioPlayback::DspDelayBytes() const noexcept {
  const auto &s = *implementation_;
  return s.graph ? s.graph->DelayBytes() : s.dsp ? s.dsp->DelayBytes() : 0;
}
std::size_t AudioPlayback::DspConvolutionBytes() const noexcept {
  const auto &s = *implementation_;
  return s.graph ? s.graph->ConvolutionBytes() : s.dsp ? s.dsp->ConvolutionBytes() : 0;
}
std::size_t AudioPlayback::DspEdges() const noexcept {
  return implementation_->graph ? implementation_->graph->EdgeCount() : 0;
}
std::size_t AudioPlayback::DspScratchBytes() const noexcept {
  const auto &s = *implementation_;
  return s.graph ? s.graph->ScratchBytes()
         : s.dsp ? DspChain::MaximumFrames * 2 * sizeof(double)
                 : 0;
}
void AudioPlayback::SetOutput(GameplayAudio::Sink sink, void *context) {
  implementation_->mixer.SetOutput(sink, context);
}
bool AudioPlayback::OpenDefaultOutput(std::string &error) {
  return implementation_->mixer.OpenDefaultOutput(error);
}
void AudioPlayback::CloseOutput() { implementation_->mixer.CloseOutput(); }
bool AudioPlayback::ValidateDspAutomation(
    std::uint32_t frames, std::span<const DspAutomationEvent> events) const noexcept {
  return implementation_->graph && implementation_->graph->ValidateAutomation(frames, events);
}
std::uint32_t AudioPlayback::SampleRate() const noexcept { return implementation_->rate; }
std::uint64_t AudioPlayback::MixedFrames() const noexcept {
  return implementation_->mixer.MixedFrames();
}
void AudioPlayback::CancelDspAutomation() noexcept {
  if (implementation_->graph)
    implementation_->graph->CancelAutomation();
}
std::size_t AudioPlayback::DspActiveRamps() const noexcept {
  return implementation_->graph ? implementation_->graph->ActiveRamps() : 0;
}
std::optional<double> AudioPlayback::DspParameterValue(DspAutomationTarget target) const noexcept {
  return implementation_->graph ? implementation_->graph->ParameterValue(target) : std::nullopt;
}
bool AudioPlayback::Pump(std::uint32_t frames) { return Pump(frames, {}); }
bool AudioPlayback::Pump(std::uint32_t frames, std::span<const DspAutomationEvent> events) {
  auto &s = *implementation_;
  if (!frames || frames > 4096 || frames > UINT64_MAX - s.submitted ||
      (!events.empty() && !s.graph) || (s.graph && !s.graph->ValidateAutomation(frames, events)))
    return false;
  s.automation_count = events.size();
  std::ranges::copy(events, s.automation.begin());
  struct ClearEvents final {
    Implementation &owner;
    ~ClearEvents() {
      owner.automation_count = 0;
      owner.transition.Finish();
      owner.auxiliary.Finish();
    }
  } clear{s};
  const bool accepted = s.mixer.Pump(frames);
  s.Reap();
  if (accepted)
    s.submitted += frames;
  return accepted;
}
bool AudioPlayback::OutputAvailable() const {
  const auto api = implementation_->mixer.Api();
  std::uint32_t available{};
  return api.output_available(api.context, &available) == 0 && available;
}
bool AudioPlayback::Playing(std::uint64_t voice) const {
  const auto &s = *implementation_;
  return std::ranges::any_of(s.voices, [&](const auto &v) { return v.logical == voice; });
}
std::size_t AudioPlayback::ActiveVoices() const noexcept { return implementation_->voices.size(); }
std::size_t AudioPlayback::ResourceReferences(presentation::ResourceId resource) const {
  return implementation_->residency.References(resource);
}
NexoraAudioUsageV1 AudioPlayback::Usage() const {
  const auto api = implementation_->mixer.StateApi();
  NexoraAudioUsageV1 usage{};
  usage.struct_size = sizeof(usage);
  if (api.get_usage(api.context, &usage))
    throw std::logic_error("owned audio usage invariant violated");
  return usage;
}
std::uint64_t AudioPlayback::SubmittedFrames() const noexcept { return implementation_->submitted; }
double AudioPlayback::SubmittedSeconds() const noexcept {
  return static_cast<double>(implementation_->submitted) / implementation_->rate;
}
} // namespace nexora::runtime::audio
