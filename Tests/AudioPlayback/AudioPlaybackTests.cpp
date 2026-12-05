#include "Nexora/AudioPlayback/AudioPlayback.h"
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>
using nexora::runtime::audio::AudioPlayback;
using namespace nexora::runtime::presentation;
namespace {
void Require(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}
void Near(float actual, float expected) {
  Require(std::abs(actual - expected) < .00001F, "independent PCM sample oracle");
}
struct Capture final {
  std::vector<float> samples;
  unsigned calls{};
  bool fail{};
  static bool Write(void *context, const float *samples, std::uint32_t frames, std::uint32_t rate) {
    auto &s = *static_cast<Capture *>(context);
    Require(rate == 48000, "actual mixer rate");
    ++s.calls;
    s.samples.assign(samples, samples + frames * 2);
    return !s.fail;
  }
  void Mono(float a, float b) const {
    Require(samples.size() == 4, "two stereo output frames");
    Near(samples[0], a);
    Near(samples[1], a);
    Near(samples[2], b);
    Near(samples[3], b);
  }
};
void CoreGains() {
  ResidencyTracker resources;
  AudioEngine events(2, resources);
  Require(events.SetBusGain("Master", .5F) && events.SetBusGain("Music", .5F), "named buses");
  const auto master = events.Play({1, "Master", .8F, false});
  const auto music = events.Play({1, "Music", .8F, false});
  Require(master && music && events.BusCount() == 2, "actual presentation voice owner");
  Near(events.EffectiveGain(*master), .4F);
  Near(events.EffectiveGain(*music), .2F);
  Require(events.SetVoiceGain(*master, .4F), "update shared event gain");
  Near(events.EffectiveGain(*master), .2F);
  Require(events.BusGain("Music") == .5F && !events.BusGain("missing"), "copied optional bus gain");
  Require(!events.SetVoiceGain(*master, -1) && !events.SetVoiceGain(999, 1),
          "invalid gain/stale voice");
  Require(events.Stop(*master) && resources.References(1) == 1 && events.Stop(*music) &&
              resources.References(1) == 0,
          "balanced shared event residency");
}
void Events() {
  CoreGains();
  AudioPlayback audio(48000, 2);
  Capture capture;
  std::array<float, 4> pcm{.25F, .5F, -.5F, -.25F};
  Require(audio.RegisterPcm(10, 24000, 1, pcm), "copy real PCM");
  pcm.fill(9);
  Require(!audio.Play({10, "Master", 1, false}) && audio.ResourceReferences(10) == 0,
          "unavailable output publishes no voice");
  audio.SetOutput(Capture::Write, &capture);
  Require(audio.SetBusGain("Master", .5F) && audio.SetBusGain("Music", .5F), "bridge gains");
  const auto master = audio.Play({10, "Master", .8F, false});
  const auto music = audio.Play({10, "Music", .8F, false});
  Require(master && music && *master != *music && audio.ResourceReferences(10) == 2,
          "paired logical/mixed voices pin one resource independently");
  Require(!audio.Play({10, "Master", 1, false}) && audio.ActiveVoices() == 2, "hard voice bound");
  Require(audio.Pump(2), "native PCM mix and submit");
  capture.Mono(.15F, .15F);
  Require(audio.SetBusGain("Master", .25F) && audio.Pump(2), "update active bus gains");
  capture.Mono(.15F, .15F);
  Require(audio.SetGain(*master, .4F) && audio.SetPaused(*music, true) && audio.Pump(2),
          "voice gain and paused cursor");
  capture.Mono(-.05F, -.05F);
  Require(audio.SetPaused(*master, true) && audio.SetPaused(*music, false) &&
              audio.SetAttenuation(*music, .5F) && audio.Pump(2),
          "resume with independent attenuation");
  capture.Mono(-.025F, -.025F);
  Require(audio.Stop(*music) && audio.ResourceReferences(10) == 1 && !audio.Playing(*music),
          "stop releases only its own reference");
  Require(audio.SetPaused(*master, false) && audio.Pump(2), "resume exact retained position");
  capture.Mono(-.025F, -.025F);
  Require(audio.ActiveVoices() == 0 && audio.ResourceReferences(10) == 0 && !audio.Playing(*master),
          "natural mixer completion releases event residency");
  Require(audio.SubmittedFrames() == 10 &&
              std::abs(audio.SubmittedSeconds() - 10.0 / 48000) < 1e-12,
          "accepted-frame diagnostic accounting");
  Require(!audio.Stop(*master) && !audio.SetGain(*master, 1) && !audio.SetPaused(*master, true),
          "completed handles remain stale");
  Require(audio.SetBusGain("Master", 1), "restore master");
  const std::array<float, 4> stereo{.1F, -.2F, .3F, -.4F};
  Require(audio.RegisterPcm(20, 48000, 2, stereo), "real stereo");
  auto loop = audio.Play({20, "Master", 1, false}, true);
  Require(loop.has_value(), "loop starts");
  Require(audio.Pump(3), "loop stereo boundaries");
  const std::array<float, 6> expected{.1F, -.2F, .3F, -.4F, .1F, -.2F};
  for (std::size_t i = 0; i < expected.size(); ++i)
    Near(capture.samples[i], expected[i]);
  const std::array<float, 2> replacement{.6F, -.7F};
  Require(audio.RegisterPcm(20, 48000, 2, replacement), "replacement is a new PCM generation");
  auto once = audio.Play({20, "Master", 1, false});
  Require(once && *once > *loop, "monotonic public handles");
  Require(audio.Pump(1), "old loop plus replaced one-shot");
  Near(capture.samples[0], .9F);
  Near(capture.samples[1], -1);
  Require(!audio.Playing(*once) && audio.Playing(*loop) && audio.RemoveAsset(20),
          "one-shot completion and registration removal preserve old loop");
  Require(audio.Usage().retired_generations == 1 && audio.ResourceReferences(20) == 1 &&
              audio.Pump(1),
          "retired generation remains pinned by its actual voice");
  Near(capture.samples[0], .1F);
  Near(capture.samples[1], -.2F);
  Require(audio.Stop(*loop) && audio.Usage().retired_generations == 0 &&
              audio.ResourceReferences(20) == 0,
          "last voice retires removed PCM and event residency together");
  const unsigned char wave[]{'R',  'I',  'F', 'F', 40, 0,    0, 0, 'W', 'A',  'V', 'E',
                             'f',  'm',  't', ' ', 16, 0,    0, 0, 1,   0,    1,   0,
                             0x80, 0xbb, 0,   0,   0,  0x77, 1, 0, 2,   0,    16,  0,
                             'd',  'a',  't', 'a', 4,  0,    0, 0, 0,   0x40, 0,   0xc0};
  Require(audio.RegisterWave(30, std::as_bytes(std::span(wave))), "existing strict WAV decoder");
  auto wav = audio.Play({30, "Master", 1, false});
  Require(wav && audio.Pump(2), "WAV reaches native mixer");
  capture.Mono(.5F, -.5F);
  Require(!audio.Playing(*wav) && audio.ResourceReferences(30) == 0, "WAV completion releases pin");
  const auto usage = audio.Usage();
  for (const auto &event :
       std::array<AudioEvent, 5>{{{10, "Master", 1, true},
                                  {999, "Master", 1, false},
                                  {10, "missing", 1, false},
                                  {10, "Master", 17, false},
                                  {10, "Master", std::numeric_limits<float>::quiet_NaN(), false}}})
    Require(!audio.Play(event), "invalid/missing/streaming event rejected");
  Require(audio.Usage().active_voices == usage.active_voices && audio.ResourceReferences(10) == 0,
          "failed publication leaves no phantom logical or mixed voices");
  Require(!audio.RegisterPcm(0, 48000, 1, replacement) && !audio.RegisterWave(0, {}),
          "invalid assets");
  Require(!audio.SetBusGain(std::string(65, 'b'), 1) && !audio.SetBusGain("bad\nname", 1) &&
              !audio.SetBusGain("Master", 2),
          "bounded bus keys/gains");
  for (unsigned i = 0; i < 62; ++i)
    Require(audio.SetBusGain("b" + std::to_string(i), 1), "bounded named buses");
  Require(!audio.SetBusGain("overflow", 1) && audio.SetBusGain("b0", .5F),
          "new-bus quota preserves updates");
  const auto submitted = audio.SubmittedFrames();
  const auto calls = capture.calls;
  Require(!audio.Pump(0) && !audio.Pump(4097) && audio.SubmittedFrames() == submitted &&
              capture.calls == calls,
          "invalid output blocks leave sink and counters untouched");
  bool threw = false;
  try {
    AudioPlayback invalid(7999, 1);
  } catch (const std::invalid_argument &) {
    threw = true;
  }
  Require(threw, "invalid construction fails before output");
}
void RoomsAndLifetime() {
  AudioPlayback audio;
  Capture capture;
  audio.SetOutput(Capture::Write, &capture);
  const std::array<float, 4> pcm{.2F, .4F, .6F, .8F};
  Require(audio.RegisterPcm(1, 48000, 1, pcm), "owned room source");
  auto voice = audio.Play({1, "Master", 1, false}, true);
  Require(voice.has_value(), "room voice");
  {
    nexora::runtime::presentation_v2::RoomAudioGraph graph;
    Require(graph.AddPortal(1, 2, .5F) && graph.AddPortal(2, 3, .5F) && graph.AddPortal(1, 3, .1F),
            "actual graph with competing paths");
    Require(audio.SetRoomRoute(*voice, graph, 1, 3), "snapshot best portal transmission");
  }
  Require(audio.Pump(1), "room graph can be destroyed before PCM submission");
  Near(capture.samples[0], .05F);
  nexora::runtime::presentation_v2::RoomAudioGraph disconnected;
  Require(audio.SetRoomRoute(*voice, disconnected, 1, 9) && audio.Pump(1),
          "unreachable rooms mute without retirement");
  Near(capture.samples[0], 0);
  Require(audio.Playing(*voice) && audio.ResourceReferences(1) == 1, "muted source stays live");
  Require(audio.SetRoomRoute(*voice, disconnected, 1, 1) && audio.Pump(1),
          "same-room full transmission");
  Near(capture.samples[0], .6F);
  Require(!audio.SetRoomRoute(*voice, disconnected, 0, 1) && !audio.SetAttenuation(*voice, -1) &&
              !audio.SetAttenuation(*voice, std::numeric_limits<float>::infinity()) &&
              !audio.SetGain(*voice, 17),
          "invalid route/gain leaves live state");
  const auto submitted = audio.SubmittedFrames();
  audio.CloseOutput();
  audio.CloseOutput();
  Require(!audio.OutputAvailable() && !audio.Pump(1) && audio.SubmittedFrames() == submitted &&
              audio.Playing(*voice) && audio.ResourceReferences(1) == 1,
          "close preserves voice cursor and references");
  audio.SetOutput(Capture::Write, &capture);
  Require(audio.Pump(1), "reopen via explicit host sink");
  Near(capture.samples[0], .8F);
  capture.fail = true;
  Require(!audio.Pump(1) && !audio.OutputAvailable() && audio.Playing(*voice) &&
              audio.SubmittedFrames() == submitted + 1,
          "failed consumed block is not successful submission");
  Near(capture.samples[0], .2F);
  capture.fail = false;
  audio.SetOutput(Capture::Write, &capture);
  Require(audio.Pump(1), "retry after explicit output replacement");
  Near(capture.samples[0], .4F);
  audio.StopAll();
  audio.StopAll();
  Require(audio.ActiveVoices() == 0 && audio.ResourceReferences(1) == 0 &&
              audio.Usage().active_voices == 0,
          "idempotent stop-all balances logical/native ownership");
  const std::array<float, 1> short_pcm{.7F};
  Require(audio.RegisterPcm(2, 48000, 1, short_pcm), "short one-shot");
  auto once = audio.Play({2, "Master", 1, false});
  Require(once.has_value(), "one-shot before sink failure");
  capture.fail = true;
  Require(!audio.Pump(1) && !audio.Playing(*once) && audio.ResourceReferences(2) == 0 &&
              audio.ActiveVoices() == 0,
          "failed sink still reaps a completed consumed voice");
  nexora::runtime::GameplayAudio::Limits limits{1, 16, 32};
  AudioPlayback bounded(48000, 2, limits);
  Capture limited;
  bounded.SetOutput(Capture::Write, &limited);
  Require(bounded.RegisterPcm(1, 48000, 1, pcm), "bounded PCM registration");
  auto pinned = bounded.Play({1, "Master", 1, false}, true);
  Require(pinned.has_value(), "pinned generation");
  Require(bounded.RegisterPcm(1, 48000, 1, pcm) && bounded.Usage().retired_bytes == 16,
          "replacement accounts for retired generation");
  auto newer = bounded.Play({1, "Master", 1, false}, true);
  Require(newer.has_value(), "pin replacement before another registration");
  Require(!bounded.RegisterPcm(1, 48000, 1, pcm) && bounded.Usage().active_bytes == 16 &&
              bounded.Usage().retired_bytes == 16,
          "live-byte quota refuses third generation atomically");
  Require(bounded.RemoveAsset(1) && bounded.ResourceReferences(1) == 2 && bounded.Stop(*pinned) &&
              bounded.Stop(*newer) && bounded.Usage().retired_bytes == 0,
          "last voice releases removed generation");
  AudioPlayback other;
  Capture independent;
  other.SetOutput(Capture::Write, &independent);
  Require(other.RegisterPcm(1, 48000, 1, short_pcm), "independent owner same resource ID");
  auto second = other.Play({1, "Master", 1, false}, true);
  Require(second.has_value(), "independent loop");
  bounded.StopAll();
  audio.CloseOutput();
  Require(other.Pump(1) && other.Playing(*second) && other.ResourceReferences(1) == 1,
          "another owner's stop/output state cannot mutate this owner");
  Near(independent.samples[0], .7F);
}
} // namespace
int main(int argc, char **argv) {
  try {
    Require(argc == 1 || (argc == 2 && std::string_view(argv[1]) == "--rooms"), "known test mode");
    if (argc == 1)
      Events();
    else
      RoomsAndLifetime();
    return 0;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
