#include "Nexora/AudioPlayback/Preparation.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <iostream>
#include <limits>
#include <semaphore>
#include <source_location>
#include <stdexcept>
#include <thread>
namespace allocation_probe {
extern thread_local bool active;
extern thread_local std::size_t calls;
} // namespace allocation_probe
namespace audio_dsp_tests {
using namespace nexora;
using namespace runtime::audio;
namespace {
void Require(bool b, const char *m, std::source_location at = std::source_location::current()) {
  if (!b) {
    std::cerr << "auxiliary line " << at.line() << '\n';
    throw std::runtime_error(m);
  }
}
void Near(double a, double b) {
  Require(std::isfinite(a) && std::abs(a - b) < 2e-6, "independent auxiliary scalar oracle");
}
struct Sink {
  std::array<float, 8192> pcm{};
  bool fail{};
  unsigned calls{};
  static bool Write(void *p, const float *v, std::uint32_t n, std::uint32_t rate) {
    auto &s = *static_cast<Sink *>(p);
    Require(rate == 48000 && n <= 4096, "aux PCM format");
    std::copy_n(v, n * 2, s.pcm.begin());
    ++s.calls;
    return !s.fail;
  }
};
std::unique_ptr<DspGraph> Graph(DspNode node, std::uint32_t rate = 48000) {
  const std::array<DspGraphNode, 1> nodes{{{1, std::move(node)}}};
  const std::array<DspGraphEdge, 2> edges{{{0, 1}, {1, DspGraphOutput}}};
  return DspGraph::Create(rate, nodes, edges);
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
std::vector<std::byte> Wave(std::span<const float> samples) {
  std::vector<std::byte> b(44 + samples.size() * 4);
  auto put = [&](unsigned at, std::uint32_t v, unsigned n = 4) {
    for (unsigned j = 0; j < n; ++j)
      b[at + j] = std::byte((v >> (8 * j)) & 255);
  };
  std::memcpy(b.data(), "RIFF", 4);
  put(4, std::uint32_t(b.size() - 8));
  std::memcpy(b.data() + 8, "WAVEfmt ", 8);
  put(16, 16);
  put(20, 3, 2);
  put(22, 1, 2);
  put(24, 48000);
  put(28, 192000);
  put(32, 4, 2);
  put(34, 32, 2);
  std::memcpy(b.data() + 36, "data", 4);
  put(40, std::uint32_t(samples.size() * 4));
  for (std::size_t i = 0; i < samples.size(); ++i) {
    std::uint32_t v;
    std::memcpy(&v, &samples[i], 4);
    put(unsigned(44 + i * 4), v);
  }
  return b;
}
} // namespace
void AuxiliarySignal() {
  AudioPlayback audio;
  Sink sink;
  audio.SetOutput(Sink::Write, &sink);
  const std::array<float, 2> stereo{.4F, -.2F};
  const std::array<float, 1> mono{.25F};
  Require(audio.RegisterPcm(1, 48000, 2, stereo) && audio.RegisterPcm(2, 48000, 1, mono) &&
              audio.SetBusGain("SFX", .5F) && audio.SetBusGain("Music", .25F) &&
              audio.SetBusGain("Master", .5F),
          "send mixer setup");
  const auto a = *audio.Play({1, "SFX", 2, false}, true),
             b = *audio.Play({2, "Music", 1, false}, true);
  runtime::presentation_v2::RoomAudioGraph rooms;
  Require(rooms.AddPortal(1, 2, .5F) && audio.SetRoomRoute(a, rooms, 1, 2),
          "shared room attenuation before dry/send");
  auto first = Graph(DspGain{.5F}), second = Graph(DspGain{.25F});
  const std::array<DspNode, 1> master{DspGain{.5F}};
  Require(audio.SetPreparedAuxiliaryGraph(0, first) && audio.SetPreparedAuxiliaryGraph(1, second) &&
              audio.SetAuxiliaryReturnGain(0, 2) && audio.SetAuxiliaryReturnGain(1, .5F) &&
              audio.SetDsp(master),
          "two returns then master");
  runtime::GameplayAudio::VoiceSend sa{.25F, {.5F, .25F, 0, 0}}, sb{.5F, {.25F, .75F, 0, 0}};
  Require(audio.SetVoiceSend(a, sa) && audio.SetVoiceSend(b, sb) && audio.Pump(1),
          "independent per-voice routes");
  const auto oracle = [&](double side, double gain0, bool spatial) {
    return (side * (sa.dry + sa.gains[0] * .5 * gain0 + sa.gains[1] * .25 * .5) +
            (spatial ? 0 : .03125) * (sb.dry + sb.gains[0] * .5 * gain0 + sb.gains[1] * .25 * .5)) *
           .5;
  };
  Near(sink.pcm[0], oracle(.1, 2, false));
  Near(sink.pcm[1], oracle(-.05, 2, false));
  SpatialEmitter emitter;
  emitter.position = {1, 0, 0};
  Require(audio.SetSpatial(b, emitter) && audio.Pump(1), "spatial coefficients feed dry and sends");
  Near(sink.pcm[0], oracle(.1, 2, true));
  Near(sink.pcm[1], oracle(-.05, 2, false));
  Require(audio.ClearSpatial(b), "clear explicit point source");
  for (unsigned i = 0; i < 1024; ++i) {
    sa.dry = float(i % 5) / 8;
    sa.gains[0] = float(i % 7) / 8;
    sb.gains[1] = float(i % 3) / 4;
    const float gain0 = float(i % 9) / 4;
    allocation_probe::calls = 0;
    allocation_probe::active = true;
    const bool ok = audio.SetVoiceSend(a, sa) && audio.SetVoiceSend(b, sb) &&
                    audio.SetAuxiliaryReturnGain(0, gain0) && audio.Pump(1);
    allocation_probe::active = false;
    Require(ok && allocation_probe::calls == 0,
            "actual per-voice send/return replay no allocation");
    Near(sink.pcm[0], oracle(.1, gain0, false));
    Near(sink.pcm[1], oracle(-.05, gain0, false));
  }
  Require(audio.VoiceSends(a)->dry == sa.dry && audio.ResourceReferences(1) == 1 &&
              audio.AuxiliaryUsage().graphs == 2 &&
              audio.AuxiliaryUsage().send_scratch_bytes == 131072,
          "shared voice/residency and bounded storage diagnostics");
  // Each return normalizes its own graph, then return gain precedes master attenuation/final clip.
  audio.StopAll();
  audio.ClearDsp();
  Require(audio.ClearAuxiliaryGraph(1) && audio.SetAuxiliaryReturnGain(0, 4), "preclip setup");
  auto gain = Graph(DspGain{16});
  Require(audio.SetPreparedAuxiliaryGraph(0, gain), "normalized per-return graph");
  const std::array<DspNode, 1> attenuate{DspGain{.125F}};
  Require(audio.SetDsp(attenuate) && audio.SetBusGain("Master", 1), "master pre-final attenuation");
  const auto voice = *audio.Play({1, "Master", 1, false}, true);
  Require(audio.SetVoiceSend(voice, {0, {1, 0, 0, 0}}) && audio.Pump(1), "wet only input");
  Near(sink.pcm[0], .5);
  Near(sink.pcm[1], -.5);
  audio.StopAll();
  audio.ClearDsp();
  for (unsigned slot = 0; slot < 4; ++slot) {
    auto g = Graph(DspGain{float(slot + 1) / 4});
    Require(audio.SetPreparedAuxiliaryGraph(slot, g) && audio.SetAuxiliaryReturnGain(slot, 1),
            "four independent returns");
    auto v = *audio.Play({1, "Master", 1, false}, true);
    runtime::GameplayAudio::VoiceSend send;
    send.dry = 0;
    send.gains[slot] = .25F;
    Require(audio.SetVoiceSend(v, send), "one-hot per-voice routing");
  }
  Require(audio.Pump(1), "actual four-return sum");
  Near(sink.pcm[0], .25);
  Near(sink.pcm[1], -.125);
  std::cout << "AUDIO_AUXILIARY_SIGNAL per_voice=1 four_routes=1 room_gain=1 spatial=1 "
               "return_master_order=1 normalized=1 owning=1 replay1024=1 no_allocation=1\n";
}
void AuxiliaryLimits() {
  AudioPlayback audio;
  Sink sink;
  audio.SetOutput(Sink::Write, &sink);
  const std::array<float, 1> pcm{.5F};
  Require(audio.RegisterPcm(1, 48000, 1, pcm), "limits PCM");
  const auto voice = *audio.Play({1, "Master", 1, false}, true);
  const runtime::GameplayAudio::VoiceSend good{.25F, {.5F, .25F, 1, 0}};
  Require(audio.SetVoiceSend(voice, good), "valid send");
  for (float v : {-1.F, 1.01F, std::numeric_limits<float>::quiet_NaN(),
                  std::numeric_limits<float>::infinity()}) {
    auto bad = good;
    bad.dry = v;
    Require(!audio.SetVoiceSend(voice, bad), "dry bound");
    for (unsigned j = 0; j < 4; ++j) {
      bad = good;
      bad.gains[j] = v;
      Require(!audio.SetVoiceSend(voice, bad), "send bound");
    }
    Require(audio.VoiceSends(voice)->gains == good.gains &&
                audio.VoiceSends(voice)->dry == good.dry,
            "bad metadata preserves routing");
  }
  Require(!audio.SetVoiceSend(0, good) && !audio.VoiceSends(0) &&
              !audio.SetVoiceSend(UINT64_MAX, good),
          "voice identity");
  auto graph = Graph(DspGain{1});
  const auto *pointer = graph.get();
  Require(!audio.SetPreparedAuxiliaryGraph(4, graph) && graph.get() == pointer,
          "slot strong refusal");
  auto wrong = Graph(DspGain{1}, 44100);
  Require(!audio.SetPreparedAuxiliaryGraph(0, wrong) && wrong, "exact rate");
  std::unique_ptr<DspGraph> empty;
  Require(!audio.SetPreparedAuxiliaryGraph(0, empty), "empty pointer");
  bool refused = false;
  std::thread thread([&] {
    refused = !audio.SetPreparedAuxiliaryGraph(0, graph) && !audio.SetVoiceSend(voice, good) &&
              !audio.VoiceSends(voice) && !audio.SetAuxiliaryReturnGain(0, 1) &&
              !audio.ResetAuxiliaryGraph(0) && !audio.ClearAuxiliaryGraph(0);
  });
  thread.join();
  Require(refused && graph.get() == pointer, "owner-only controls preserve pointer");
  Require(audio.SetPreparedAuxiliaryGraph(0, graph) && !graph, "actual handoff");
  for (float gain : {-1.F, 16.01F, std::numeric_limits<float>::quiet_NaN()})
    Require(!audio.SetAuxiliaryReturnGain(0, gain), "return bound");
  Require(!audio.ClearAuxiliaryGraph(4) && !audio.ResetAuxiliaryGraph(4) &&
              !audio.SetAuxiliaryReturnGain(4, 0),
          "slot controls");
  const auto mixed = audio.MixedFrames();
  Require(!audio.Pump(0) && !audio.Pump(4097) && audio.MixedFrames() == mixed,
          "bad shape no consume");
  audio.CloseOutput();
  Require(!audio.Pump(1) && audio.MixedFrames() == mixed, "missing output no consume");
  // Two eight-MiB delay graphs exactly fill one rack's sixteen-MiB delay quota.
  {
    AudioPlayback large(192000);
    const std::array<DspGraphNode, 2> n{{{1, DspDelay{262144, 1, 0}}, {2, DspDelay{262144, 1, 0}}}};
    const std::array<DspGraphEdge, 3> e{{{0, 1}, {1, 2}, {2, DspGraphOutput}}};
    DspGraphLimits l;
    l.maximum_delay_bytes = 16U * 1024U * 1024U;
    auto a = DspGraph::Create(192000, n, e, l), b = DspGraph::Create(192000, n, e, l),
         c = Graph(DspDelay{1, 1, 0}, 192000);
    Require(a && b && c && large.SetPreparedAuxiliaryGraph(0, a) &&
                large.SetPreparedAuxiliaryGraph(1, b) &&
                large.AuxiliaryUsage().delay_bytes == MaximumAuxiliaryDelayBytes &&
                !large.SetPreparedAuxiliaryGraph(2, c) && c,
            "aggregate delay cap transactional");
    Require(large.ClearAuxiliaryGraph(1) && large.SetPreparedAuxiliaryGraph(2, c),
            "capacity retry");
  }
  {
    AudioPlayback large;
    DspConvolution ir;
    ir.channels = 2;
    ir.impulse.resize(65536 * 2);
    ir.impulse[0] = ir.impulse[1] = .25F;
    const std::array<DspGraphNode, 3> n{{{1, ir}, {2, ir}, {3, ir}}};
    const std::array<DspGraphEdge, 4> e{{{0, 1}, {1, 2}, {2, 3}, {3, DspGraphOutput}}};
    DspGraphLimits l;
    l.maximum_convolution_bytes = 64U * 1024U * 1024U;
    auto a = DspGraph::Create(48000, n, e, l), b = DspGraph::Create(48000, n, e, l),
         c = DspGraph::Create(48000, n, e, l);
    Require(a && b && c && large.SetPreparedAuxiliaryGraph(0, a) &&
                large.SetPreparedAuxiliaryGraph(1, b) &&
                large.AuxiliaryUsage().convolution_bytes == 6 * 8390784U &&
                !large.SetPreparedAuxiliaryGraph(2, c) && c,
            "aggregate convolution cap transactional");
    Require(large.ClearAuxiliaryGraph(0) && large.SetPreparedAuxiliaryGraph(2, c),
            "IR retry after explicit retirement");
  }
  {
    AudioPlayback large;
    std::array<DspGraphNode, 32> nodes;
    std::array<DspGraphEdge, 33> edges;
    for (unsigned i = 0; i < 32; ++i) {
      nodes[i] = {i + 1, DspGain{1}};
      edges[i] = {i, i + 1};
    }
    edges.back() = {32, DspGraphOutput};
    for (unsigned i = 0; i < 4; ++i) {
      auto g = DspGraph::Create(48000, nodes, edges);
      Require(g && large.SetPreparedAuxiliaryGraph(i, g), "all four maximum graphs");
    }
    Require(large.AuxiliaryUsage().scratch_bytes == MaximumAuxiliaryScratchBytes &&
                large.AuxiliaryUsage().graphs == 4 && large.AuxiliaryUsage().nodes == 128,
            "exact four-graph scratch bound");
  }
  std::cout << "AUDIO_AUXILIARY_LIMITS metadata=1 slots4=1 rate_thread=1 strong_transfer=1 "
               "aggregate_delay=1 aggregate_ir=1 scratch=1 retry=1 no_consume=1\n";
}
void AuxiliaryRuntime() {
  core::JobSystem jobs(1);
  core::VirtualFileSystem files(jobs);
  jobs.Start();
  Require(files.MountMemory("ir"), "IR mount");
  std::vector<float> ir(97);
  ir[0] = .5F;
  ir[64] = .25F;
  ir[96] = .125F;
  Require(files.WriteAtomic("ir/room.wav", Wave(ir)) == core::ReadResult::Status::Completed,
          "IR bytes");
  AudioPlayback audio;
  Sink sink;
  audio.SetOutput(Sink::Write, &sink);
  const std::array<float, 1> pcm{1};
  Require(audio.RegisterPcm(1, 48000, 1, pcm), "source PCM");
  DspPreparationQueue queue(jobs);
  DspImpulseRequest request;
  request.virtual_path = "ir/room.wav";
  request.read.maximum_frames = 128;
  {
    Gate gate(jobs);
    auto r = queue.SubmitImpulse(files, request);
    Require(r.status == DspPreparationStatus::Submitted &&
                queue.ApplyLatestAuxiliary(audio, 2).status == DspPreparationStatus::Pending &&
                audio.AuxiliaryUsage().graphs == 0,
            "gated no publication");
    gate.Open();
    Require(queue.Wait(r.request).status == DspPreparationStatus::Ready, "Core IR ready");
    Require(queue.ApplyLatestAuxiliary(audio, 4).status == DspPreparationStatus::Invalid &&
                queue.Poll(r.request).status == DspPreparationStatus::Ready,
            "bad slot keeps Ready");
    AudioPlayback incompatible(44100);
    Require(queue.ApplyLatestAuxiliary(incompatible, 2).status ==
                    DspPreparationStatus::Incompatible &&
                queue.Poll(r.request).status == DspPreparationStatus::Ready,
            "rate retry");
    Require(files.Unmount("ir"), "owned worker result");
    allocation_probe::calls = 0;
    allocation_probe::active = true;
    auto applied = queue.ApplyLatestAuxiliary(audio, 2);
    allocation_probe::active = false;
    Require(applied.status == DspPreparationStatus::Applied && applied.prepared_on_worker &&
                allocation_probe::calls == 0 && queue.Stats().outstanding == 0,
            "actual queue-to-return transfer no FFT/allocation");
  }
  const auto voice = *audio.Play({1, "Master", 1, false}, false);
  Require(audio.SetVoiceSend(voice, {.25F, {0, 0, .5F, 0}}) && audio.Pump(64),
          "actual room impulse");
  Near(sink.pcm[0], .5);
  Require(audio.ResourceReferences(1) == 0, "wet history independent of source lifetime");
  sink.fail = true;
  Require(!audio.Pump(1), "failed consumed return tail");
  Near(sink.pcm[0], .125);
  sink.fail = false;
  audio.SetOutput(Sink::Write, &sink);
  Require(audio.Pump(32), "reopen without replay");
  for (unsigned i = 0; i < 31; ++i)
    Near(sink.pcm[i * 2], 0);
  Near(sink.pcm[62], .0625);
  Require(audio.ResetAuxiliaryGraph(2) && audio.SetAuxiliaryReturnGain(2, 0),
          "muted history still advances");
  auto next = *audio.Play({1, "Master", 1, false}, false);
  Require(audio.SetVoiceSend(next, {0, {0, 0, 1, 0}}) && audio.Pump(65),
          "muted early tail consumed");
  Require(audio.SetAuxiliaryReturnGain(2, 1) && audio.Pump(32), "late phase after mute");
  for (unsigned i = 0; i < 31; ++i)
    Near(sink.pcm[i * 2], 0);
  Near(sink.pcm[62], .125);
  Require(audio.ResetAuxiliaryGraph(2) && audio.Pump(128), "explicit reset clears tail");
  for (unsigned i = 0; i < 256; ++i)
    Near(sink.pcm[i], 0);
  const auto paused = *audio.Play({1, "Master", 1, false}, false);
  Require(audio.SetVoiceSend(paused, {0, {0, 0, 1, 0}}) && audio.SetPaused(paused, true) &&
              audio.Pump(32) && audio.Playing(paused),
          "paused sends no input");
  for (unsigned i = 0; i < 64; ++i)
    Near(sink.pcm[i], 0);
  Require(audio.SetPaused(paused, false) && audio.Pump(1), "resume source");
  Near(sink.pcm[0], .5);
  Require(audio.ClearAuxiliaryGraph(2) && audio.Pump(128), "clear return drops tail");
  for (unsigned i = 0; i < 256; ++i)
    Near(sink.pcm[i], 0);
  // Raw Runtime sends follow voice reload state; host processors/context and mixed count do not.
  runtime::GameplayAudio raw;
  Sink raw_sink;
  raw.SetOutput(Sink::Write, &raw_sink);
  Require(raw.RegisterPcm(1, 48000, 1, pcm), "raw PCM");
  auto api = raw.Api();
  NexoraAudioPlayDesc desc{1, NEXORA_AUDIO_BUS_SFX, 1, 1};
  std::uint64_t id{};
  Require(api.play(api.context, &desc, &id) == 0 && raw.SetVoiceSend(id, {.25F, {.5F, .25F, 0, 0}}),
          "raw send voice");
  struct Hook {
    unsigned calls{};
    bool fail{}, nan{};
    static bool Run(void *p, std::span<float> dry, std::span<const std::span<float>> sends,
                    std::uint32_t rate) noexcept {
      auto &h = *static_cast<Hook *>(p);
      ++h.calls;
      if (rate != 48000 || sends.size() != 4)
        return false;
      if (h.nan) {
        dry[0] = std::numeric_limits<float>::quiet_NaN();
        return true;
      }
      for (std::size_t i = 0; i < dry.size(); ++i)
        dry[i] += sends[0][i] * .25F + sends[1][i] * .5F;
      return !h.fail;
    }
  } hook;
  raw.SetAuxiliaryProcessor(Hook::Run, &hook);
  Require(raw.Pump(1), "raw send hook");
  Near(raw_sink.pcm[0], .5);
  auto fork = raw.ForkForReload();
  Sink fork_sink;
  fork->SetOutput(Sink::Write, &fork_sink);
  Require(fork->VoiceSends(id)->gains[0] == .5F && fork->Pump(1) && hook.calls == 1,
          "fork copies sends not callback");
  Near(fork_sink.pcm[0], .25);
  Require(fork->SetVoiceSend(id, {.5F, {1, 0, 0, 0}}) && raw.SwapReloadMixer(*fork) &&
              raw.MixedFrames() == 1 && raw.Pump(1) && hook.calls == 2,
          "swap keeps callback and mixed count");
  Near(raw_sink.pcm[0], .75);
  hook.fail = true;
  const auto calls = raw_sink.calls;
  Require(!raw.Pump(1) && raw.MixedFrames() == 3 && raw_sink.calls == calls,
          "aux failure consumes before sink");
  hook.fail = false;
  hook.nan = true;
  raw.SetOutput(Sink::Write, &raw_sink);
  Require(!raw.Pump(1) && raw.MixedFrames() == 4 && raw_sink.calls == calls,
          "nonfinite callback refuses sink after consume");
  jobs.Stop();
  std::cout
      << "AUDIO_AUXILIARY_RUNTIME core_worker=1 vfs_to_return=1 ready_retry=1 actual_pcm=1 tail=1 "
         "muted_advance=1 pause=1 reset_clear=1 failure_no_replay=1 reload=1 callback_failure=1\n";
}
} // namespace audio_dsp_tests
