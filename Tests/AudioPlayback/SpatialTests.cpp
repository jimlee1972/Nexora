#include "Nexora/AudioPlayback/AudioPlayback.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <numbers>
#include <source_location>
#include <stdexcept>
#include <vector>
namespace allocation_probe {
extern thread_local bool active;
extern thread_local std::size_t calls;
} // namespace allocation_probe
using namespace nexora::runtime;
using namespace nexora::runtime::audio;
namespace audio_dsp_tests {
namespace {
void Require(bool ok, const char *message) {
  if (!ok)
    throw std::runtime_error(message);
}
void Near(double a, double b, std::source_location at = std::source_location::current()) {
  if (!std::isfinite(a) || std::abs(a - b) > 2e-6) {
    std::cerr << "spatial line " << at.line() << " actual=" << a << " expected=" << b << '\n';
    throw std::runtime_error("independent spatial sample oracle");
  }
}
SpatialMix Resolve(const SpatialListener &l, const SpatialEmitter &e) {
  auto v = ResolveSpatial(l, e);
  Require(v.has_value(), "valid bounded spatial snapshot");
  return *v;
}
struct Sink {
  std::array<float, 8192> data{};
  bool fail{};
  unsigned calls{};
  static bool Write(void *context, const float *data, std::uint32_t frames, std::uint32_t rate) {
    auto &s = *static_cast<Sink *>(context);
    Require(rate == 48000 && frames <= 4096, "actual spatial mixer format");
    std::copy_n(data, frames * 2, s.data.begin());
    ++s.calls;
    return !s.fail;
  }
};
} // namespace
void SpatialSignal() {
  SpatialListener listener;
  SpatialEmitter emitter;
  auto resolved = Resolve(listener, emitter);
  Near(resolved.distance, 0);
  Near(resolved.pan, 0);
  Near(resolved.attenuation, 1);
  Near(resolved.left, std::sqrt(.5));
  Near(resolved.right, std::sqrt(.5));
  Near(resolved.rate, 1);
  for (float x : {-1.F, 1.F}) {
    emitter.position = {x, 0, 0};
    resolved = Resolve(listener, emitter);
    Near(resolved.pan, x);
    Near(resolved.left, x < 0 ? 1 : 0);
    Near(resolved.right, x > 0 ? 1 : 0);
  }
  for (auto p : {nexora::math::Vector3{0, 0, 1}, {0, 0, -1}, {0, 1, 0}}) {
    emitter.position = p;
    resolved = Resolve(listener, emitter);
    Near(resolved.pan, 0);
    Near(resolved.left, std::sqrt(.5));
    Near(resolved.right, std::sqrt(.5));
  }
  emitter.position = {1, 0, 0};
  listener.forward = {1, 0, 0};
  Near(Resolve(listener, emitter).pan, 0);
  emitter.position = {0, 0, -1};
  Near(Resolve(listener, emitter).pan, 1);
  listener.forward = {1000, 0, 0};
  listener.up = {.5F, 2, 0};
  Near(Resolve(listener, emitter).pan, 1);
  // Arbitrary rolled frame: forward +Z and up +X makes -Y the listener's right.
  listener.forward = {0, 0, 1};
  listener.up = {1, 0, 0};
  emitter.position = {0, -1, 0};
  Near(Resolve(listener, emitter).pan, 1);
  listener = {};
  emitter.position = {0, 0, 4};
  resolved = Resolve(listener, emitter);
  Near(resolved.attenuation, .25);
  Near(resolved.left * resolved.left + resolved.right * resolved.right, .0625);
  emitter.rolloff = 2;
  Near(Resolve(listener, emitter).attenuation, 1. / 7);
  emitter.position = {0, 0, .5F};
  Near(Resolve(listener, emitter).attenuation, 1);
  emitter.position = {0, 0, 10000};
  Near(Resolve(listener, emitter).attenuation, 0);
  emitter.position = {0, 0, 1e9F};
  Near(Resolve(listener, emitter).left, 0);
  emitter = {};
  emitter.position = {0, 0, 1};
  emitter.cone_inner_degrees = 60;
  emitter.cone_outer_degrees = 120;
  emitter.cone_outer_gain = .2F;
  emitter.forward = {0, 0, -1};
  Near(Resolve(listener, emitter).attenuation, 1);
  emitter.forward = {1, 0, -1};
  Near(Resolve(listener, emitter).attenuation, .6);
  emitter.forward = {1, 0, 0};
  Near(Resolve(listener, emitter).attenuation, .2);
  emitter.cone_outer_degrees = emitter.cone_inner_degrees;
  Near(Resolve(listener, emitter).attenuation, .2);
  emitter.position = {};
  Near(Resolve(listener, emitter).attenuation, 1);
  emitter = {};
  emitter.position = {0, 0, 1};
  emitter.velocity = {0, 0, -171.5F};
  Near(Resolve(listener, emitter).rate, 2);
  emitter.velocity.z = 171.5F;
  Near(Resolve(listener, emitter).rate, 2. / 3);
  emitter.velocity = {10000, 0, 0};
  Near(Resolve(listener, emitter).rate, 1);
  listener.velocity = {0, 0, 171.5F};
  Near(Resolve(listener, emitter).rate, 1.5);
  emitter.velocity = {0, 0, -171.5F};
  Near(Resolve(listener, emitter).rate, 3);
  listener.velocity = {0, 0, 10000};
  emitter.velocity = {0, 0, -10000};
  Near(Resolve(listener, emitter).rate, 4);
  listener.velocity.z = -10000;
  emitter.velocity.z = 10000;
  Near(Resolve(listener, emitter).rate, .25);
  emitter.doppler_factor = 0;
  Near(Resolve(listener, emitter).rate, 1);
  // Actual mixed coefficients, moved source, and no C++ allocation across1024 owner-loop updates.
  AudioPlayback audio;
  Sink sink;
  audio.SetOutput(Sink::Write, &sink);
  const std::array<float, 1> pcm{.5F};
  Require(audio.RegisterPcm(1, 48000, 1, pcm), "actual spatial mono source");
  auto voice = audio.Play({1, "Master", 1, false}, true);
  Require(voice.has_value(), "actual spatial voice");
  emitter = {};
  listener = {};
  allocation_probe::calls = 0;
  allocation_probe::active = true;
  for (unsigned i = 0; i < 1024; ++i) {
    const double angle = double(i) * 2 * std::numbers::pi / 1024;
    emitter.position = {static_cast<float>(4 * std::cos(angle)), 0,
                        static_cast<float>(4 * std::sin(angle))};
    Require(audio.SetSpatial(*voice, emitter) && audio.SetListener(listener) && audio.Pump(1),
            "actual moving emitter/listener consumer");
    Near(sink.data[0], .125 * std::sqrt((1 - std::cos(angle)) * .5));
    Near(sink.data[1], .125 * std::sqrt((1 + std::cos(angle)) * .5));
  }
  allocation_probe::active = false;
  Require(allocation_probe::calls == 0 && audio.MixedFrames() == 1024 &&
              audio.ResourceReferences(1) == 1,
          "1024 bounded actual updates no C++ allocations");
  std::cout << "AUDIO_SPATIAL_SIGNAL basis=1 equal_power=1 distance=1 cones=1 doppler=1 "
               "coincidence=1 actual_pcm=1 replay1024=1 no_allocation=1\n";
}
void SpatialLimits() {
  SpatialListener listener;
  SpatialEmitter emitter;
  for (float value : {NAN, INFINITY, -INFINITY}) {
    auto bad = emitter;
    bad.position.x = value;
    Require(!ResolveSpatial(listener, bad), "nonfinite position");
    bad = emitter;
    bad.velocity.y = value;
    Require(!ResolveSpatial(listener, bad), "nonfinite velocity");
    bad = emitter;
    bad.forward.z = value;
    Require(!ResolveSpatial(listener, bad), "nonfinite direction");
    auto invalid = listener;
    invalid.speed_of_sound = value;
    Require(!ResolveSpatial(invalid, emitter), "nonfinite sound speed");
  }
  for (unsigned kind = 0; kind < 13; ++kind) {
    auto bad = emitter;
    switch (kind) {
    case 0:
      bad.position.x = 1.1e9F;
      break;
    case 1:
      bad.velocity.y = 10001;
      break;
    case 2:
      bad.forward = {};
      break;
    case 3:
      bad.forward = {1.1e6F, 0, 0};
      break;
    case 4:
      bad.reference_distance = .0009F;
      break;
    case 5:
      bad.reference_distance = 1.1e6F;
      break;
    case 6:
      bad.maximum_distance = bad.reference_distance;
      break;
    case 7:
      bad.maximum_distance = 1.1e9F;
      break;
    case 8:
      bad.rolloff = 16.1F;
      break;
    case 9:
      bad.cone_inner_degrees = -1;
      break;
    case 10:
      bad.cone_inner_degrees = 200;
      bad.cone_outer_degrees = 100;
      break;
    case 11:
      bad.cone_outer_gain = 1.01F;
      break;
    case 12:
      bad.doppler_factor = 8.01F;
      break;
    }
    Require(!ResolveSpatial(listener, bad), "bounded emitter refusal");
  }
  for (unsigned kind = 0; kind < 7; ++kind) {
    auto bad = listener;
    switch (kind) {
    case 0:
      bad.position.y = -1.1e9F;
      break;
    case 1:
      bad.velocity.z = -10001;
      break;
    case 2:
      bad.forward = {};
      break;
    case 3:
      bad.up = bad.forward;
      break;
    case 4:
      bad.up = {0, 1e-8F, 1};
      break;
    case 5:
      bad.speed_of_sound = .9F;
      break;
    case 6:
      bad.speed_of_sound = 10001;
      break;
    }
    Require(!ResolveSpatial(bad, emitter), "bounded/degenerate listener refusal");
  }
  listener.position = {-1e9F, -1e9F, -1e9F};
  listener.velocity = {10000, 10000, 10000};
  listener.forward = {0, 0, 1e6F};
  listener.up = {0, 1e6F, 0};
  listener.speed_of_sound = 10000;
  emitter.position = {1e9F, 1e9F, 1e9F};
  emitter.velocity = {-10000, -10000, -10000};
  emitter.forward = {1e6F, 0, 0};
  emitter.reference_distance = 1e6F;
  emitter.maximum_distance = 1e9F;
  emitter.rolloff = 16;
  emitter.doppler_factor = 8;
  auto maximum = Resolve(listener, emitter);
  Require(std::isfinite(maximum.distance) && maximum.rate == 4 && maximum.attenuation == 0,
          "maximum valid metadata finite saturation");
  listener = {};
  listener.speed_of_sound = 1;
  emitter = {};
  emitter.reference_distance = .001F;
  Require(ResolveSpatial(listener, emitter).has_value(), "minimum metadata boundaries");
  AudioPlayback audio(48000, 256);
  Sink sink;
  audio.SetOutput(Sink::Write, &sink);
  const std::array<float, 1> pcm{.001F};
  Require(audio.RegisterPcm(1, 48000, 1, pcm), "quota PCM");
  std::array<std::uint64_t, 256> voices{};
  emitter = {};
  emitter.position = {1, 0, 0};
  for (auto &v : voices) {
    auto voice = audio.Play({1, "Master", 1, false}, true);
    Require(voice.has_value(), "256 actual voice admission");
    v = *voice;
    Require(audio.SetSpatial(v, emitter), "256 spatial snapshots");
  }
  Require(!audio.Play({1, "Master", 1, false}, true) && audio.ActiveVoices() == 256,
          "voice quota unchanged");
  auto invalid = listener;
  invalid.up = invalid.forward;
  Require(!audio.SetListener(invalid) && audio.Listener().speed_of_sound == 343 &&
              audio.Spatial(voices[0])->pan == 1 && audio.Spatial(voices.back())->pan == 1 &&
              audio.MixedFrames() == 0,
          "all-voice invalid listener transactional");
  emitter.position.x = NAN;
  Require(!audio.SetSpatial(voices[0], emitter) && audio.Spatial(voices[0])->pan == 1 &&
              !audio.SetSpatial(0, SpatialEmitter{}) && !audio.ClearSpatial(UINT64_MAX) &&
              !audio.Spatial(0),
          "voice metadata/identity transaction");
  listener = {};
  listener.forward = {0, 0, -1};
  allocation_probe::calls = 0;
  allocation_probe::active = true;
  Require(audio.SetListener(listener) && audio.Pump(1), "all256 source listener publication");
  allocation_probe::active = false;
  Require(allocation_probe::calls == 0, "full listener update bounded storage");
  Near(sink.data[0], .256);
  Near(sink.data[1], 0);
  audio.StopAll();
  Require(audio.ActiveVoices() == 0 && !audio.Spatial(voices[0]) &&
              audio.ResourceReferences(1) == 0,
          "no orphan spatial references");
  std::cout << "AUDIO_SPATIAL_LIMITS finite=1 world_bounds=1 orientation=1 profiles=1 voices256=1 "
               "transactional=1 no_allocation=1\n";
}
void SpatialRuntime() {
  AudioPlayback audio;
  Sink sink;
  audio.SetOutput(Sink::Write, &sink);
  const std::array<float, 2> stereo{.8F, .2F};
  Require(audio.RegisterPcm(1, 48000, 2, stereo), "stereo source");
  auto voice = audio.Play({1, "Master", 1, false}, true);
  Require(voice && audio.Pump(1), "legacy stereo voice");
  Near(sink.data[0], .8);
  Near(sink.data[1], .2);
  SpatialEmitter emitter;
  emitter.position = {1, 0, 0};
  Require(audio.SetSpatial(*voice, emitter), "explicit spatial downmix");
  emitter.position = {-1, 0, 0}; // Caller edit is not retained.
  Require(audio.Pump(1), "owned emitter snapshot");
  Near(sink.data[0], 0);
  Near(sink.data[1], .5);
  SpatialListener listener;
  listener.forward = {0, 0, -1};
  Require(audio.SetListener(listener), "listener turn");
  listener.forward = {0, 0, 1};
  Require(audio.Pump(1), "owned listener snapshot");
  Near(sink.data[0], .5);
  Near(sink.data[1], 0);
  Require(audio.ClearSpatial(*voice) && !audio.Spatial(*voice) && audio.Pump(1),
          "clear restores original stereo");
  Near(sink.data[0], .8);
  Near(sink.data[1], .2);
  Require(audio.SetListener(SpatialListener{}), "default listener restore");
  emitter = {};
  emitter.position = {0, 0, 2};
  Require(audio.SetGain(*voice, .8F) && audio.SetBusGain("Master", .5F) &&
              audio.SetAttenuation(*voice, .4F) && audio.SetSpatial(*voice, emitter) &&
              audio.Pump(1),
          "event/manual/distance authority composition");
  Near(sink.data[0], .5 * .8 * .5 * .4 * .5 * std::sqrt(.5));
  presentation_v2::RoomAudioGraph rooms;
  Require(rooms.AddPortal(1, 2, .25F) && audio.SetRoomRoute(*voice, rooms, 1, 2) && audio.Pump(1),
          "existing room scalar sampled once");
  Near(sink.data[0], .5 * .8 * .5 * .25 * .5 * std::sqrt(.5));
  const std::array<DspNode, 1> dsp{DspGain{2}};
  Require(audio.SetDsp(dsp) && audio.Pump(1), "spatial coefficients before shared postmix DSP");
  Near(sink.data[0], .5 * .8 * .5 * .25 * .5 * std::sqrt(.5) * 2);
  audio.StopAll();
  audio.ClearDsp();
  Require(audio.SetBusGain("Master", 1), "reset event authority");
  const std::array<float, 8> pcm{.1F, .2F, .3F, .4F, .5F, .6F, .7F, .8F};
  Require(audio.RegisterPcm(2, 48000, 1, pcm), "actual Doppler PCM");
  voice = audio.Play({2, "Master", 1, false});
  Require(voice.has_value(), "pitched nonloop voice");
  emitter = {};
  emitter.position = {1, 0, 0};
  emitter.velocity = {-171.5F, 0, 0};
  Require(audio.SetSpatial(*voice, emitter) && audio.Pump(1),
          "source approach doubles cursor rate");
  Near(sink.data[1], .1);
  Require(audio.SetPaused(*voice, true) && audio.Pump(1), "spatial pause preserves cursor");
  Near(sink.data[1], 0);
  Require(audio.SetPaused(*voice, false), "resume spatial voice");
  sink.fail = true;
  const auto submitted = audio.SubmittedFrames(), mixed = audio.MixedFrames();
  Require(!audio.Pump(1) && audio.MixedFrames() == mixed + 1 &&
              audio.SubmittedFrames() == submitted && !audio.OutputAvailable(),
          "consumed failed spatial write");
  Near(sink.data[1], .3);
  sink.fail = false;
  audio.SetOutput(Sink::Write, &sink);
  Require(audio.Pump(1), "reopen spatial rate no replay");
  Near(sink.data[1], .5);
  Require(audio.Pump(1) && !audio.Playing(*voice) && !audio.Spatial(*voice) &&
              audio.ResourceReferences(2) == 0,
          "rate-adjusted natural completion cleans snapshots");
  Near(sink.data[1], .7);
  // Low-level render state follows the actual copied voice/cursor in reload transactions.
  GameplayAudio core;
  core.SetOutput(Sink::Write, &sink);
  Require(core.RegisterPcm(3, 48000, 1, pcm), "Core source");
  auto api = core.Api();
  NexoraAudioPlayDesc desc{3, NEXORA_AUDIO_BUS_SFX, 0, 1};
  std::uint64_t id{};
  Require(api.play(api.context, &desc, &id) == 0 && core.SetVoiceRender(id, {true, 0, 1, 2}),
          "Core render admitted");
  for (auto invalid : {GameplayAudio::VoiceRender{true, NAN, 1, 1},
                       {true, 1, 1, .2},
                       {true, 1, 1, 4.1},
                       {true, 1.01F, 1, 1}})
    Require(!core.SetVoiceRender(id, invalid), "Core bad render preserves coefficients/cursor");
  Require(!core.SetVoiceRender(0, {}), "Core invalid identity");
  auto branch = core.ForkForReload();
  Require(branch != nullptr, "fork render state");
  branch->SetOutput(Sink::Write, &sink);
  Require(branch->Pump(1), "branch retains pitch/pan");
  Near(sink.data[0], 0);
  Near(sink.data[1], .1);
  Require(core.SwapReloadMixer(*branch) && core.Pump(1), "swap retains rendered cursor");
  Near(sink.data[1], .3);
  Require(core.MixedFrames() == 1 && branch->MixedFrames() == 1,
          "output-owned mixed diagnostics unchanged");
  std::cout << "AUDIO_SPATIAL_RUNTIME stereo_fold=1 legacy=1 ownership=1 listener=1 buses_rooms=1 "
               "pre_dsp=1 "
               "pitch_cursor=1 pause=1 consumed_failure=1 no_replay=1 natural_cleanup=1 reload=1\n";
}
} // namespace audio_dsp_tests
