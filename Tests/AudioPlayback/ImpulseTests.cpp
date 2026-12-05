#include "Nexora/AudioPlayback/Preparation.h"
#include "Nexora/Runtime/Wave.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <limits>
#include <semaphore>
#include <source_location>
#include <stdexcept>
namespace allocation_probe {
extern thread_local bool active;
extern thread_local std::size_t calls;
} // namespace allocation_probe
namespace audio_dsp_tests {
using namespace nexora;
using namespace runtime::audio;
namespace {
void Require(bool b, const char *message,
             std::source_location at = std::source_location::current()) {
  if (!b) {
    std::cerr << "impulse line " << at.line() << '\n';
    throw std::runtime_error(message);
  }
}
void Near(double a, double b) {
  Require(std::isfinite(a) && std::abs(a - b) < 2e-6, "WAV/IR scalar oracle");
}
void Put(std::vector<std::byte> &b, std::size_t i, std::uint32_t v, unsigned n = 4) {
  for (unsigned j = 0; j < n; ++j)
    b[i + j] = std::byte((v >> (8 * j)) & 255);
}
std::vector<std::byte> Wave(std::span<const float> pcm, std::uint32_t channels = 1,
                            bool integer = false, std::uint32_t rate = 48000) {
  const unsigned width = integer ? 2 : 4;
  std::vector<std::byte> b(44 + pcm.size() * width);
  std::memcpy(b.data(), "RIFF", 4);
  Put(b, 4, std::uint32_t(b.size() - 8));
  std::memcpy(b.data() + 8, "WAVEfmt ", 8);
  Put(b, 16, 16);
  Put(b, 20, integer ? 1 : 3, 2);
  Put(b, 22, channels, 2);
  Put(b, 24, rate);
  Put(b, 28, rate * channels * width);
  Put(b, 32, channels * width, 2);
  Put(b, 34, width * 8, 2);
  std::memcpy(b.data() + 36, "data", 4);
  Put(b, 40, std::uint32_t(pcm.size() * width));
  for (std::size_t i = 0; i < pcm.size(); ++i) {
    std::uint32_t v{};
    if (integer)
      v = static_cast<std::uint16_t>(static_cast<std::int16_t>(pcm[i] * 32768.F));
    else
      std::memcpy(&v, &pcm[i], 4);
    Put(b, 44 + i * width, v, width);
  }
  return b;
}
struct Gate {
  struct Signal {
    std::binary_semaphore entered{0}, open{0};
  };
  core::JobSystem &jobs;
  std::shared_ptr<Signal> signal = std::make_shared<Signal>();
  core::JobHandle handle;
  bool opened{};
  explicit Gate(core::JobSystem &j) : jobs(j) {
    core::JobDescriptor d;
    d.function = [s = signal](const core::CancellationToken &) {
      s->entered.release();
      s->open.acquire();
    };
    handle = jobs.Submit(std::move(d));
    signal->entered.acquire();
  }
  void Open() {
    if (!opened) {
      opened = true;
      signal->open.release();
    }
  }
  ~Gate() {
    Open();
    try {
      jobs.Wait(handle);
    } catch (...) {
    }
  }
};
struct Sink {
  std::array<float, 8192> samples{};
  bool fail{};
  unsigned calls{};
  static bool Write(void *p, const float *v, std::uint32_t n, std::uint32_t rate) {
    auto &s = *static_cast<Sink *>(p);
    Require(rate == 48000 && n <= 4096, "IR output shape");
    std::copy_n(v, n * 2, s.samples.begin());
    ++s.calls;
    return !s.fail;
  }
};
DspImpulseRequest Request(std::string path = "ir/room.wav") {
  DspImpulseRequest r;
  r.virtual_path = std::move(path);
  r.read.maximum_frames = 128;
  r.read.maximum_channels = 2;
  r.read.maximum_encoded_bytes = 4096;
  return r;
}
} // namespace
void ImpulseDecode() {
  const std::array<float, 4> pcm{.5F, -.25F, .125F, -.5F};
  for (bool integer : {false, true})
    for (unsigned channels : {1U, 2U}) {
      auto bytes = Wave(pcm, channels, integer);
      allocation_probe::calls = 0;
      allocation_probe::active = true;
      bool valid = true;
      for (unsigned i = 0; i < 1024; ++i) {
        auto view = InspectWave(bytes);
        valid = valid && view && view->SampleRate() == 48000 && view->Channels() == channels &&
                view->Frames() == 4 / channels && view->DecodedBytes() == 16;
      }
      allocation_probe::active = false;
      Require(valid && allocation_probe::calls == 0,
              "shared borrowed metadata no allocation x1024");
      const auto loaded = DecodeImpulseWave(bytes);
      Require(loaded.error == ImpulseReadError::None && loaded.response,
              "decode PCM16/float32 mono/stereo");
      for (unsigned i = 0; i < 4; ++i)
        Near(loaded.response->impulse[i], pcm[i]);
      std::fill(bytes.begin(), bytes.end(), std::byte{});
      Near(loaded.response->impulse[0], .5);
    }
  std::vector<float> ir(97);
  ir[0] = .5F;
  ir[64] = .25F;
  ir[96] = -.125F;
  auto bytes = Wave(ir);
  auto loaded = DecodeImpulseWave(bytes);
  const std::array<DspGraphNode, 1> nodes{{{1, std::move(*loaded.response)}}};
  const std::array<DspGraphEdge, 2> edges{{{0, 1}, {1, DspGraphOutput}}};
  auto graph = DspGraph::Create(48000, nodes, edges);
  Require(bool(graph), "decoded IR prepares actual partitioned graph");
  std::array<float, 256> output{};
  output[0] = output[1] = 1;
  Require(graph->Process(output), "decoded IR actual processing");
  for (std::size_t i = 0; i < 128; ++i) {
    Near(output[i * 2], i < ir.size() ? ir[i] : 0);
    Near(output[i * 2 + 1], i < ir.size() ? ir[i] : 0);
  }
  const std::array<float, 1> over{2};
  bytes = Wave(over);
  auto view = InspectWave(bytes);
  Require(view && !view->CopySamples() && view->CopySamples(16) &&
              DecodeImpulseWave(bytes).response,
          "IR finite bound differs explicitly from normalized assets");
  runtime::GameplayAudio audio;
  Require(!audio.RegisterWave(1, bytes), "legacy normalized GameplayAudio preserved");
  bytes = Wave(pcm);
  Require(audio.RegisterWave(1, bytes), "shared runtime parser registration");
  // Unknown odd-sized chunks are padded; data/fmt order is not significant.
  auto reordered = bytes;
  std::vector<std::byte> extra(10);
  std::memcpy(extra.data(), "JUNK", 4);
  Put(extra, 4, 1);
  extra[8] = std::byte{7};
  reordered.insert(reordered.begin() + 12, extra.begin(), extra.end());
  Put(reordered, 4, std::uint32_t(reordered.size() - 8));
  Require(DecodeImpulseWave(reordered).response.has_value(), "unknown odd padded chunk");
  auto reversed = bytes;
  std::vector<std::byte> chunks(bytes.begin() + 36, bytes.end());
  chunks.insert(chunks.end(), bytes.begin() + 12, bytes.begin() + 36);
  std::copy(chunks.begin(), chunks.end(), reversed.begin() + 12);
  Require(DecodeImpulseWave(reversed).response.has_value(), "data before fmt");
  std::cout << "AUDIO_IMPULSE_DECODE shared_wave=1 pcm16=1 float32=1 stereo=1 owning=1 "
               "actual_fft=1 legacy=1 no_allocation=1 replay1024=1\n";
}
void ImpulseLimits() {
  const std::array<float, 2> pcm{.5F, -.25F};
  const auto good = Wave(pcm);
  auto bad = [&](std::vector<std::byte> b) {
    Require(DecodeImpulseWave(b).error == ImpulseReadError::InvalidWave,
            "strict malformed WAV rejection");
  };
  for (auto at : {0U, 8U, 20U, 22U, 28U, 32U, 34U}) {
    auto b = good;
    b[at] = std::byte{255};
    bad(std::move(b));
  }
  auto b = good;
  b.pop_back();
  bad(b);
  b = good;
  Put(b, 40, 7);
  bad(b);
  for (const char *tag : {"fmt ", "data"}) {
    b = good;
    std::vector<std::byte> empty(8);
    std::memcpy(empty.data(), tag, 4);
    b.insert(b.begin() + 12, empty.begin(), empty.end());
    Put(b, 4, std::uint32_t(b.size() - 8));
    bad(b);
  }
  for (float v : {std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN(),
                  16.01F, -16.01F}) {
    const std::array<float, 1> a{v};
    bad(Wave(a));
  }
  auto o = ImpulseReadOptions{};
  o.sample_rate = 44100;
  Require(DecodeImpulseWave(good, o).error == ImpulseReadError::UnsupportedRate, "no resampling");
  o = {};
  o.maximum_frames = 1;
  Require(DecodeImpulseWave(good, o).error == ImpulseReadError::Capacity, "frame cap");
  o = {};
  o.maximum_channels = 1;
  Require(DecodeImpulseWave(Wave(pcm, 2), o).error == ImpulseReadError::Capacity, "channel cap");
  o = {};
  o.maximum_encoded_bytes = 44;
  Require(DecodeImpulseWave(good, o).error == ImpulseReadError::Capacity, "encoded cap");
  for (unsigned n : {0U, 1U, 43U, 4U * 1024U * 1024U + 1}) {
    o = {};
    o.maximum_encoded_bytes = n;
    Require(DecodeImpulseWave(good, o).error == ImpulseReadError::InvalidInput, "encoded bounds");
  }
  for (float wet : {-1.F, 1.1F, std::numeric_limits<float>::quiet_NaN()}) {
    o = {};
    o.wet = wet;
    Require(DecodeImpulseWave(good, o).error == ImpulseReadError::InvalidInput, "wet bounds");
  }
  core::CancellationSource cancellation;
  cancellation.Cancel();
  Require(DecodeImpulseWave(good, {}, cancellation.Token()).error == ImpulseReadError::Cancelled,
          "predecode cancel");
  std::vector<float> full(65536 * 2);
  full.front() = 16;
  full.back() = -16;
  auto max = DecodeImpulseWave(Wave(full, 2));
  Require(max.response && max.response->impulse.size() == full.size(),
          "exact maximum independent stereo IR");
  full.resize(full.size() + 2);
  Require(DecodeImpulseWave(Wave(full, 2)).error == ImpulseReadError::Capacity,
          "maximum frames plus one");
  auto request = Request();
  allocation_probe::calls = 0;
  allocation_probe::active = true;
  auto footprint = InspectImpulseRequest(request);
  allocation_probe::active = false;
  Require(footprint && allocation_probe::calls == 0 && footprint->input_bytes > 4096 &&
              footprint->prepared_bytes > *DspConvolutionPayloadBytes(128, 2),
          "pure conservative reservation");
  Require(DspConvolutionPayloadBytes(65536, 2) == 8390784 && !DspConvolutionPayloadBytes(0, 1) &&
              !DspConvolutionPayloadBytes(1, 3),
          "exact shared payload sizing");
  request.node_id = 0;
  Require(!InspectImpulseRequest(request), "reserved node");
  request = Request();
  request.graph_limits.maximum_convolution_bytes = 0;
  Require(!InspectImpulseRequest(request), "convolution disabled");
  core::JobSystem jobs(1);
  core::VirtualFileSystem files(jobs);
  Require(files.MountMemory("ir") &&
              files.WriteAtomic("ir/room.wav", good) == core::ReadResult::Status::Completed,
          "memory fixture");
  Require(ReadImpulseWave(files, "ir/room.wav").response.has_value(), "memory actual range read");
  Require(ReadImpulseWave(files, "ir/missing").error == ImpulseReadError::NotFound &&
              ReadImpulseWave(files, "ir/../escape").error == ImpulseReadError::InvalidPath &&
              ReadImpulseWave(files, "/escape").error == ImpulseReadError::InvalidPath &&
              ReadImpulseWave(files, "ir\\escape").error == ImpulseReadError::InvalidPath,
          "Core path authority");
  Require(
      ReadImpulseWave(files, std::string("ir/\0x", 5)).error == ImpulseReadError::InvalidInput &&
          ReadImpulseWave(files, std::string(1025, 'a')).error == ImpulseReadError::InvalidInput,
      "bounded URI controls");
  o = {};
  o.maximum_encoded_bytes = 44;
  Require(ReadImpulseWave(files, "ir/room.wav", o).error == ImpulseReadError::Capacity,
          "bounded limit plus one detection");
  Require(ReadImpulseWave(files, "ir/missing", {}, cancellation.Token()).error ==
              ImpulseReadError::Cancelled,
          "cancel before read");
  Require(files.MountPackage("pkg", {{"room.wav", good}}) &&
              ReadImpulseWave(files, "pkg/room.wav").response.has_value(),
          "readonly package range read");
  const auto root = std::filesystem::temp_directory_path() /
                    ("nexora-impulse-" +
                     std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  struct Cleanup {
    std::filesystem::path path;
    ~Cleanup() {
      std::error_code ec;
      std::filesystem::remove_all(path, ec);
    }
  } cleanup{root};
  std::filesystem::create_directories(root);
  Require(files.Mount("host", root) &&
              files.WriteAtomic("host/room.wav", good) == core::ReadResult::Status::Completed &&
              ReadImpulseWave(files, "host/room.wav").response.has_value(),
          "host range read");
  std::cout << "AUDIO_IMPULSE_LIMITS malformed=1 bounds=1 exact_rate=1 quota=1 paths=1 memory=1 "
               "package=1 host=1 cancellation=1\n";
}
void ImpulseJobs() {
  core::JobSystem jobs(1);
  core::VirtualFileSystem files(jobs);
  jobs.Start();
  Require(files.MountMemory("ir"), "mount jobs");
  std::vector<float> ir(97);
  ir[0] = .5F;
  ir[64] = .25F;
  ir[96] = .125F;
  const auto wave = Wave(ir);
  DspPreparationQueue queue(jobs);
  AudioPlayback audio;
  Sink sink;
  audio.SetOutput(Sink::Write, &sink);
  const std::array<float, 1> pcm{1};
  const std::array<DspNode, 1> old{DspGain{1}};
  Require(audio.RegisterPcm(1, 48000, 1, pcm) && audio.SetDsp(old), "owner fixture");
  auto request = Request();
  DspPreparationResult ready;
  {
    Gate gate(jobs);
    auto first = queue.SubmitImpulse(files, Request("ir/missing"));
    auto second = queue.SubmitImpulse(files, request);
    Require(first.status == DspPreparationStatus::Submitted &&
                second.status == DspPreparationStatus::Submitted &&
                queue.Poll(second.request).status == DspPreparationStatus::Pending &&
                queue.Poll(first.request).status == DspPreparationStatus::Stale,
            "no owner IO, common latest wins");
    Require(queue.Stats().outstanding == 2 && queue.Stats().prepared_bytes > 0,
            "pending/stale reservation");
    request.virtual_path = "ir/changed";
    request.read.wet = 0;
    Require(files.WriteAtomic("ir/room.wav", wave) == core::ReadResult::Status::Completed,
            "read snapshot starts on worker, copied URI/options");
    gate.Open();
    ready = queue.Wait(second.request);
    Require(ready.status == DspPreparationStatus::Ready && ready.prepared_on_worker &&
                ready.impulse_error == ImpulseReadError::None && sink.calls == 0,
            "Core worker read decode FFT without publication");
  }
  Require(files.Unmount("ir"), "unmount before publication");
  allocation_probe::calls = 0;
  allocation_probe::active = true;
  auto applied = queue.ApplyLatest(audio, 4);
  allocation_probe::active = false;
  Require(applied.status == DspPreparationStatus::Applied && allocation_probe::calls == 0 &&
              queue.Stats().outstanding == 0,
          "owning graph no FFT or IO at apply");
  Require(audio.Play({1, "Master", 1, false}, false) && audio.Pump(64),
          "loaded IR actual crossfade");
  Near(sink.samples[0], .875);
  for (unsigned i = 1; i < 64; ++i)
    Near(sink.samples[i * 2], 0);
  Require(audio.ResourceReferences(1) == 0 && audio.FadeInfo().frames == 0,
          "voice reaped and old graph retired");
  sink.fail = true;
  Require(!audio.Pump(1), "consumed sink failure");
  Near(sink.samples[0], .25);
  sink.fail = false;
  audio.SetOutput(Sink::Write, &sink);
  Require(audio.Pump(32), "reopen tail no replay");
  for (unsigned i = 0; i < 31; ++i)
    Near(sink.samples[i * 2], 0);
  Near(sink.samples[62], .125);
  Require(files.MountMemory("ir"), "remount");
  const auto mixed = audio.MixedFrames();
  const auto calls = sink.calls;
  for (auto error : {ImpulseReadError::NotFound, ImpulseReadError::InvalidWave,
                     ImpulseReadError::UnsupportedRate, ImpulseReadError::Capacity}) {
    auto r = Request();
    if (error != ImpulseReadError::NotFound) {
      auto badwave = wave;
      if (error == ImpulseReadError::InvalidWave)
        badwave[0] = std::byte{};
      if (error == ImpulseReadError::UnsupportedRate) {
        Put(badwave, 24, 44100);
        Put(badwave, 28, 44100 * 4);
      }
      if (error == ImpulseReadError::Capacity)
        r.read.maximum_frames = 1;
      Require(files.WriteAtomic("ir/room.wav", badwave) == core::ReadResult::Status::Completed,
              "error fixture");
    } else
      r.virtual_path = "ir/missing";
    const auto submitted = queue.SubmitImpulse(files, r);
    const auto failed = queue.Wait(submitted.request);
    Require(failed.status == DspPreparationStatus::Failed && failed.prepared_on_worker &&
                failed.impulse_error == error &&
                queue.Poll(submitted.request).impulse_error == error &&
                queue.ApplyLatest(audio).status == DspPreparationStatus::Failed,
            "terminal diagnostic retained");
    Require(audio.MixedFrames() == mixed && sink.calls == calls && audio.DspConvolutionBytes() > 0,
            "failed load preserves live DSP/cursor/output");
  }
  {
    Gate gate(jobs);
    auto r = queue.SubmitImpulse(files, Request());
    Require(queue.Cancel(r.request) && queue.Stats().outstanding == 1,
            "cancel stays charged before terminal");
    gate.Open();
    Require(queue.Wait(r.request).status == DspPreparationStatus::Cancelled &&
                queue.Stats().outstanding == 0,
            "terminal cancellation release");
  }
  {
    Gate gate(jobs);
    DspPreparationQueue temporary(jobs);
    Require(temporary.SubmitImpulse(files, Request()).status == DspPreparationStatus::Submitted,
            "destruction cancellation fixture");
  }
  const auto fp = *InspectImpulseRequest(Request());
  DspPreparationConfig c;
  c.maximum_copied_bytes = fp.input_bytes - 1;
  DspPreparationQueue small(jobs, c);
  Require(small.SubmitImpulse(files, Request()).status == DspPreparationStatus::Capacity &&
              small.LatestRequest() == 0,
          "conservative input quota no ID consumption");
  c = {};
  c.maximum_prepared_bytes = fp.prepared_bytes - 1;
  DspPreparationQueue scratch(jobs, c);
  Require(scratch.SubmitImpulse(files, Request()).status == DspPreparationStatus::Capacity,
          "conservative prepared quota");
  jobs.Stop();
  auto unavailable = queue.SubmitImpulse(files, Request());
  Require(unavailable.status == DspPreparationStatus::Unavailable && queue.LatestRequest() > 0,
          "stopped Core preserves latest");
  std::cout
      << "AUDIO_IMPULSE_JOBS core_worker=1 no_owner_io=1 copied_uri=1 latest=1 cancellation=1 "
         "quotas=1 errors=1 actual_mixer=1 fade=1 owning_tail=1 failed_sink=1 no_replay=1\n";
}
} // namespace audio_dsp_tests
