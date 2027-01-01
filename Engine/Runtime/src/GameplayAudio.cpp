#include "Nexora/Runtime/GameplayAudio.h"
#include "GameplayAudioQueue.h"
#include "GameplayAudioWire.h"
#include "Nexora/Foundation/CheckpointLimits.h"
#include "Nexora/Runtime/Wave.h"
#include "ReplayFingerprint.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#if defined(__linux__)
#include <dlfcn.h>
#elif defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <mmsystem.h>
#endif

namespace nexora::runtime {
namespace {
#if defined(_WIN32)
template <typename Function> Function LoadWaveFunction(HMODULE library, const char *name) {
  const auto address = GetProcAddress(library, name);
  static_assert(sizeof(Function) == sizeof(address));
  Function result{};
  std::memcpy(&result, &address, sizeof(result));
  return result;
}
#endif
constexpr std::uint32_t kMixerFormat = 0x3141584e; // NXA1
bool ValidGain(float gain) { return std::isfinite(gain) && gain >= 0 && gain <= 16; }
bool ValidUnit(float gain) { return std::isfinite(gain) && gain >= 0 && gain <= 1; }
bool ValidSend(const GameplayAudio::VoiceSend &send) {
  return ValidUnit(send.dry) && std::ranges::all_of(send.gains, ValidUnit);
}
bool ValidRender(const GameplayAudio::VoiceRender &render) {
  return ValidUnit(render.left) && ValidUnit(render.right) && std::isfinite(render.rate) &&
         render.rate >= .25 && render.rate <= 4;
}
} // namespace
struct GameplayAudio::Impl {
  struct Residency {
    std::uint64_t live{}, peak{};
    std::uint32_t generations{};
  };
  struct Sample {
    std::uint32_t rate{}, channels{};
    std::vector<float> pcm;
    mutable std::optional<std::uint64_t> fingerprint;
    std::uint64_t Fingerprint() const noexcept {
      if (!fingerprint) {
        detail::ReplayFingerprint hash;
        hash.Add(rate);
        hash.Add(channels);
        hash.Add(pcm.size());
        for (auto sample : pcm)
          hash.Scalar(sample);
        fingerprint = hash.value;
      }
      return *fingerprint;
    }
    std::shared_ptr<Residency> residency;
    Sample(std::uint32_t r, std::uint32_t c, std::vector<float> samples,
           std::shared_ptr<Residency> owner)
        : rate(r), channels(c), pcm(std::move(samples)), residency(std::move(owner)) {
      residency->live += pcm.size() * sizeof(float);
      residency->peak = std::max(residency->peak, residency->live);
      ++residency->generations;
    }
    ~Sample() {
      residency->live -= pcm.size() * sizeof(float);
      --residency->generations;
    }
  };
  struct Voice {
    std::uint64_t id{};
    std::shared_ptr<const Sample> sample;
    double cursor{};
    std::uint32_t bus{};
    bool loop{}, paused{};
    float gain{};
    VoiceRender render{};
    VoiceSend send{};
  };
  Limits limits;
  const std::thread::id thread{std::this_thread::get_id()};
  std::shared_ptr<const std::uint8_t> reload_owner{
      std::make_shared<const std::uint8_t>(std::uint8_t{})};
  std::shared_ptr<Residency> residency{std::make_shared<Residency>()};
  std::uint64_t active_bytes{};
  int registration_result{-1};
  bool Admit(std::uint64_t asset, std::uint64_t bytes) {
    const auto old = assets.find(asset);
    const auto previous = old == assets.end() ? 0 : old->second->pcm.size() * sizeof(float);
    if ((old == assets.end() && assets.size() >= limits.assets) ||
        bytes > limits.active_bytes - (active_bytes - previous) ||
        bytes > limits.live_bytes - residency->live) {
      registration_result = -3;
      return false;
    }
    return true;
  }
  bool Publish(std::uint64_t asset, std::uint32_t sample_rate, std::uint32_t channels,
               std::vector<float> samples) {
    const auto old = assets.find(asset);
    const auto previous = old == assets.end() ? 0 : old->second->pcm.size() * sizeof(float);
    const auto bytes = samples.size() * sizeof(float);
    auto sample = std::make_shared<Sample>(sample_rate, channels, std::move(samples), residency);
    assets.insert_or_assign(asset, std::move(sample));
    active_bytes = active_bytes - previous + bytes;
    registration_result = 0;
    return true;
  }
  bool RemoveAsset(std::uint64_t asset) {
    const auto old = assets.find(asset);
    if (old == assets.end())
      return false;
    active_bytes -= old->second->pcm.size() * sizeof(float);
    assets.erase(old);
    return true;
  }
  static std::int32_t Usage(void *context, NexoraAudioUsageV1 *out) {
    if (!context || !out)
      return -1;
    auto &self = *static_cast<Impl *>(context);
    if (std::this_thread::get_id() != self.thread)
      return -3;
    if (out->struct_size < sizeof(*out))
      return -2;
    const auto voices = std::count_if(self.voices.begin(), self.voices.end(),
                                      [](const auto &v) { return v.id != 0; });
    *out = {sizeof(*out),
            static_cast<std::uint32_t>(self.assets.size()),
            static_cast<std::uint32_t>(voices),
            self.residency->generations - static_cast<std::uint32_t>(self.assets.size()),
            self.active_bytes,
            self.residency->live - self.active_bytes,
            self.residency->peak,
            self.limits.active_bytes,
            self.limits.live_bytes,
            self.limits.assets,
            0};
    return 0;
  }
  GameplayAudio *owner;
  std::uint32_t rate;
  std::vector<Voice> voices;
  std::uint64_t next_id{1}, mixed_frames{};
  std::unordered_map<std::uint64_t, std::shared_ptr<const Sample>> assets;
  std::array<float, 4> gains{1, 1, 1, 1};
  std::array<float, 8192> mix{};
  std::array<std::array<float, 8192>, MaximumAuxiliaryBuses> sends{};
  AuxiliaryProcessor auxiliary_processor{};
  void *auxiliary_context{};
  Processor processor{};
  void *processor_context{};
  Sink sink{};
  void *sink_context{};
  bool staged_output_available{};
#if defined(__linux__)
  void *library{}, *device{};
  using Open = int (*)(void **, const char *, int, int, void *);
  void *config{}, *config_update{};
  using UpdateConfig = int (*)(void **, void **, const char *);
  using FreeConfig = int (*)(void *);
  FreeConfig delete_config{}, free_update{};
  using Params = int (*)(void *, int, int, unsigned, unsigned, int, unsigned);
  using Write = long (*)(void *, const void *, unsigned long);
  using Recover = int (*)(void *, int, int);
  using Close = int (*)(void *);
  Write write{};
  Recover recover{};
  Close close{};
#elif defined(_WIN32)
  HMODULE library{};
  HWAVEOUT device{};
  HANDLE completed{};
  detail::GameplayAudioQueue queue;
  std::array<WAVEHDR, detail::GameplayAudioQueue::Slots> headers{};
  std::array<bool, detail::GameplayAudioQueue::Slots> prepared{};
  decltype(&waveOutOpen) open{};
  decltype(&waveOutPrepareHeader) prepare{};
  decltype(&waveOutWrite) write{};
  decltype(&waveOutReset) reset{};
  decltype(&waveOutUnprepareHeader) unprepare{};
  decltype(&waveOutClose) close{};
#endif
  Impl(GameplayAudio *host, std::uint32_t output_rate, std::uint32_t maximum, Limits budget)
      : limits(budget), owner(host), rate(output_rate), voices(maximum) {
    if (!limits.assets || limits.assets > 4096 || !limits.active_bytes ||
        limits.active_bytes > 1024ULL * 1024 * 1024 || limits.live_bytes < limits.active_bytes ||
        limits.live_bytes > 2ULL * 1024 * 1024 * 1024)
      throw std::invalid_argument("invalid PCM residency limits");
  }
  Voice *Find(std::uint64_t id) {
    if (!id)
      return nullptr;
    for (auto &v : voices)
      if (v.id == id)
        return &v;
    return nullptr;
  }
  static std::int32_t Play(void *ctx, const NexoraAudioPlayDesc *d, std::uint64_t *out) {
    if (!ctx || !d || !out || !d->asset || d->bus < 1 || d->bus > 2 || d->loop > 1 ||
        !ValidGain(d->gain))
      return -1;
    return PlayInternal(*static_cast<Impl *>(ctx), d, out);
  }
  static std::int32_t PlayVoice(void *ctx, std::uint64_t asset, float gain, std::uint64_t *out) {
    if (!ctx || !asset || !out || !ValidGain(gain))
      return -1;
    if (std::this_thread::get_id() != static_cast<Impl *>(ctx)->thread)
      return -3;
    const NexoraAudioPlayDesc desc{asset, 3, 0, gain};
    return PlayInternal(*static_cast<Impl *>(ctx), &desc, out);
  }
  static std::int32_t VoiceBus(void *ctx, float gain) {
    if (!ctx || !ValidGain(gain))
      return -1;
    if (std::this_thread::get_id() != static_cast<Impl *>(ctx)->thread)
      return -3;
    static_cast<Impl *>(ctx)->gains[3] = gain;
    return 0;
  }
  static std::int32_t PlayInternal(Impl &self, const NexoraAudioPlayDesc *d, std::uint64_t *out) {
    if (!self.sink && !self.staged_output_available)
      return -2;
    auto sample = self.assets.find(d->asset);
    if (sample == self.assets.end() || self.next_id == std::numeric_limits<std::uint64_t>::max())
      return -3;
    for (auto &v : self.voices)
      if (!v.id) {
        v = {self.next_id++, sample->second, 0, d->bus, d->loop != 0, false, d->gain};
        *out = v.id;
        return 0;
      }
    return -3;
  }
  static std::int32_t Stop(void *ctx, std::uint64_t id) {
    if (!ctx || !id)
      return -1;
    auto *v = static_cast<Impl *>(ctx)->Find(id);
    if (!v)
      return -3;
    *v = {};
    return 0;
  }
  static std::int32_t Pause(void *ctx, std::uint64_t id, std::uint32_t paused) {
    if (!ctx || !id || paused > 1)
      return -1;
    auto *v = static_cast<Impl *>(ctx)->Find(id);
    if (!v)
      return -3;
    v->paused = paused != 0;
    return 0;
  }
  static std::int32_t Gain(void *ctx, std::uint64_t id, float gain) {
    if (!ctx || !id || !ValidGain(gain))
      return -1;
    auto *v = static_cast<Impl *>(ctx)->Find(id);
    if (!v)
      return -3;
    v->gain = gain;
    return 0;
  }
  static std::int32_t Bus(void *ctx, std::uint32_t bus, float gain) {
    if (!ctx || bus > 2 || !ValidGain(gain))
      return -1;
    static_cast<Impl *>(ctx)->gains[bus] = gain;
    return 0;
  }
  static std::int32_t Playing(void *ctx, std::uint64_t id, std::uint32_t *out) {
    if (!ctx || !id || !out)
      return -1;
    *out = static_cast<Impl *>(ctx)->Find(id) ? 1u : 0u;
    return 0;
  }
  static std::int32_t Available(void *ctx, std::uint32_t *out) {
    if (!ctx || !out)
      return -1;
    const auto &self = *static_cast<Impl *>(ctx);
    *out = self.sink || self.staged_output_available ? 1u : 0u;
    return 0;
  }
  static std::int32_t Register(void *ctx, std::uint64_t asset, const void *bytes,
                               std::uint32_t size) {
    if (!ctx || !asset || !bytes || !size || size > 64u * 1024u * 1024u)
      return -1;
    try {
      return static_cast<Impl *>(ctx)->owner->RegisterWave(
                 asset, {static_cast<const std::byte *>(bytes), size})
                 ? 0
                 : static_cast<Impl *>(ctx)->registration_result;
    } catch (...) {
      return -3;
    }
  }
  static std::int32_t Remove(void *ctx, std::uint64_t asset) {
    if (!ctx || !asset)
      return -1;
    return static_cast<Impl *>(ctx)->RemoveAsset(asset) ? 0 : -3;
  }
  static std::int32_t StopAll(void *ctx) {
    if (!ctx)
      return -1;
    for (auto &v : static_cast<Impl *>(ctx)->voices)
      v = {};
    return 0;
  }
};
GameplayAudio::GameplayAudio(std::uint32_t rate, std::uint32_t maximum)
    : GameplayAudio(rate, maximum, Limits{}) {}
GameplayAudio::GameplayAudio(std::uint32_t rate, std::uint32_t maximum, Limits limits)
    : impl_(std::make_unique<Impl>(this, rate >= 8000 && rate <= 192000 ? rate : 48000,
                                   std::min(maximum, 4096u), limits)) {}
GameplayAudio::~GameplayAudio() { CloseOutput(); }
std::unique_ptr<GameplayAudio> GameplayAudio::ForkForReload() const {
  const auto &source = *impl_;
  if (source.thread != std::this_thread::get_id())
    return {};
  auto branch = std::make_unique<GameplayAudio>(
      source.rate, static_cast<std::uint32_t>(source.voices.size()), source.limits);
  auto &target = *branch->impl_;
  target.reload_owner = source.reload_owner;
  std::unordered_map<const Impl::Sample *, std::shared_ptr<const Impl::Sample>> copies;
  const auto copy_sample = [&](const std::shared_ptr<const Impl::Sample> &sample) {
    if (!sample)
      return std::shared_ptr<const Impl::Sample>{};
    const auto found = copies.find(sample.get());
    if (found != copies.end())
      return found->second;
    std::shared_ptr<const Impl::Sample> copy = std::make_shared<Impl::Sample>(
        sample->rate, sample->channels, sample->pcm, target.residency);
    copies.emplace(sample.get(), copy);
    return copy;
  };
  // PCM is deliberately copied per unique generation. Sharing Sample::residency would let
  // candidate registration/destruction alter the live owner's diagnostic state before commit.
  for (const auto &[asset, sample] : source.assets)
    target.assets.emplace(asset, copy_sample(sample));
  target.voices = source.voices;
  for (auto &voice : target.voices)
    voice.sample = copy_sample(voice.sample);
  target.active_bytes = source.active_bytes;
  target.registration_result = source.registration_result;
  target.next_id = source.next_id;
  target.gains = source.gains;
  target.residency->peak = std::max(target.residency->peak, source.residency->peak);
  target.staged_output_available = source.sink || source.staged_output_available;
  return branch;
}
bool GameplayAudio::SwapReloadMixer(GameplayAudio &branch) noexcept {
  auto &live = *impl_;
  auto &other = *branch.impl_;
  if (live.thread != std::this_thread::get_id() || other.thread != std::this_thread::get_id() ||
      live.reload_owner != other.reload_owner || live.rate != other.rate ||
      live.voices.size() != other.voices.size() || live.limits.assets != other.limits.assets ||
      live.limits.active_bytes != other.limits.active_bytes ||
      live.limits.live_bytes != other.limits.live_bytes)
    return false;
  live.voices.swap(other.voices);
  live.assets.swap(other.assets);
  live.residency.swap(other.residency);
  std::swap(live.active_bytes, other.active_bytes);
  std::swap(live.registration_result, other.registration_result);
  std::swap(live.next_id, other.next_id);
  live.gains.swap(other.gains);
  return true;
}
bool GameplayAudio::RegisterPcm(std::uint64_t asset, std::uint32_t rate, std::uint32_t channels,
                                std::span<const float> samples) {
  impl_->registration_result = -1;
  if (!asset || rate < 8000 || rate > 192000 || (channels != 1 && channels != 2) ||
      samples.empty() || samples.size() % channels)
    return false;
  if (!std::all_of(samples.begin(), samples.end(),
                   [](float f) { return std::isfinite(f) && f >= -1 && f <= 1; }))
    return false;
  if (!impl_->Admit(asset, samples.size_bytes()))
    return false;
  return impl_->Publish(asset, rate, channels, std::vector<float>(samples.begin(), samples.end()));
}
bool GameplayAudio::RegisterWave(std::uint64_t asset, std::span<const std::byte> bytes) {
  impl_->registration_result = -1;
  if (!asset)
    return false;
  const auto view = audio::InspectWave(bytes);
  if (!view || !impl_->Admit(asset, view->DecodedBytes()))
    return false;
  auto samples = view->CopySamples();
  return samples &&
         impl_->Publish(asset, view->SampleRate(), view->Channels(), std::move(*samples));
}

bool GameplayAudio::RemoveAsset(std::uint64_t asset) { return impl_->RemoveAsset(asset); }
void GameplayAudio::SetProcessor(Processor processor, void *context) noexcept {
  impl_->processor = processor;
  impl_->processor_context = context;
}
void GameplayAudio::SetOutput(Sink sink, void *context) {
  CloseOutput();
  impl_->sink = sink;
  impl_->sink_context = context;
}
void GameplayAudio::CloseOutput() {
  impl_->sink = nullptr;
  impl_->sink_context = nullptr;
  impl_->staged_output_available = false;
#if defined(__linux__)
  if (impl_->device && impl_->close)
    impl_->close(impl_->device);
  impl_->device = nullptr;
  if (impl_->config)
    impl_->delete_config(impl_->config);
  impl_->config = nullptr;
  if (impl_->config_update)
    impl_->free_update(impl_->config_update);
  impl_->config_update = nullptr;
  if (impl_->library)
    dlclose(impl_->library);
  impl_->library = nullptr;
#elif defined(_WIN32)
  auto &s = *impl_;
  if (s.device) {
    // Reset returns pending buffers before the header/storage/event can expire.
    (void)s.reset(s.device);
    for (std::size_t i = 0; i < s.headers.size(); ++i)
      if (s.prepared[i])
        (void)s.unprepare(s.device, &s.headers[i], sizeof(WAVEHDR));
    (void)s.close(s.device);
  }
  s.device = nullptr;
  s.prepared = {};
  s.headers = {};
  s.queue.Reset();
  if (s.completed)
    CloseHandle(s.completed);
  s.completed = nullptr;
  if (s.library)
    FreeLibrary(s.library);
  s.library = nullptr;
#endif
}
bool GameplayAudio::OpenDefaultOutput(std::string &error) {
  CloseOutput();
#if defined(__linux__)
  auto &s = *impl_;
  s.library = dlopen("libasound.so.2", RTLD_NOW | RTLD_LOCAL);
  if (!s.library) {
    error = "ALSA library unavailable";
    return false;
  }
  auto open = reinterpret_cast<Impl::Open>(dlsym(s.library, "snd_pcm_open_lconf"));
  auto params = reinterpret_cast<Impl::Params>(dlsym(s.library, "snd_pcm_set_params"));
  s.write = reinterpret_cast<Impl::Write>(dlsym(s.library, "snd_pcm_writei"));
  s.recover = reinterpret_cast<Impl::Recover>(dlsym(s.library, "snd_pcm_recover"));
  s.close = reinterpret_cast<Impl::Close>(dlsym(s.library, "snd_pcm_close"));
  auto update_config =
      reinterpret_cast<Impl::UpdateConfig>(dlsym(s.library, "snd_config_update_r"));
  s.delete_config = reinterpret_cast<Impl::FreeConfig>(dlsym(s.library, "snd_config_delete"));
  s.free_update = reinterpret_cast<Impl::FreeConfig>(dlsym(s.library, "snd_config_update_free"));
  // Use an owner-local root and file-update record. snd_pcm_open instead populates
  // ALSA's global cache, which outlives PCM close and can leak when we dlclose.
  // Never free that global cache: unrelated ALSA clients may still own it.
  if (!open || !params || !s.write || !s.recover || !s.close || !update_config ||
      !s.delete_config || !s.free_update ||
      update_config(&s.config, &s.config_update, nullptr) < 0 || !s.config ||
      open(&s.device, "default", 0, 0, s.config) < 0) {
    error = "ALSA default output unavailable";
    CloseOutput();
    return false;
  }
  // ALSA stable enum values: FLOAT_LE=14, RW_INTERLEAVED=3.
  if (params(s.device, 14, 3, 2, s.rate, 1, 50000) < 0) {
    error = "ALSA stereo float output unsupported";
    CloseOutput();
    return false;
  }
  s.sink_context = &s;
  s.sink = [](void *ctx, const float *pcm, std::uint32_t frames, std::uint32_t) {
    auto &self = *static_cast<Impl *>(ctx);
    std::uint32_t sent = 0;
    unsigned recoveries = 0;
    while (sent < frames) {
      const auto count = self.write(self.device, pcm + sent * 2, frames - sent);
      if (count < 0) {
        if (++recoveries > 2 || self.recover(self.device, static_cast<int>(count), 1) < 0)
          return false;
      } else if (!count || static_cast<unsigned long>(count) > frames - sent)
        return false;
      else
        sent += static_cast<std::uint32_t>(count);
    }
    return true;
  };
  error.clear();
  return true;
#elif defined(_WIN32)
  auto &s = *impl_;
  // Load only the OS copy; never search the working directory for a device DLL.
  s.library = LoadLibraryExW(L"winmm.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
  if (!s.library) {
    error = "Windows wave output library unavailable";
    return false;
  }
  s.open = LoadWaveFunction<decltype(s.open)>(s.library, "waveOutOpen");
  s.prepare = LoadWaveFunction<decltype(s.prepare)>(s.library, "waveOutPrepareHeader");
  s.write = LoadWaveFunction<decltype(s.write)>(s.library, "waveOutWrite");
  s.reset = LoadWaveFunction<decltype(s.reset)>(s.library, "waveOutReset");
  s.unprepare = LoadWaveFunction<decltype(s.unprepare)>(s.library, "waveOutUnprepareHeader");
  s.close = LoadWaveFunction<decltype(s.close)>(s.library, "waveOutClose");
  if (!s.open || !s.prepare || !s.write || !s.reset || !s.unprepare || !s.close) {
    error = "Windows wave output entry points unavailable";
    CloseOutput();
    return false;
  }
  s.completed = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  if (!s.completed) {
    error = "Windows wave output event unavailable";
    CloseOutput();
    return false;
  }
  WAVEFORMATEX format{};
  format.wFormatTag = WAVE_FORMAT_PCM;
  format.nChannels = 2;
  format.nSamplesPerSec = s.rate;
  format.wBitsPerSample = 16;
  format.nBlockAlign = 4;
  format.nAvgBytesPerSec = s.rate * format.nBlockAlign;
  const auto opened = s.open(&s.device, WAVE_MAPPER, &format,
                             reinterpret_cast<DWORD_PTR>(s.completed), 0, CALLBACK_EVENT);
  if (opened != MMSYSERR_NOERROR) {
    // No usable handle is owned after an unsuccessful open.
    s.device = nullptr;
    error = "Windows default stereo PCM output unavailable: " + std::to_string(opened);
    CloseOutput();
    return false;
  }
  for (std::size_t i = 0; i < s.headers.size(); ++i) {
    auto &header = s.headers[i];
    const auto buffer = s.queue.Buffer(i);
    header.lpData = reinterpret_cast<LPSTR>(buffer.data());
    header.dwBufferLength = static_cast<DWORD>(buffer.size_bytes());
    const auto prepared = s.prepare(s.device, &header, sizeof(header));
    if (prepared != MMSYSERR_NOERROR) {
      error = "Windows wave output buffer preparation failed: " + std::to_string(prepared);
      CloseOutput();
      return false;
    }
    s.prepared[i] = true;
  }
  s.sink_context = &s;
  s.sink = [](void *ctx, const float *pcm, std::uint32_t frames, std::uint32_t) {
    auto &self = *static_cast<Impl *>(ctx);
    const detail::GameplayAudioQueue::Driver driver{
        &self,
        [](void *p, std::size_t slot) {
          return (static_cast<Impl *>(p)->headers[slot].dwFlags & WHDR_INQUEUE) != 0;
        },
        [](void *p, std::size_t slot, std::uint32_t count) {
          auto &output = *static_cast<Impl *>(p);
          auto &header = output.headers[slot];
          // Prepared capacity is fixed; each submitted block may be shortened.
          header.dwBufferLength = count * 4;
          return output.write(output.device, &header, sizeof(header)) == MMSYSERR_NOERROR;
        },
        [](void *p, std::uint32_t milliseconds) {
          return WaitForSingleObject(static_cast<Impl *>(p)->completed, milliseconds) ==
                 WAIT_OBJECT_0;
        }};
    return self.queue.Write({pcm, frames * 2}, frames, driver);
  };
  error.clear();
  return true;
#else
  error = "No built-in audio output backend on this platform; supply a host sink";
  return false;
#endif
}
void GameplayAudio::SetAuxiliaryProcessor(AuxiliaryProcessor processor, void *context) noexcept {
  impl_->auxiliary_processor = processor;
  impl_->auxiliary_context = context;
}
bool GameplayAudio::SetVoiceSend(std::uint64_t voice, VoiceSend send) noexcept {
  auto &s = *impl_;
  if (s.thread != std::this_thread::get_id() || !ValidSend(send))
    return false;
  auto *v = s.Find(voice);
  if (!v)
    return false;
  v->send = send;
  return true;
}
std::optional<GameplayAudio::VoiceSend>
GameplayAudio::VoiceSends(std::uint64_t voice) const noexcept {
  const auto &s = *impl_;
  if (s.thread != std::this_thread::get_id() || !voice)
    return {};
  const auto found = std::ranges::find(s.voices, voice, &Impl::Voice::id);
  return found == s.voices.end() ? std::nullopt : std::optional{found->send};
}
bool GameplayAudio::SetVoiceRender(std::uint64_t voice, VoiceRender render) noexcept {
  auto &s = *impl_;
  if (s.thread != std::this_thread::get_id() || !ValidRender(render))
    return false;
  auto *v = s.Find(voice);
  if (!v)
    return false;
  v->render = render;
  return true;
}
std::optional<double> GameplayAudio::VoiceCursor(std::uint64_t voice) const noexcept {
  const auto &s = *impl_;
  if (!voice || s.thread != std::this_thread::get_id())
    return {};
  auto v = std::ranges::find(s.voices, voice, &Impl::Voice::id);
  if (v == s.voices.end())
    return {};
  auto count = v->sample->pcm.size() / v->sample->channels;
  return v->loop ? std::fmod(v->cursor, static_cast<double>(count)) : v->cursor;
}

std::optional<std::uint64_t> GameplayAudio::ReplayFingerprint() const {
  const auto &s = *impl_;
  if (s.thread != std::this_thread::get_id())
    return {};
  detail::ReplayFingerprint hash;
  hash.Add(s.rate);
  hash.Add(s.next_id);
  for (auto gain : s.gains)
    hash.Scalar(gain);
  // Assign ordinals by sorted asset ID and then voice slot. Distinguish a retained
  // old generation even if a replacement has identical samples.
  std::unordered_map<const Impl::Sample *, std::size_t> generations;
  const auto addSample = [&](const auto &sample) {
    auto [it, inserted] = generations.try_emplace(sample.get(), generations.size());
    hash.Add(it->second);
    if (inserted)
      hash.Add(sample->Fingerprint());
  };
  std::vector<std::uint64_t> assets;
  assets.reserve(s.assets.size());
  for (auto &entry : s.assets)
    assets.push_back(entry.first);
  std::ranges::sort(assets);
  hash.Add(assets.size());
  for (auto id : assets) {
    hash.Add(id);
    addSample(s.assets.at(id));
  }
  hash.Add(s.voices.size());
  for (const auto &v : s.voices) {
    hash.Add(v.id);
    if (!v.id)
      continue;
    addSample(v.sample);
    hash.Scalar(v.cursor);
    hash.Add(v.bus);
    hash.Add(v.loop);
    hash.Add(v.paused);
    hash.Scalar(v.gain);
    hash.Add(v.render.downmix);
    hash.Scalar(v.render.left);
    hash.Scalar(v.render.right);
    hash.Scalar(v.render.rate);
    hash.Scalar(v.send.dry);
    for (auto gain : v.send.gains)
      hash.Scalar(gain);
  }
  return hash.value;
}

std::optional<std::vector<std::byte>> GameplayAudio::Checkpoint() const try {
  const auto &s = *impl_;
  if (s.thread != std::this_thread::get_id())
    return {};
  const auto count = s.residency->generations;
  const auto overhead = 64 + 20 * std::size_t(count) + 72 * s.voices.size();
  if (overhead > foundation::kCheckpointMixerBytes ||
      s.residency->live > foundation::kCheckpointMixerBytes - overhead)
    return {};
  audio::detail::Writer out;
  out.bytes.reserve(static_cast<std::size_t>(s.residency->live) + overhead);
  out.Put(kMixerFormat);
  out.Put(s.rate);
  out.Put(static_cast<std::uint32_t>(s.voices.size()));
  out.Put(count);
  out.Put(s.next_id);
  out.Put(s.mixed_frames);
  out.Put(s.residency->peak);
  for (auto gain : s.gains)
    out.Put(gain);
  std::vector<std::uint64_t> assets;
  for (const auto &[asset, sample] : s.assets)
    assets.push_back(asset);
  std::ranges::sort(assets);
  std::unordered_map<const Impl::Sample *, std::uint32_t> indices;
  auto generation = [&](std::uint64_t asset, const Impl::Sample *sample) {
    if (!indices.emplace(sample, static_cast<std::uint32_t>(indices.size())).second)
      return;
    out.Put(asset);
    out.Put(sample->rate);
    out.Put(sample->channels);
    out.Put(static_cast<std::uint32_t>(sample->pcm.size()));
    out.Pcm(sample->pcm);
  };
  for (auto asset : assets)
    generation(asset, s.assets.at(asset).get());
  for (const auto &voice : s.voices)
    if (voice.id)
      generation(0, voice.sample.get());
  if (indices.size() != count)
    return {};
  for (const auto &v : s.voices) {
    out.Put(v.id);
    if (!v.id)
      continue;
    out.Put(indices.at(v.sample.get()));
    out.Put(v.cursor);
    out.Put(v.bus);
    const std::uint32_t flags = (v.loop ? 1u : 0u) | (v.paused ? 2u : 0u) |
                                (v.render.downmix ? 4u : 0u);
    out.Put(flags);
    out.Put(v.gain);
    out.Put(v.render.left);
    out.Put(v.render.right);
    out.Put(v.render.rate);
    out.Put(v.send.dry);
    for (auto gain : v.send.gains)
      out.Put(gain);
  }
  if (out.bytes.size() > foundation::kCheckpointMixerBytes)
    return {};
  return std::move(out.bytes);
} catch (...) {
  return {};
}

bool GameplayAudio::RestoreCheckpoint(std::span<const std::byte> bytes) try {
  auto &live = *impl_;
  if (live.thread != std::this_thread::get_id() || bytes.size() > foundation::kCheckpointMixerBytes)
    return false;
  audio::detail::Reader in{bytes};
  std::uint32_t magic{}, rate{}, capacity{}, count{};
  if (!in.Get(magic) || magic != kMixerFormat || !in.Get(rate) || rate != live.rate ||
      !in.Get(capacity) || capacity != live.voices.size() || !in.Get(count) ||
      count > live.limits.assets + capacity)
    return false;
  GameplayAudio candidate(rate, capacity, live.limits);
  auto &s = *candidate.impl_;
  s.reload_owner = live.reload_owner;
  std::uint64_t peak{};
  if (!in.Get(s.next_id) || !s.next_id || !in.Get(s.mixed_frames) || !in.Get(peak) ||
      peak > s.limits.live_bytes)
    return false;
  for (auto &gain : s.gains)
    if (!in.Get(gain) || !ValidGain(gain))
      return false;
  std::vector<std::shared_ptr<const Impl::Sample>> generations;
  generations.reserve(count);
  for (std::uint32_t i = 0; i < count; ++i) {
    std::uint64_t asset{};
    std::uint32_t sampleRate{}, channels{}, samples{};
    if (!in.Get(asset) || !in.Get(sampleRate) || sampleRate < 8000 || sampleRate > 192000 ||
        !in.Get(channels) || (channels != 1 && channels != 2) || !in.Get(samples) || !samples ||
        samples % channels || samples > (s.limits.live_bytes - s.residency->live) / sizeof(float))
      return false;
    const auto size = std::uint64_t(samples) * sizeof(float);
    if (asset && (s.assets.contains(asset) || !s.Admit(asset, size)))
      return false;
    std::vector<float> pcm;
    if (!in.Pcm(pcm, samples) ||
        !std::ranges::all_of(pcm, [](float v) { return std::isfinite(v) && std::abs(v) <= 1; }))
      return false;
    generations.push_back(
        std::make_shared<Impl::Sample>(sampleRate, channels, std::move(pcm), s.residency));
    if (asset) {
      s.assets.emplace(asset, generations.back());
      s.active_bytes += size;
    }
  }
  if (peak < s.residency->live)
    return false;
  s.residency->peak = peak;
  std::unordered_set<std::uint64_t> ids;
  for (auto &v : s.voices) {
    if (!in.Get(v.id))
      return false;
    if (!v.id)
      continue;
    std::uint32_t index{}, flags{};
    if ((!live.sink && !live.staged_output_available) || v.id >= s.next_id ||
        !ids.insert(v.id).second || !in.Get(index) || index >= count || !in.Get(v.cursor) ||
        !std::isfinite(v.cursor) || v.cursor < 0 || !in.Get(v.bus) || v.bus < 1 || v.bus > 3 ||
        !in.Get(flags) || flags > 7 || !in.Get(v.gain) || !ValidGain(v.gain) ||
        !in.Get(v.render.left) || !in.Get(v.render.right) || !in.Get(v.render.rate) ||
        !in.Get(v.send.dry))
      return false;
    v.loop = (flags & 1u) != 0;
    v.paused = (flags & 2u) != 0;
    v.render.downmix = (flags & 4u) != 0;
    v.sample = generations[index];
    for (auto &gain : v.send.gains)
      if (!in.Get(gain))
        return false;
    const auto frames = static_cast<double>(v.sample->pcm.size() / v.sample->channels);
    // A loop wraps before the next mixed frame. Keep the raw cursor, including
    // up to one source step from the previous render coefficients.
    if ((v.loop ? v.cursor > frames + 4.0 * v.sample->rate / rate : v.cursor >= frames) ||
        (v.bus == 3 && v.loop) || !ValidRender(v.render) || !ValidSend(v.send))
      return false;
  }
  // Every decoded generation must belong to a registration or a playing slot.
  if (!in.bytes.empty() ||
      std::ranges::any_of(generations,
                          [](const auto &sample) { return sample.use_count() == 1; }) ||
      !SwapReloadMixer(candidate))
    return false;
  live.mixed_frames = s.mixed_frames;
  return true;
} catch (...) {
  return false;
}

std::optional<GameplayAudio::Playback> GameplayAudio::CapturePlayback() const {
  const auto &s = *impl_;
  if (s.thread != std::this_thread::get_id())
    return {};
  Playback state{s.next_id, s.rate, {}, s.gains};
  for (std::uint32_t i = 0; i < s.voices.size(); ++i) {
    const auto &v = s.voices[i];
    if (!v.id)
      continue;
    if (v.bus > 2 || v.render.downmix || v.render.rate != 1 || v.render.left != 1 ||
        v.render.right != 1 || v.send.dry != 1 || v.send.gains != VoiceSend{}.gains)
      return {};
    auto asset =
        std::ranges::find_if(s.assets, [&](auto &entry) { return entry.second == v.sample; });
    if (asset == s.assets.end())
      return {};
    state.voices.push_back(
        {v.id, asset->first, i, v.bus, v.loop, v.paused, v.gain, *VoiceCursor(v.id)});
  }
  return state;
}

bool GameplayAudio::RestorePlayback(const Playback &state) {
  auto &s = *impl_;
  if (s.thread != std::this_thread::get_id() || s.next_id != 1 || s.mixed_frames ||
      (state.gains && !std::ranges::all_of(*state.gains, ValidGain)) || state.rate != s.rate ||
      !state.next_id || state.voices.size() > s.voices.size() || (!state.voices.empty() && !s.sink))
    return false;
  std::vector<Impl::Voice> slots(s.voices.size());
  std::vector<std::uint64_t> ids;
  for (const auto &v : state.voices) {
    auto it = s.assets.find(v.asset);
    if (!v.id || v.id >= state.next_id || v.slot >= slots.size() || slots[v.slot].id || v.bus < 1 ||
        v.bus > 2 || !ValidGain(v.gain) || it == s.assets.end() || !std::isfinite(v.cursor) ||
        v.cursor < 0 ||
        v.cursor >= static_cast<double>(it->second->pcm.size() / it->second->channels))
      return false;
    ids.push_back(v.id);
    slots[v.slot] = {v.id, it->second, v.cursor, v.bus, v.loop, v.paused, v.gain};
  }
  std::ranges::sort(ids);
  if (std::ranges::adjacent_find(ids) != ids.end())
    return false;
  s.voices.swap(slots);
  if (state.gains)
    s.gains = *state.gains;
  s.next_id = state.next_id;
  return true;
}

bool GameplayAudio::Pump(std::uint32_t frames) {
  auto &s = *impl_;
  if (!s.sink || !frames || frames > 4096 || frames > UINT64_MAX - s.mixed_frames)
    return false;
  std::fill_n(s.mix.begin(), frames * 2, 0.f);
  if (s.auxiliary_processor)
    for (auto &send : s.sends)
      std::fill_n(send.begin(), frames * 2, 0.F);
  for (auto &v : s.voices) {
    if (!v.id || v.paused)
      continue;
    const auto &sample = *v.sample;
    const auto count = sample.pcm.size() / sample.channels;
    const double step = static_cast<double>(sample.rate) / s.rate * v.render.rate;
    const float gain = v.gain * s.gains[0] * s.gains[v.bus];
    for (std::uint32_t frame = 0; frame < frames; ++frame) {
      if (v.cursor >= static_cast<double>(count)) {
        if (!v.loop)
          break;
        v.cursor = std::fmod(v.cursor, static_cast<double>(count));
      }
      const auto index = static_cast<std::size_t>(v.cursor);
      std::array<float, 2> rendered{};
      if (v.render.downmix) {
        const float mono =
            sample.channels == 1
                ? sample.pcm[index]
                : static_cast<float>((double(sample.pcm[index * 2]) + sample.pcm[index * 2 + 1]) *
                                     .5);
        rendered = {mono * gain * v.render.left, mono * gain * v.render.right};
      } else {
        for (std::size_t channel = 0; channel < 2; ++channel)
          rendered[channel] =
              sample.pcm[index * sample.channels + (sample.channels == 1 ? 0 : channel)] * gain *
              (channel == 0 ? v.render.left : v.render.right);
      }
      for (std::size_t channel = 0; channel < 2; ++channel) {
        const auto at = frame * 2 + channel;
        s.mix[at] += rendered[channel] * v.send.dry;
        if (s.auxiliary_processor)
          for (std::size_t bus = 0; bus < MaximumAuxiliaryBuses; ++bus)
            if (v.send.gains[bus] != 0)
              s.sends[bus][at] += rendered[channel] * v.send.gains[bus];
      }
      v.cursor += step;
    }
    if (!v.loop && v.cursor >= static_cast<double>(count))
      v = {};
  }
  s.mixed_frames += frames;
  if (s.auxiliary_processor) {
    std::array<std::span<float>, MaximumAuxiliaryBuses> views;
    for (std::size_t bus = 0; bus < MaximumAuxiliaryBuses; ++bus)
      views[bus] = {s.sends[bus].data(), frames * 2};
    if (!s.auxiliary_processor(s.auxiliary_context, {s.mix.data(), frames * 2}, views, s.rate)) {
      CloseOutput();
      return false;
    }
  }
  if (s.processor && !s.processor(s.processor_context, s.mix.data(), frames, s.rate)) {
    CloseOutput();
    return false;
  }
  for (std::size_t i = 0; i < frames * 2; ++i) {
    if (!std::isfinite(s.mix[i])) {
      CloseOutput();
      return false;
    }
    s.mix[i] = std::clamp(s.mix[i], -1.f, 1.f);
  }
  if (!s.sink(s.sink_context, s.mix.data(), frames, s.rate)) {
    CloseOutput();
    return false;
  }
  return true;
}
std::uint64_t GameplayAudio::MixedFrames() const noexcept { return impl_->mixed_frames; }
NexoraGameplayAudioStateApiV1 GameplayAudio::StateApi() noexcept {
  return {sizeof(NexoraGameplayAudioStateApiV1),
          1,
          impl_.get(),
          Impl::Usage,
          Impl::PlayVoice,
          Impl::VoiceBus};
}
NexoraGameplayAudioApiV1 GameplayAudio::Api() noexcept {
  return {sizeof(NexoraGameplayAudioApiV1),
          NEXORA_GAMEPLAY_AUDIO_API_VERSION,
          impl_.get(),
          Impl::Play,
          Impl::Stop,
          Impl::Pause,
          Impl::Gain,
          Impl::Bus,
          Impl::Playing,
          Impl::Available,
          Impl::StopAll,
          Impl::Register,
          Impl::Remove};
}
} // namespace nexora::runtime
