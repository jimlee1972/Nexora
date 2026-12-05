#include "Nexora/AudioPlayback/Preparation.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <semaphore>
#include <source_location>
#include <stdexcept>
#include <thread>
namespace allocation_probe {
extern thread_local bool active;
extern thread_local std::size_t calls;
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
void Near(double a, double b, std::source_location at = std::source_location::current()) {
  if (!std::isfinite(a) || std::abs(a - b) > 2e-6) {
    std::cerr << "preparation line " << at.line() << " actual=" << a << " expected=" << b << '\n';
    throw std::runtime_error("actual prepared DSP scalar oracle");
  }
}
struct Gate {
  struct Signal {
    std::binary_semaphore entered{0}, open{0};
  };
  core::JobSystem &jobs;
  std::shared_ptr<Signal> signal = std::make_shared<Signal>();
  core::JobHandle handle;
  bool opened{};
  explicit Gate(core::JobSystem &pool) : jobs(pool) {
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
const std::array<DspGraphEdge, 2> edges{{{0, 41}, {41, DspGraphOutput}}};
const std::array<DspGraphEdge, 1> bypass{{{0, DspGraphOutput}}};
std::array<DspGraphNode, 1> Gain(float gain) { return {{{41, DspGain{gain}}}}; }
struct Sink {
  std::array<float, 8192> samples{};
  bool fail{};
  unsigned calls{};
  static bool Write(void *p, const float *v, std::uint32_t n, std::uint32_t rate) {
    auto &s = *static_cast<Sink *>(p);
    Require(rate == 48000 && n <= 4096, "actual prepared output format");
    std::copy_n(v, n * 2, s.samples.begin());
    ++s.calls;
    return !s.fail;
  }
};
} // namespace
void PreparationControl() {
  core::JobSystem jobs(1);
  jobs.Start();
  AudioPlayback audio;
  Sink sink;
  audio.SetOutput(Sink::Write, &sink);
  const std::array<float, 1> pcm{.5F};
  const std::array<DspNode, 1> old{DspGain{.25F}};
  Require(audio.RegisterPcm(1, 48000, 1, pcm) && audio.SetDsp(old) &&
              audio.Play({1, "Master", 1, false}, true),
          "old active owner");
  DspPreparationQueue queue(jobs);
  {
    Gate gate(jobs);
    auto c = DspConvolution{};
    c.impulse.resize(65);
    c.impulse[0] = .5F;
    c.impulse[64] = .25F;
    auto first = queue.Submit(48000, Gain(.9F), edges);
    std::array<DspGraphNode, 1> nodes{{{41, c}}};
    auto second = queue.Submit(48000, nodes, edges);
    Require(first.status == DspPreparationStatus::Submitted &&
                second.status == DspPreparationStatus::Submitted && second.request > first.request,
            "accepted monotonic requests");
    Require(queue.Poll(first.request).status == DspPreparationStatus::Stale &&
                queue.Poll(second.request).status == DspPreparationStatus::Pending &&
                queue.ApplyLatest(audio).status == DspPreparationStatus::Pending,
            "gated latest wins without publication");
    const auto charged = queue.Stats();
    Require(charged.outstanding == 2 && charged.superseded == 1 && charged.prepared_bytes > 0,
            "cancelled queued work remains charged");
    nodes[0].processor = DspGain{0};
    c.impulse.clear(); // Worker receives copied graph/IR, no caller span.
    Require(audio.Pump(1) && sink.calls == 1 && audio.DspConvolutionBytes() == 0,
            "preparation never touches output/mixer");
    Near(sink.samples[0], .125);
    gate.Open();
    const auto ready = queue.Wait(second.request);
    Require(ready.status == DspPreparationStatus::Ready && ready.prepared_on_worker &&
                sink.calls == 1,
            "actual Core worker prepares owning graph");
    allocation_probe::calls = 0;
    allocation_probe::active = true;
    const auto applied = queue.ApplyLatest(audio);
    allocation_probe::active = false;
    Require(applied.status == DspPreparationStatus::Applied && applied.request == second.request &&
                applied.prepared_on_worker && allocation_probe::calls == 0 &&
                queue.Stats().outstanding == 0,
            "owner adopts exact result without prepare/allocation");
    Require(audio.Pump(1) && audio.DspConvolutionBytes() > 0 && audio.ResourceReferences(1) == 1,
            "prepared IR uses current actual voice");
    Near(sink.samples[0], .25);
    Require(queue.Poll(first.request).status == DspPreparationStatus::Stale &&
                queue.Poll(second.request).status == DspPreparationStatus::Applied,
            "bounded terminal status ownership");
  }
  Require(audio.Pump(63), "continue copied IR head interval");
  Require(audio.Pump(1), "correctly phased convolution tail");
  Near(sink.samples[0], .375);
  // Cancellation after Ready discards only the unpublished replacement.
  auto cancel = queue.Submit(48000, Gain(0), edges);
  Require(queue.Wait(cancel.request).status == DspPreparationStatus::Ready &&
              queue.Cancel(cancel.request) && queue.Cancel(cancel.request) &&
              queue.Poll(cancel.request).status == DspPreparationStatus::Cancelled &&
              queue.ApplyLatest(audio).status == DspPreparationStatus::Cancelled,
          "idempotent ready cancellation");
  Require(audio.Pump(1), "old published graph remains after cancel");
  Near(sink.samples[0], .375);
  // Incompatible rate is retryable and preserves both owners.
  auto other = queue.Submit(44100, Gain(.5F), edges);
  Require(queue.Wait(other.request).status == DspPreparationStatus::Ready,
          "different-rate prepared result");
  const auto mixed = audio.MixedFrames(), payload = audio.DspConvolutionBytes();
  Require(queue.ApplyLatest(audio).status == DspPreparationStatus::Incompatible &&
              audio.MixedFrames() == mixed && audio.DspConvolutionBytes() == payload &&
              queue.Poll(other.request).status == DspPreparationStatus::Ready,
          "incompatible rate preserves prepared and live owners");
  AudioPlayback compatible(44100);
  Require(queue.ApplyLatest(compatible).status == DspPreparationStatus::Applied &&
              compatible.DspNodes() == 1 && queue.Stats().outstanding == 0,
          "same prepared result retries compatible target");
  std::cout << "AUDIO_DSP_PREPARATION_CONTROL actual_core_worker=1 latest=1 gated=1 copied_ir=1 "
               "pending_old_audio=1 cancel=1 retryable_rate=1 owner_adoption=1 "
               "no_adoption_allocation=1\n";
}
void PreparationLimits() {
  // Shared no-allocation footprint inspection exactly matches allocated state.
  DspConvolution c;
  c.impulse.resize(129);
  c.impulse[64] = .25F;
  const std::array<DspGraphNode, 2> nodes{{{41, c}, {17, DspDelay{3}}}};
  const std::array<DspGraphEdge, 3> route{{{0, 41}, {41, 17}, {17, DspGraphOutput}}};
  allocation_probe::calls = 0;
  allocation_probe::active = true;
  const auto footprint = DspGraph::Inspect(48000, nodes, route);
  const auto bad = DspGraph::Inspect(48000, nodes, bypass);
  allocation_probe::active = false;
  auto graph = DspGraph::Create(48000, nodes, route);
  Require(footprint && graph && !bad && allocation_probe::calls == 0 &&
              footprint->convolution_bytes == graph->ConvolutionBytes() &&
              footprint->delay_bytes == 48 && footprint->scratch_bytes == graph->ScratchBytes(),
          "shared Inspect/Create topology and payload authority");
  core::JobSystem jobs(1);
  jobs.Start();
  for (auto config : {DspPreparationConfig{0}, DspPreparationConfig{9}, DspPreparationConfig{8, 0},
                      DspPreparationConfig{8, DspPreparationQueue::MaximumCopiedBytes + 1},
                      DspPreparationConfig{8, 16U * 1024U * 1024U, 0},
                      DspPreparationConfig{8, 16U * 1024U * 1024U,
                                           DspPreparationQueue::MaximumPreparedBytes + 1}}) {
    bool threw = false;
    try {
      DspPreparationQueue q(jobs, config);
    } catch (const std::invalid_argument &) {
      threw = true;
    }
    Require(threw, "invalid queue metadata bounds");
  }
  {
    Gate gate(jobs);
    DspPreparationQueue queue(jobs);
    std::uint64_t latest = 0;
    for (unsigned i = 0; i < 8; ++i) {
      auto r = queue.Submit(48000, {}, bypass);
      Require(r.status == DspPreparationStatus::Submitted, "eight owned queued slots");
      latest = r.request;
    }
    const auto before = queue.Stats();
    Require(queue.Submit(48000, {}, bypass).status == DspPreparationStatus::Capacity &&
                queue.LatestRequest() == latest && queue.Stats().outstanding == 8 &&
                queue.Poll(latest).status == DspPreparationStatus::Pending,
            "ninth refusal preserves latest");
    Require(queue.Cancel(latest) && queue.Stats().prepared_bytes == before.prepared_bytes &&
                queue.Stats().outstanding == 8,
            "queued cancel does not release resources early");
    gate.Open();
    Require(queue.Wait(latest).status == DspPreparationStatus::Cancelled,
            "queued canceled job terminal");
    queue.Collect();
    Require(queue.Stats().outstanding == 0 && queue.Stats().copied_bytes == 0 &&
                queue.Stats().prepared_bytes == 0,
            "all discarded payload reclaimed");
    Require(queue.Poll(UINT64_MAX).status == DspPreparationStatus::Unknown && !queue.Cancel(0) &&
                !queue.Cancel(UINT64_MAX),
            "unknown request identities");
  }
  for (bool copied : {false, true}) {
    const std::size_t bytes = copied ? sizeof(DspGraphEdge) : 131072;
    DspPreparationConfig options;
    options.maximum_pending = 1;
    if (copied)
      options.maximum_copied_bytes = bytes;
    else
      options.maximum_prepared_bytes = bytes;
    DspPreparationQueue exact(jobs, options);
    auto accepted = exact.Submit(48000, {}, bypass);
    Require(accepted.status == DspPreparationStatus::Submitted &&
                exact.Wait(accepted.request).status == DspPreparationStatus::Ready,
            "exact payload boundary");
    Require(exact.Stats().copied_bytes == sizeof(DspGraphEdge) &&
                exact.Stats().prepared_bytes == 131072 && exact.Cancel(accepted.request),
            "separate copied/prepared accounting");
    if (copied)
      --options.maximum_copied_bytes;
    else
      --options.maximum_prepared_bytes;
    DspPreparationQueue short_budget(jobs, options);
    Require(short_budget.Submit(48000, {}, bypass).status == DspPreparationStatus::Capacity &&
                short_budget.LatestRequest() == 0,
            "one-byte-short payload refusal");
  }
  DspPreparationQueue queue(jobs);
  auto accepted = queue.Submit(48000, Gain(.5F), edges);
  Require(queue.Wait(accepted.request).status == DspPreparationStatus::Ready,
          "retained newest request");
  const auto before = queue.Stats();
  Require(queue.Submit(48000, Gain(-1), edges).status == DspPreparationStatus::Invalid &&
              queue.LatestRequest() == accepted.request &&
              queue.Stats().submitted == before.submitted,
          "invalid graph rejects before request mutation");
  core::JobDescriptor worker;
  worker.function = [&](const core::CancellationToken &) {
    Require(queue.Submit(48000, {}, bypass).status == DspPreparationStatus::Invalid &&
                queue.Wait(accepted.request).status == DspPreparationStatus::Invalid,
            "worker cannot reenter owner queue");
  };
  auto handle = jobs.Submit(std::move(worker));
  jobs.Wait(handle);
  Require(queue.Cancel(accepted.request), "release retained ready graph");
  std::cout << "AUDIO_DSP_PREPARATION_LIMITS inspect_parity=1 inspect_no_allocation=1 slots8=1 "
               "copied_prepared_budgets=1 transactional=1 terminal_accounting=1 thread_guard=1\n";
}
void PreparationRuntime() {
  core::JobSystem jobs(1);
  jobs.Start();
  DspPreparationQueue queue(jobs);
  AudioPlayback audio;
  Sink sink;
  audio.SetOutput(Sink::Write, &sink);
  const std::array<float, 1> pcm{.5F};
  Require(audio.RegisterPcm(1, 48000, 1, pcm) && audio.Play({1, "Master", 1, false}, true),
          "actual queue replay voice");
  std::uint64_t oldest = 0;
  for (unsigned i = 0; i < 1024; ++i) {
    const float gain = float(i % 16) / 16;
    const auto request = queue.Submit(48000, Gain(gain), edges);
    if (!i)
      oldest = request.request;
    Require(request.status == DspPreparationStatus::Submitted, "1024 actual Core dispatch");
    const auto ready = queue.Wait(request.request);
    Require(ready.status == DspPreparationStatus::Ready && ready.prepared_on_worker,
            "1024 worker publication barriers");
    Require(queue.ApplyLatest(audio).status == DspPreparationStatus::Applied && audio.Pump(1),
            "1024 owned graph adoptions");
    Near(sink.samples[0], .5 * gain);
    Near(sink.samples[1], .5 * gain);
  }
  Require(queue.Stats().submitted == 1024 && queue.Stats().applied == 1024 &&
              queue.Stats().outstanding == 0 &&
              queue.Poll(oldest).status == DspPreparationStatus::Unknown &&
              audio.MixedFrames() == 1024 && audio.ResourceReferences(1) == 1,
          "bounded64 receipt history and no voice replay");
  // Stopped submission does not consume identity or destroy a still-ready result.
  auto ready = queue.Submit(48000, Gain(.25F), edges);
  Require(queue.Wait(ready.request).status == DspPreparationStatus::Ready,
          "ready before pool stop");
  jobs.Stop();
  const auto before = queue.Stats();
  Require(queue.Submit(48000, Gain(.75F), edges).status == DspPreparationStatus::Unavailable &&
              queue.LatestRequest() == ready.request &&
              queue.Stats().submitted == before.submitted &&
              queue.ApplyLatest(audio).status == DspPreparationStatus::Applied,
          "stopped pool refuses without losing ready graph");
  jobs.Start();
  auto restarted = queue.Submit(48000, Gain(.5F), edges);
  Require(restarted.request == ready.request + 1 &&
              queue.Wait(restarted.request).status == DspPreparationStatus::Ready,
          "restart retries without consumed ID");
  std::thread wrong([&] {
    Require(queue.Poll(restarted.request).status == DspPreparationStatus::Invalid,
            "foreign owner thread refusal");
  });
  wrong.join();
  Require(queue.ApplyLatest(audio).status == DspPreparationStatus::Applied,
          "main owner applies after foreign refusal");
  sink.fail = true;
  const auto submitted = audio.SubmittedFrames();
  Require(!audio.Pump(1) && audio.SubmittedFrames() == submitted && !audio.OutputAvailable(),
          "failed prepared graph output consumes interval");
  sink.fail = false;
  audio.SetOutput(Sink::Write, &sink);
  Require(audio.Pump(1), "prepared graph reopen no replay");
  Near(sink.samples[0], .25);
  // Destructor cancels queued work without waiting for the gate or capturing the queue/audio.
  {
    Gate gate(jobs);
    {
      DspPreparationQueue doomed(jobs);
      auto request = doomed.Submit(48000, Gain(0), edges);
      Require(request.status == DspPreparationStatus::Submitted, "teardown queued work");
    }
    gate.Open();
  }
  jobs.Stop();
  jobs.Start();
  auto final = queue.Submit(48000, Gain(.75F), edges);
  Require(queue.Wait(final.request).status == DspPreparationStatus::Ready &&
              queue.ApplyLatest(audio).status == DspPreparationStatus::Applied && audio.Pump(1),
          "pool survives destroyed owner work");
  Near(sink.samples[0], .375);
  // Direct host adoption preserves a wrong-rate pointer, and rejects empty ownership.
  auto prepared = DspGraph::Create(44100, Gain(.5F), edges);
  const auto *identity = prepared.get();
  Require(prepared && !audio.SetPreparedDspGraph(prepared) && prepared.get() == identity,
          "prepared reference preserved on incompatibility");
  auto same_rate = DspGraph::Create(48000, Gain(.5F), edges);
  const auto *same_identity = same_rate.get();
  std::thread foreign([&] {
    Require(!audio.SetPreparedDspGraph(same_rate) && same_rate.get() == same_identity,
            "audio construction thread guards direct adoption");
  });
  foreign.join();
  Require(audio.SetPreparedDspGraph(same_rate) && !same_rate, "owner takes exact prepared pointer");
  std::unique_ptr<DspGraph> empty;
  Require(!audio.SetPreparedDspGraph(empty), "empty adoption refusal");
  std::cout
      << "AUDIO_DSP_PREPARATION_RUNTIME replay1024=1 actual_pcm=1 history64=1 stopped_retry=1 "
         "restart=1 owner_thread=1 consumed_failure=1 no_replay=1 teardown=1 strong_adoption=1\n";
}
} // namespace audio_dsp_tests
