#include "Nexora/AudioPlayback/Preparation.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <thread>
namespace allocation_probe {
extern thread_local bool active;
extern thread_local std::size_t calls, frees;
} // namespace allocation_probe
using namespace nexora;
using namespace nexora::runtime;
using namespace nexora::runtime::audio;
namespace audio_dsp_tests {
namespace {
void Require(bool ok, const char *message) {
  if (!ok)
    throw std::runtime_error(message);
}
void Near(double a, double b) {
  Require(std::isfinite(a) && std::abs(a - b) < 3e-6, "independent auxiliary fade oracle");
}
const std::array<DspGraphEdge, 2> edges{{{0, 1}, {1, DspGraphOutput}}};
std::unique_ptr<DspGraph> Graph(DspNode node, std::uint32_t rate = 48000) {
  const std::array<DspGraphNode, 1> nodes{{{1, std::move(node)}}};
  return DspGraph::Create(rate, nodes, edges);
}
struct Sink {
  std::array<float, 8192> pcm{};
  bool fail{}, check_retirement{};
  static bool Write(void *p, const float *v, std::uint32_t frames, std::uint32_t rate) {
    auto &s = *static_cast<Sink *>(p);
    Require(rate == 48000 && frames <= 4096, "actual auxiliary output");
    if (s.check_retirement)
      Require(allocation_probe::frees == 0, "retiring graphs still alive at sink entry");
    std::copy_n(v, frames * 2, s.pcm.begin());
    return !s.fail;
  }
};
std::uint64_t Setup(AudioPlayback &audio, Sink &sink, std::span<const float> pcm,
                    std::uint32_t channels = 1, bool loop = true) {
  audio.SetOutput(Sink::Write, &sink);
  Require(audio.RegisterPcm(1, 48000, channels, pcm), "owning source PCM");
  const auto voice = audio.Play({1, "Master", 1, false}, loop);
  Require(voice.has_value(), "actual auxiliary voice");
  return *voice;
}
void Install(AudioPlayback &audio, std::size_t slot, DspNode node, std::uint32_t frames = 0) {
  auto graph = Graph(std::move(node));
  Require(graph && audio.SetPreparedAuxiliaryGraph(slot, graph, frames) && !graph,
          "exact prepared return ownership transfer");
}
std::vector<std::byte> Wave(std::span<const float> samples) {
  std::vector<std::byte> bytes(44 + samples.size() * 4);
  auto put = [&](std::size_t at, std::uint32_t value, unsigned count = 4) {
    for (unsigned i = 0; i < count; ++i)
      bytes[at + i] = std::byte((value >> (8 * i)) & 255U);
  };
  std::memcpy(bytes.data(), "RIFF", 4);
  put(4, std::uint32_t(bytes.size() - 8));
  std::memcpy(bytes.data() + 8, "WAVEfmt ", 8);
  put(16, 16);
  put(20, 3, 2);
  put(22, 1, 2);
  put(24, 48000);
  put(28, 192000);
  put(32, 4, 2);
  put(34, 32, 2);
  std::memcpy(bytes.data() + 36, "data", 4);
  put(40, std::uint32_t(samples.size() * 4));
  for (std::size_t i = 0; i < samples.size(); ++i) {
    std::uint32_t value;
    std::memcpy(&value, &samples[i], 4);
    put(44 + i * 4, value);
  }
  return bytes;
}
} // namespace
void AuxiliaryFadeSignal() {
  const std::array<float, 2> pcm{.4F, -.2F};
  const std::array<float, 4> old{.2F, .4F, .6F, .8F}, next{.8F, .6F, .4F, .2F};
  const std::array<float, 4> sends{.5F, .25F, .125F, .0625F}, gains{1, .5F, 2, 4};
  const std::array<std::uint32_t, 4> lengths{7, 13, 31, 73};
  AudioPlayback whole, part;
  Sink a, b;
  const auto va = Setup(whole, a, pcm, 2), vb = Setup(part, b, pcm, 2);
  for (auto *audio : {&whole, &part}) {
    const auto voice = audio == &whole ? va : vb;
    Require(audio->SetVoiceSend(voice, {.25F, sends}), "four simultaneous independent sends");
    const std::array<DspNode, 1> master{DspGain{.5F}};
    Require(audio->SetDsp(master), "master after dry plus returns");
    for (std::size_t i = 0; i < 4; ++i) {
      Install(*audio, i, DspGain{old[i]});
      Require(audio->SetAuxiliaryReturnGain(i, gains[i]), "independent return gain");
      Install(*audio, i, DspGain{next[i]}, lengths[i]);
    }
    Require(audio->AuxiliaryUsage().graphs == 4 && audio->AuxiliaryUsage().retiring_graphs == 4 &&
                audio->AuxiliaryUsage().nodes == 8 &&
                audio->AuxiliaryUsage().fade_scratch_bytes == 131072 &&
                audio->AuxiliaryUsage().send_scratch_bytes == 131072,
            "bounded four current/four retiring states and fixed prefix/send buffers");
  }
  a.check_retirement = true;
  allocation_probe::calls = allocation_probe::frees = 0;
  allocation_probe::active = true;
  const bool accepted = whole.Pump(96);
  allocation_probe::active = false;
  Require(accepted && allocation_probe::calls == 0 && allocation_probe::frees > 0,
          "no processing allocation; old graphs release after sink returns");
  const auto full = a.pcm;
  for (unsigned frame = 0; frame < 96; ++frame) {
    double coefficient = .25;
    for (unsigned slot = 0; slot < 4; ++slot) {
      const auto alpha = double(std::min(frame + 1, lengths[slot])) / lengths[slot];
      coefficient +=
          sends[slot] * gains[slot] * std::lerp(double(old[slot]), double(next[slot]), alpha);
    }
    Near(full[frame * 2], pcm[0] * coefficient * .5);
    Near(full[frame * 2 + 1], pcm[1] * coefficient * .5);
  }
  unsigned offset = 0;
  for (const auto count : {1U, 2U, 17U, 3U, 31U, 42U}) {
    Require(part.Pump(count), "irregular partition");
    for (unsigned i = 0; i < count * 2; ++i)
      Require(b.pcm[i] == full[offset * 2 + i], "bit-exact block partition output");
    offset += count;
  }
  Require(whole.AuxiliaryUsage().retiring_graphs == 0 && part.AuxiliaryUsage().nodes == 4,
          "completed return states reclaimed");
  {
    AudioPlayback silent;
    Sink sink;
    const std::array<float, 1> source{.5F};
    const auto voice = Setup(silent, sink, source);
    Require(silent.SetVoiceSend(voice, {0, {0, 0, 0, 1}}), "silence ramp source");
    Install(silent, 3, DspGain{1}, 4);
    Require(silent.AuxiliaryFadeInfo(3).source == DspFadeSource::Silence &&
                silent.AuxiliaryUsage().retiring_graphs == 0 && silent.Pump(8),
            "empty return fades from silence instead of duplicating dry input");
    for (unsigned i = 0; i < 8; ++i)
      Near(sink.pcm[i * 2], .5 * std::min(i + 1, 4U) / 4);
  }
  {
    AudioPlayback normalized;
    Sink sink;
    const std::array<float, 1> source{1};
    const auto voice = Setup(normalized, sink, source);
    Require(normalized.SetVoiceSend(voice, {1, {1, 0, 0, 0}}) &&
                normalized.SetAuxiliaryReturnGain(0, 4),
            "normalized return before gain");
    const std::array<DspNode, 1> master{DspGain{.5F}};
    Require(normalized.SetDsp(master), "post-return master");
    Install(normalized, 0, DspGain{2});
    Install(normalized, 0, DspGain{.2F}, 4);
    Require(normalized.Pump(4), "normalized branch interpolation");
    for (unsigned i = 0; i < 4; ++i)
      Near(sink.pcm[i * 2], std::min(1., (1 + 4 * std::lerp(1., .2, (i + 1) / 4.)) * .5));
  }
  std::cout << "AUDIO_AUXILIARY_FADE_SIGNAL slots4=1 scalar=1 partitions=1 silence=1 normalized=1 "
               "master_order=1 no_allocation=1 deferred_retirement=1 fixed_buffers=1\n";
}
void AuxiliaryFadeLimits() {
  AudioPlayback audio;
  Sink sink;
  const std::array<float, 1> pcm{.5F};
  const auto voice = Setup(audio, sink, pcm);
  Require(audio.SetVoiceSend(voice, {0, {1, 0, 0, 0}}), "limits send");
  Install(audio, 0, DspDelay{2, 1, 0});
  Install(audio, 0, DspGain{.5F}, 8);
  auto pending = Graph(DspGain{1});
  auto *identity = pending.get();
  Require(!audio.SetPreparedAuxiliaryGraph(0, pending, 4) && pending.get() == identity &&
              !audio.SetPreparedAuxiliaryGraph(4, pending, 1) &&
              !audio.SetPreparedAuxiliaryGraph(1, pending, MaximumDspFadeFrames + 1) &&
              audio.AuxiliaryFadeInfo(0).elapsed == 0 && audio.MixedFrames() == 0 &&
              audio.AuxiliaryFadeInfo(4).scratch_bytes == 0,
          "busy/invalid slot/fade preserves input pointer and playback");
  auto wrong = Graph(DspGain{1}, 44100);
  Require(!audio.SetPreparedAuxiliaryGraph(1, wrong, 4) && wrong, "wrong rate");
  bool refused = false;
  std::thread other([&] { refused = !audio.SetPreparedAuxiliaryGraph(1, pending, 4); });
  other.join();
  Require(refused && pending.get() == identity, "wrong owner thread preserves graph");
  Require(!audio.Pump(0) && !audio.Pump(4097) && audio.AuxiliaryFadeInfo(0).elapsed == 0,
          "invalid intervals do not consume fade time");
  Require(audio.SetAuxiliaryReturnGain(0, 0) && audio.SetPaused(voice, true) && audio.Pump(3) &&
              audio.AuxiliaryFadeInfo(0).elapsed == 3,
          "paused source and zero return gain still advance accepted interval");
  audio.CloseOutput();
  Require(!audio.Pump(2) && audio.AuxiliaryFadeInfo(0).elapsed == 3,
          "closed output does not advance");
  audio.SetOutput(Sink::Write, &sink);
  Require(audio.SetPreparedAuxiliaryGraph(0, pending) && !pending &&
              audio.AuxiliaryFadeInfo(0).frames == 0 && audio.AuxiliaryUsage().retiring_graphs == 0,
          "legacy immediate replacement explicitly interrupts fade");
  Install(audio, 0, DspGain{.25F}, MaximumDspFadeFrames);
  Require(audio.AuxiliaryFadeInfo(0).frames == MaximumDspFadeFrames &&
              audio.ResetAuxiliaryGraph(0) && audio.AuxiliaryFadeInfo(0).frames == 0,
          "maximum bound and reset cancellation");
  Install(audio, 0, DspGain{.5F}, 8);
  auto master = Graph(DspGain{.5F});
  Require(audio.SetPreparedDspGraph(master, 16) && audio.ResetAuxiliaryGraph(0) &&
              audio.FadeInfo().frames == 16,
          "auxiliary reset preserves master fade");
  Install(audio, 1, DspGain{.5F}, 8);
  audio.ClearDsp();
  Require(audio.AuxiliaryFadeInfo(1).frames == 8 && audio.ClearAuxiliaryGraph(1) &&
              audio.AuxiliaryFadeInfo(1).frames == 0 && !audio.ClearAuxiliaryGraph(4),
          "master clear independent; explicit return clear drops both states");
  {
    AudioPlayback full;
    Sink output;
    full.SetOutput(Sink::Write, &output);
    std::array<DspGraphNode, 32> nodes;
    std::array<DspGraphEdge, 33> links;
    for (unsigned i = 0; i < 32; ++i) {
      nodes[i] = {i + 1, DspGain{1}};
      links[i] = {i, i + 1};
    }
    links.back() = {32, DspGraphOutput};
    for (unsigned slot = 0; slot < 4; ++slot) {
      auto graph = DspGraph::Create(48000, nodes, links);
      Require(graph && full.SetPreparedAuxiliaryGraph(slot, graph), "full current rack");
    }
    auto replacement = Graph(DspGain{1});
    Require(full.AuxiliaryUsage().nodes == MaximumAuxiliaryNodes &&
                full.AuxiliaryUsage().scratch_bytes == MaximumAuxiliaryScratchBytes &&
                !full.SetPreparedAuxiliaryGraph(0, replacement, 4) && replacement &&
                full.AuxiliaryUsage().retiring_graphs == 0,
            "overlap charges old plus new before any transfer");
    core::JobSystem jobs(1);
    jobs.Start();
    DspPreparationQueue queue(jobs);
    const std::array<DspGraphNode, 1> prepared{{{1, DspGain{1}}}};
    const auto work = queue.Submit(48000, prepared, edges);
    Require(queue.Wait(work.request).status == DspPreparationStatus::Ready &&
                queue.ApplyLatestAuxiliary(full, 0, 4).status ==
                    DspPreparationStatus::Incompatible &&
                queue.Poll(work.request).status == DspPreparationStatus::Ready &&
                queue.Stats().outstanding == 1,
            "peak quota keeps queued prepared state and reservation retryable");
    Require(full.ClearAuxiliaryGraph(3) && full.SetPreparedAuxiliaryGraph(0, replacement, 4) &&
                full.AuxiliaryUsage().nodes == 97 && full.AuxiliaryUsage().retiring_graphs == 1 &&
                full.AuxiliaryUsage().scratch_bytes <= MaximumAuxiliaryScratchBytes &&
                full.Pump(4) && full.AuxiliaryUsage().nodes == 65 &&
                full.AuxiliaryUsage().retiring_graphs == 0,
            "explicit capacity recovery and post-output retiring release");
    Require(queue.ApplyLatestAuxiliary(full, 0, 4).status == DspPreparationStatus::Applied &&
                queue.Stats().outstanding == 0 && full.Pump(4),
            "queued quota retry after explicit room capacity recovery");
    jobs.Stop();
  }
  {
    AudioPlayback large(192000);
    const std::array<DspGraphNode, 2> nodes{
        {{1, DspDelay{262144, 1, 0}}, {2, DspDelay{262144, 1, 0}}}};
    const std::array<DspGraphEdge, 3> links{{{0, 1}, {1, 2}, {2, DspGraphOutput}}};
    DspGraphLimits limits;
    limits.maximum_delay_bytes = MaximumAuxiliaryDelayBytes;
    auto a = DspGraph::Create(192000, nodes, links, limits),
         b = DspGraph::Create(192000, nodes, links, limits),
         replacement = DspGraph::Create(192000, nodes, links, limits);
    Require(a && b && replacement && large.SetPreparedAuxiliaryGraph(0, a) &&
                large.SetPreparedAuxiliaryGraph(1, b) &&
                large.AuxiliaryUsage().delay_bytes == MaximumAuxiliaryDelayBytes &&
                !large.SetPreparedAuxiliaryGraph(0, replacement, 4) && replacement &&
                large.AuxiliaryUsage().retiring_graphs == 0,
            "fade charges old-plus-new delay storage instead of replacement net size");
    Require(large.ClearAuxiliaryGraph(1) && large.SetPreparedAuxiliaryGraph(0, replacement, 4) &&
                large.AuxiliaryUsage().delay_bytes == MaximumAuxiliaryDelayBytes &&
                large.AuxiliaryUsage().retiring_graphs == 1 && large.ClearAuxiliaryGraph(0) &&
                large.AuxiliaryUsage().delay_bytes == 0,
            "bounded delay overlap admits after explicit release and clear retires both");
  }
  {
    AudioPlayback large;
    DspConvolution ir;
    ir.channels = 2;
    ir.impulse.resize(65536 * 2);
    ir.impulse[0] = ir.impulse[1] = .25F;
    const std::array<DspGraphNode, 3> nodes{{{1, ir}, {2, ir}, {3, ir}}};
    const std::array<DspGraphEdge, 4> links{{{0, 1}, {1, 2}, {2, 3}, {3, DspGraphOutput}}};
    DspGraphLimits limits;
    limits.maximum_convolution_bytes = MaximumAuxiliaryConvolutionBytes;
    auto a = DspGraph::Create(48000, nodes, links, limits),
         b = DspGraph::Create(48000, nodes, links, limits),
         replacement = DspGraph::Create(48000, nodes, links, limits);
    Require(a && b && replacement && large.SetPreparedAuxiliaryGraph(0, a) &&
                large.SetPreparedAuxiliaryGraph(1, b) &&
                !large.SetPreparedAuxiliaryGraph(0, replacement, 4) && replacement &&
                large.AuxiliaryUsage().retiring_graphs == 0,
            "old-plus-new convolution overlap cannot exceed rack quota");
    Require(large.ClearAuxiliaryGraph(1) && large.SetPreparedAuxiliaryGraph(0, replacement, 4) &&
                large.AuxiliaryUsage().convolution_bytes == 6 * 8390784U &&
                large.AuxiliaryUsage().convolution_bytes <= MaximumAuxiliaryConvolutionBytes,
            "actual prepared IR overlap admits only after capacity release");
  }
  std::cout << "AUDIO_AUXILIARY_FADE_LIMITS metadata=1 busy=1 owner_rate=1 pointer=1 no_consume=1 "
               "pause_mute=1 max_frames=1 immediate=1 reset_clear=1 independent=1 peak_nodes=1 "
               "peak_scratch=1 peak_delay=1 peak_ir=1 quota_retry=1\n";
}
void AuxiliaryFadeRuntime() {
  core::JobSystem jobs(1);
  core::VirtualFileSystem files(jobs);
  jobs.Start();
  Require(files.MountMemory("ir"), "actual Core memory VFS");
  std::vector<float> impulse(97);
  impulse[0] = .5F;
  impulse[64] = .5F;
  impulse[96] = .25F;
  Require(files.WriteAtomic("ir/room.wav", Wave(impulse)) == core::ReadResult::Status::Completed,
          "actual WAV IR");
  AudioPlayback audio;
  Sink sink;
  const std::array<float, 1> source{1};
  const auto voice = Setup(audio, sink, source, 1, false);
  Require(audio.SetVoiceSend(voice, {0, {1, 0, 0, 0}}), "room impulse send");
  DspPreparationQueue queue(jobs);
  DspImpulseRequest request;
  request.virtual_path = "ir/room.wav";
  request.read.maximum_frames = 128;
  const auto submitted = queue.SubmitImpulse(files, request);
  Require(queue.Wait(submitted.request).status == DspPreparationStatus::Ready &&
              files.Unmount("ir") &&
              queue.ApplyLatestAuxiliary(audio, 0).status == DspPreparationStatus::Applied &&
              audio.Pump(1) && audio.ResourceReferences(1) == 0,
          "worker-prepared owning IR survives VFS unmount and source completion");
  Near(sink.pcm[0], .5);
  Install(audio, 0, DspGain{0}, 128);
  const auto tail_bytes = audio.AuxiliaryUsage().convolution_bytes;
  Require(tail_bytes > 0 && audio.AuxiliaryFadeInfo(0).retiring_convolution_bytes == tail_bytes &&
              audio.Pump(63),
          "warm old IR tail preserved through return fade");
  sink.fail = true;
  const auto submitted_frames = audio.SubmittedFrames();
  Require(!audio.Pump(1) && audio.MixedFrames() == 65 &&
              audio.SubmittedFrames() == submitted_frames &&
              audio.AuxiliaryFadeInfo(0).elapsed == 64,
          "failed consumed sink interval advances return fade exactly once");
  Near(sink.pcm[0], .25);
  Require(!audio.Pump(1) && audio.AuxiliaryFadeInfo(0).elapsed == 64,
          "failed output never replays old tail");
  sink.fail = false;
  audio.SetOutput(Sink::Write, &sink);
  Require(audio.Pump(31) && audio.Pump(1), "resume old tail phase");
  Near(sink.pcm[0], .0625);
  Require(audio.Pump(32) && audio.AuxiliaryFadeInfo(0).frames == 0 &&
              audio.AuxiliaryUsage().convolution_bytes == 0,
          "completed old convolution state retires after output");
  const std::array<DspGraphNode, 1> nodes{{{1, DspGain{.25F}}}};
  const auto replacement = queue.Submit(48000, nodes, edges);
  Require(queue.Wait(replacement.request).status == DspPreparationStatus::Ready,
          "real queued replacement");
  Install(audio, 0, DspGain{.5F}, 8);
  Require(queue.ApplyLatestAuxiliary(audio, 0, 4).status == DspPreparationStatus::Incompatible &&
              queue.Poll(replacement.request).status == DspPreparationStatus::Ready &&
              queue.Stats().outstanding == 1 &&
              queue.ApplyLatestAuxiliary(audio, 0, MaximumDspFadeFrames + 1).status ==
                  DspPreparationStatus::Invalid &&
              queue.Poll(replacement.request).status == DspPreparationStatus::Ready,
          "busy/invalid fade preserves prepared result and reservation for retry");
  Require(audio.Pump(8), "finish busy fade");
  allocation_probe::calls = 0;
  allocation_probe::active = true;
  const auto applied = queue.ApplyLatestAuxiliary(audio, 0, 4);
  allocation_probe::active = false;
  Require(applied.status == DspPreparationStatus::Applied && applied.prepared_on_worker &&
              allocation_probe::calls == 0 && queue.Stats().outstanding == 0 &&
              audio.AuxiliaryFadeInfo(0).frames == 4,
          "explicit Core-to-return fade apply without allocation or FFT");
  sink.fail = true;
  Require(!audio.Pump(4) && audio.AuxiliaryUsage().retiring_graphs == 0 &&
              audio.AuxiliaryFadeInfo(0).frames == 0,
          "completed fading state retires even after failed consumed sink");
  jobs.Stop();
  std::cout << "AUDIO_AUXILIARY_FADE_RUNTIME core_vfs_ir=1 unmount=1 warm_tail=1 source_retired=1 "
               "consumed_failure=1 no_replay=1 reopen=1 completed_retirement=1 ready_retry=1 "
               "queue_fade=1 no_apply_allocation=1 failed_completion=1\n";
}
} // namespace audio_dsp_tests
