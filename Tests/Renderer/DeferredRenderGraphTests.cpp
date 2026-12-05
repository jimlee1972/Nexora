#include "Nexora/Renderer/RenderGraph.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <iostream>
#include <map>
#include <mutex>
#include <numeric>
#include <stdexcept>
#include <string_view>
#include <thread>

namespace {
using namespace nexora;
using renderer::RenderGraph;
using renderer::RenderGraphExecution;
const rhi::TextureDescriptor Descriptor{16, 16, rhi::TextureFormat::Rgba8Unorm,
                                        rhi::ResourceState::Undefined, "owned graph target"};
void Require(bool ok, const char *message) {
  if (!ok)
    throw std::runtime_error(message);
}
template <class F> std::string Reject(F &&f) {
  try {
    f();
  } catch (const std::exception &e) {
    return e.what();
  }
  throw std::runtime_error("expected deferred graph rejection");
}
std::uint64_t Key(rhi::TextureHandle h) { return (std::uint64_t(h.generation) << 32) | h.index; }
RenderGraph::ExecutionOptions Parallel(core::JobSystem &jobs) {
  RenderGraph::ExecutionOptions result;
  result.recording_mode = RenderGraph::RecordingMode::Parallel;
  result.recording_jobs = &jobs;
  return result;
}
// Validation records real graph transitions; only completion/ownership is delayed by this fixture.
// This portable contract model never claims native GPU execution.
class ModelDevice final : public rhi::Device {
public:
  struct Commands final : rhi::CommandList {
    Commands(ModelDevice &device, std::unique_ptr<rhi::CommandList> recorded)
        : owner(device), commands(std::move(recorded)) {
      ++owner.live_lists;
    }
    ~Commands() override {
      owner.unsafe_retirement |= owner.active != 0 || (token && token > owner.completed);
      --owner.live_lists;
    }
    void Transition(const rhi::Barrier &b) override {
      refs.push_back(b.texture);
      commands->Transition(b);
    }
    void BeginRendering(const rhi::RenderingInfo &v) override {
      refs.push_back(v.color_target);
      commands->BeginRendering(v);
    }
    void BindPipeline(rhi::PipelineHandle p) override { commands->BindPipeline(p); }
    void Draw(std::uint32_t v, std::uint32_t i) override { commands->Draw(v, i); }
    void EndRendering() override { commands->EndRendering(); }
    ModelDevice &owner;
    std::unique_ptr<rhi::CommandList> commands;
    std::vector<rhi::TextureHandle> refs;
    std::size_t marker{};
    std::uint64_t token{};
  };
  ModelDevice() {
    pending.reserve(128);
    submitted.reserve(128);
  }
  rhi::Backend GetBackend() const noexcept override { return rhi::Backend::Null; }
  rhi::GraphicsDeviceCapabilities Capabilities() const noexcept override {
    auto c = inner->Capabilities();
    c.owned_deferred_submission_enabled = enabled;
    c.gpu_ordered_owned_dependencies = ordered_enabled;
    c.independent_graphics_recording = true;
    return c;
  }
  rhi::TextureHandle CreateTexture(const rhi::TextureDescriptor &d) override {
    ++created;
    last_created = inner->CreateTexture(d);
    return last_created;
  }
  void DestroyTexture(rhi::TextureHandle h) override {
    Require(active == 0 && last_use[Key(h)] <= completed,
            "transient released before workers/native consumers finished");
    inner->DestroyTexture(h);
    ++destroyed;
  }
  rhi::PipelineHandle CreatePipeline(const rhi::PipelineDescriptor &d) override {
    return inner->CreatePipeline(d);
  }
  void DestroyPipeline(rhi::PipelineHandle h) override { inner->DestroyPipeline(h); }
  std::unique_ptr<rhi::CommandList> CreateCommandList(rhi::QueueType q) override {
    Require(std::this_thread::get_id() == coordinator, "worker created command allocator");
    ++allocated_lists;
    return std::make_unique<Commands>(*this, inner->CreateCommandList(q));
  }
  std::uint64_t Accept(Commands &c) {
    Require(active == 0 && std::this_thread::get_id() == coordinator,
            "submit before every recording callback joined");
    const auto token = inner->Submit(*c.commands);
    c.token = token;
    last = token;
    for (auto h : c.refs)
      last_use[Key(h)] = token;
    submitted.push_back(c.marker);
    return token;
  }
  std::uint64_t Submit(rhi::CommandList &c) override {
    ++legacy;
    const auto token = Accept(dynamic_cast<Commands &>(c));
    completed = token;
    return token;
  }
  std::uint64_t SubmitOwned(std::unique_ptr<rhi::CommandList> c) override {
    Require(enabled && c && pending.size() < MaximumOwnedSubmissions, "owned admission/capacity");
    if (submitted.size() == fail_before)
      throw std::runtime_error("before native acceptance");
    const auto token = Accept(dynamic_cast<Commands &>(*c));
    pending.push_back(std::move(c));
    peak_pending = std::max(peak_pending, pending.size());
    if (on_submit)
      on_submit();
    if (submitted.size() - 1 == fail_after)
      throw std::runtime_error("after native acceptance");
    return token;
  }
  std::uint64_t CompletedSubmissionValue() const noexcept override { return completed; }
  std::size_t CollectCompletedSubmissions() override {
    Require(active == 0, "worker collection");
    if (fail_collect) {
      --fail_collect;
      throw std::runtime_error("completion collection failure");
    }
    const auto before = pending.size();
    std::erase_if(pending,
                  [&](const auto &c) { return static_cast<Commands &>(*c).token <= completed; });
    retired += before - pending.size();
    return before - pending.size();
  }
  void WaitForSubmission(std::uint64_t value) override {
    Require(active == 0 && value <= last, "invalid wait or recording worker wait");
    waits.push_back(value);
    if (fail_wait) {
      --fail_wait;
      throw std::runtime_error("completion wait failure");
    }
    completed = std::max(completed, value);
    CollectCompletedSubmissions();
  }
  void WaitIdle() override {
    Require(active == 0, "drain before every worker joins");
    ++idle;
    if (fail_idle) {
      --fail_idle;
      throw std::runtime_error("idle drain failure");
    }
    completed = last;
    CollectCompletedSubmissions();
  }
  void Present(rhi::TextureHandle h) override { inner->Present(h); }
  rhi::DeviceDiagnostics Diagnostics() const noexcept override { return inner->Diagnostics(); }
  std::unique_ptr<rhi::Device> inner = rhi::CreateValidationDevice();
  std::vector<std::unique_ptr<rhi::CommandList>> pending;
  std::vector<std::size_t> submitted;
  std::vector<std::uint64_t> waits;
  std::map<std::uint64_t, std::uint64_t> last_use;
  std::thread::id coordinator = std::this_thread::get_id();
  std::atomic<unsigned> active{}, callbacks{};
  std::uint64_t completed{}, last{};
  std::size_t live_lists{}, allocated_lists{}, created{}, destroyed{}, retired{}, peak_pending{},
      legacy{}, idle{};
  std::size_t fail_before{static_cast<std::size_t>(-1)}, fail_after{static_cast<std::size_t>(-1)};
  unsigned fail_wait{}, fail_idle{}, fail_collect{};
  rhi::TextureHandle last_created{};
  bool enabled{true}, unsafe_retirement{};
  bool ordered_enabled{true};
  std::function<void()> on_submit;
};
struct Active final {
  ModelDevice &device;
  explicit Active(ModelDevice &d) : device(d) {
    ++device.active;
    ++device.callbacks;
  }
  ~Active() { --device.active; }
};
struct Gate final {
  std::mutex mutex;
  std::condition_variable condition;
  unsigned arrived{};
  void Meet() {
    std::unique_lock lock(mutex);
    ++arrived;
    condition.notify_all();
    Require(condition.wait_for(lock, std::chrono::seconds(5), [&] { return arrived == 4; }),
            "four independent callbacks did not overlap");
  }
};
void Fill(RenderGraph &g, ModelDevice &d, std::size_t count,
          std::function<void(std::size_t)> hook = {}) {
  for (std::size_t i = 0; i < count; ++i) {
    const auto target = g.CreateTransientTexture(Descriptor);
    RenderGraph::PassDescriptor p;
    p.name = "owning color cohort";
    p.writes = {{target, rhi::ResourceState::RenderTarget}};
    p.allow_parallel_recording = true;
    p.execute = [&, i, target, hook](rhi::CommandList &c,
                                     std::span<const rhi::TextureHandle> textures) {
      Active active(d);
      auto &commands = dynamic_cast<ModelDevice::Commands &>(c);
      commands.marker = i;
      if (hook)
        hook(i);
      c.BeginRendering({textures[target.id], Descriptor.width, Descriptor.height});
      c.EndRendering();
    };
    (void)g.AddPass(std::move(p));
  }
  g.Compile();
}
void Model() {
  core::JobSystem jobs{4};
  jobs.Start();
  {
    ModelDevice d;
    Gate first;
    RenderGraphExecution ticket;
    {
      RenderGraph g;
      Fill(g, d, 8, [&](std::size_t i) {
        if (i < 4)
          first.Meet();
        else
          Require(d.completed >= 4, "dependent callbacks ran before preceding GPU completion");
      });
      for (std::size_t i = 0; i < 4; ++i)
        g.AddDependency(i, i + 4);
      g.Compile();
      ticket = g.ExecuteDeferred(d, Parallel(jobs));
      const auto s = g.GetStatistics();
      Require(s.submitted_pass_count == 8 && s.completed_pass_count == 4 &&
                  s.deferred_pass_count == 4 && s.parallel_recorded_pass_count == 8 &&
                  d.waits == std::vector<std::uint64_t>{4} && d.idle == 0,
              "one wait per predecessor cohort and no final submission/idle wait");
    }
    std::vector<std::size_t> order(8);
    std::iota(order.begin(), order.end(), 0);
    Require(d.submitted == order && d.created == 8 && d.destroyed == 0 && d.pending.size() == 4 &&
                d.live_lists == 4 && !ticket.Ready() && !ticket.Collect(),
            "graph destruction or premature collection lost owned resources");
    auto moved = std::move(ticket);
    Require(!ticket.Submission() && ticket.Ready() && ticket.Collect() && moved.Submission() == 8,
            "moved-from execution is empty and owns no resources");
    d.fail_wait = 1;
    Reject([&] { moved.Wait(); });
    Require(!moved.Ready() && d.destroyed == 0 && d.pending.size() == 4,
            "failed explicit wait released in-flight resources");
    moved.Wait();
    moved.Wait();
    Require(moved.Ready() && moved.Collect() && d.destroyed == 8 && d.retired == 8 &&
                d.live_lists == 0 && !d.unsafe_retirement,
            "retry/idempotent collection did not retire exactly once");
  }
  {
    ModelDevice d;
    RenderGraph g;
    Fill(g, d, 1);
    auto ticket = g.ExecuteDeferred(d);
    Require(!ticket.Collect() && d.destroyed == 0, "nonblocking poll waited or freed pending work");
    d.completed = d.last; // Native status becomes complete without a host wait.
    Require(ticket.Collect() && ticket.Ready() && d.destroyed == 1 && d.retired == 1 &&
                d.waits.empty(),
            "nonblocking completion failed to collect commands before textures");
  }
  {
    ModelDevice d;
    RenderGraph a, b;
    Fill(a, d, 1);
    Fill(b, d, 1);
    auto first = a.ExecuteDeferred(d);
    auto second = b.ExecuteDeferred(d);
    first = std::move(second);
    Require(second.Ready() && first.Submission() == 2 && d.destroyed == 1 && d.pending.size() == 1,
            "move assignment did not drain only its old completion prefix");
    first.Wait();
    Require(d.destroyed == 2 && !d.unsafe_retirement,
            "move assignment leaked or prematurely freed resources");
  }
  {
    ModelDevice d;
    {
      RenderGraph g;
      Fill(g, d, 1);
      auto ticket = g.ExecuteDeferred(d);
      d.fail_wait = 1;
    }
    Require(d.idle == 1 && d.destroyed == 1 && d.retired == 1 && !d.unsafe_retirement,
            "destructor did not perform successful idle fallback after a failed completion wait");
  }
  {
    ModelDevice d;
    {
      RenderGraph g;
      Fill(g, d, 1);
      auto ticket = g.ExecuteDeferred(d);
      d.fail_wait = 1;
      d.fail_idle = 1;
    }
    Require(d.destroyed == 0 && d.pending.size() == 1 && !d.unsafe_retirement,
            "failed destructor drain guessed completion and released in-flight textures");
    d.WaitIdle();
    d.DestroyTexture(d.last_created); // Host recovery knows the device-owned quarantined handle.
    Require(d.destroyed == 1 && !d.unsafe_retirement, "host recovery after a failed owner drain");
  }
  {
    ModelDevice d;
    RenderGraph g;
    Fill(g, d, 1);
    auto ticket = g.ExecuteDeferred(d);
    d.completed = d.last;
    d.fail_collect = 1;
    Reject([&] { (void)ticket.Collect(); });
    Require(d.destroyed == 0 && d.pending.size() == 1, "failed command collection freed textures");
    Require(ticket.Collect() && d.destroyed == 1 && !d.unsafe_retirement,
            "collection retry lost ownership");
  }
  for (unsigned failure = 0; failure < 3; ++failure) {
    ModelDevice d;
    RenderGraph g;
    Fill(g, d, 4, [failure](std::size_t i) {
      if (failure == 0 && (i == 1 || i == 3))
        throw std::runtime_error(i == 1 ? "first callback" : "later callback");
    });
    if (failure == 1)
      d.fail_before = 2;
    if (failure == 2)
      d.fail_after = 2;
    const auto error = Reject([&] { (void)g.ExecuteDeferred(d, Parallel(jobs)); });
    Require(failure != 0 || error == "first callback", "callback error selection changed");
    Require(d.submitted.size() == (failure == 0   ? 0U
                                   : failure == 1 ? 2U
                                                  : 3U) &&
                d.created == 4 && d.destroyed == 4 && d.pending.empty() && d.live_lists == 0 &&
                !d.unsafe_retirement,
            "failed cohort leaked, submitted invalid siblings or retired in-flight commands");
  }
  for (unsigned scenario = 0; scenario < 3; ++scenario) {
    ModelDevice d;
    core::CancellationSource source;
    RenderGraph g;
    Fill(g, d, scenario == 1 ? 8 : 4);
    auto options = Parallel(jobs);
    options.cancellation = source.Token();
    if (scenario == 0)
      source.Cancel();
    else
      d.on_submit = [&] { source.Cancel(); };
    if (scenario == 2) {
      auto ticket = g.ExecuteDeferred(d, options);
      Require(d.submitted.size() == 4 && d.waits.empty() && d.destroyed == 0,
              "late cancellation interrupted an accepted final cohort");
      ticket.Wait();
    } else {
      bool cancelled = false;
      try {
        (void)g.ExecuteDeferred(d, options);
      } catch (const renderer::RenderGraphCancelled &) {
        cancelled = true;
      }
      Require(cancelled && d.submitted.size() == (scenario == 0 ? 0U : 4U) &&
                  d.callbacks == (scenario == 0 ? 0U : 4U),
              "cancellation recorded or submitted later cohorts");
      if (!scenario)
        Require(d.created == 0 && d.allocated_lists == 0 && d.idle == 0,
                "pre-cancelled execution performed device work");
    }
    Require(d.pending.empty() && d.destroyed == d.created && !d.unsafe_retirement,
            "cancelled ownership retired before completion");
  }
  {
    ModelDevice d;
    d.enabled = false;
    RenderGraph g;
    Fill(g, d, 1);
    Reject([&] { (void)g.ExecuteDeferred(d); });
    Require(d.created == 0 && d.allocated_lists == 0 && d.callbacks == 0 && d.idle == 0,
            "unsupported mode silently fell back or performed work");
    d.enabled = true;
    auto invalid = Parallel(jobs);
    invalid.max_parallel_passes = 0;
    Reject([&] { (void)g.ExecuteDeferred(d, invalid); });
    Require(d.created == 0 && d.idle == 0, "invalid option performed work");
    g.Execute(d, Parallel(jobs));
    Require(d.legacy == 1 && d.pending.empty() && d.destroyed == 1 &&
                g.GetStatistics().completed_pass_count == 1 &&
                g.GetStatistics().deferred_pass_count == 0,
            "legacy Execute opted into deferred ownership");
  }
  {
    ModelDevice d;
    RenderGraph g;
    g.Compile();
    auto ticket = g.ExecuteDeferred(d);
    Require(!ticket.Submission() && ticket.Ready() && ticket.Collect() && d.created == 0 &&
                d.idle == 0,
            "empty graph allocated or waited");
  }
  {
    core::JobSystem many{65};
    many.Start();
    ModelDevice d;
    RenderGraph g;
    Fill(g, d, 65);
    auto options = Parallel(many);
    options.max_parallel_passes = 100;
    auto ticket = g.ExecuteDeferred(d, options);
    Require(d.peak_pending == 64 && d.waits == std::vector<std::uint64_t>{64} &&
                g.GetStatistics().max_parallel_batch_size == 64 &&
                g.GetStatistics().deferred_pass_count == 1,
            "graph exceeded fixed native ownership capacity");
    ticket.Wait();
    many.Stop();
    Require(d.destroyed == 65 && d.retired == 65 && !d.unsafe_retirement,
            "capacity wave retirement");
  }
  jobs.Stop();
  std::cout
      << "GRAPH_OWNED_MODEL cohorts=1 prefix_wait=1 pending_owner=1 graph_teardown=1 collect=1 "
         "move=1 retry=1 destructor=1 quarantine=1 errors=1 cancellation=1 default_sync=1 "
         "cap64=1\n";
}

void OrderedModel() {
  core::JobSystem jobs{4};
  jobs.Start();
  auto options = Parallel(jobs);
  options.dependency_completion = RenderGraph::DependencyCompletion::GpuOrdered;
  // Every predecessor is still pending when its dependent callback records. Exact64 boundary,
  // graph teardown, move, nonblocking collection and final native completion authorize release.
  for (const bool parallel : {false, true}) {
    ModelDevice d;
    RenderGraphExecution ticket;
    {
      RenderGraph g;
      Fill(g, d, 64, [&](std::size_t) {
        Require(d.completed == 0 && d.waits.empty(), "GPU ordered dependency forced CPU wait");
      });
      for (std::size_t i = 4; i < 64; ++i)
        g.AddDependency(i - 4, i);
      g.Compile();
      auto selected = options;
      if (!parallel)
        selected.recording_mode = RenderGraph::RecordingMode::Serial;
      ticket = g.ExecuteDeferred(d, selected);
      const auto s = g.GetStatistics();
      Require(s.submitted_pass_count == 64 && s.completed_pass_count == 0 &&
                  s.deferred_pass_count == 64 && d.peak_pending == 64 && d.idle == 0 &&
                  d.waits.empty(),
              "bounded GPU ordered DAG accounting");
    }
    auto moved = std::move(ticket);
    Require(!ticket.Submission() && !moved.Ready() && !moved.Collect() && d.destroyed == 0,
            "pending ordered DAG retired before final completion");
    d.completed = 63;
    Require(!moved.Collect() && d.destroyed == 0, "prefix completion freed DAG transients");
    d.completed = 64;
    d.fail_collect = 1;
    Reject([&] { (void)moved.Collect(); });
    Require(d.destroyed == 0 && moved.Collect() && moved.Collect() && d.destroyed == 64 &&
                d.retired == 64 && !d.unsafe_retirement && d.waits.empty(),
            "completed ordered DAG collection retry/idempotence");
  }
  {
    ModelDevice d;
    RenderGraph first;
    Fill(first, d, 64);
    auto pending = first.ExecuteDeferred(d, options);
    RenderGraph second;
    Fill(second, d, 1);
    Reject([&] { (void)second.ExecuteDeferred(d, options); });
    Require(d.submitted.size() == 64 && d.destroyed == 1 && d.pending.empty() && d.waits.empty() &&
                d.legacy == 0 && pending.Ready() && pending.Collect() && d.destroyed == 65 &&
                !d.unsafe_retirement,
            "shared device capacity pressure fell back, waited or lost the first owner");
  }
  // Admission failures happen before allocations/callbacks, even when fallback could succeed.
  for (unsigned refusal = 0; refusal < 6; ++refusal) {
    ModelDevice d;
    RenderGraph g;
    Fill(g, d, refusal == 2 ? 65 : 1);
    auto invalid = options;
    if (refusal == 0)
      d.ordered_enabled = false;
    if (refusal == 1)
      d.enabled = false;
    if (refusal == 3)
      invalid.dependency_completion = static_cast<RenderGraph::DependencyCompletion>(255);
    if (refusal == 4) {
      RenderGraph::PassDescriptor copy;
      copy.name = "unadmitted copy queue";
      copy.queue = rhi::QueueType::Copy;
      copy.execute = [](auto &, auto) {};
      (void)g.AddPass(std::move(copy));
      g.Compile();
    }
    Reject([&] {
      if (refusal == 5)
        g.Execute(d, invalid);
      else
        (void)g.ExecuteDeferred(d, invalid);
    });
    Require(d.created == 0 && d.callbacks == 0 && d.submitted.empty() && d.idle == 0 &&
                d.waits.empty(),
            "unadmitted ordered DAG performed work");
  }
  {
    ModelDevice d;
    RenderGraph g;
    Fill(g, d, 4);
    core::CancellationSource source;
    auto selected = options;
    selected.cancellation = source.Token();
    source.Cancel();
    Reject([&] { (void)g.ExecuteDeferred(d, selected); });
    Require(d.created == 0 && d.idle == 0, "pre-cancelled ordered graph performed work");
  }
  // A callback/cancellation/partial submit failure after acceptance drains accepted prefixes.
  for (unsigned failure = 0; failure < 4; ++failure) {
    ModelDevice d;
    RenderGraph g;
    core::CancellationSource source;
    auto selected = options;
    selected.cancellation = source.Token();
    Fill(g, d, 8, [&](std::size_t i) {
      if (failure == 0 && i == 4)
        throw std::runtime_error("ordered dependent callback failure");
    });
    for (std::size_t i = 0; i < 4; ++i)
      g.AddDependency(i, i + 4);
    g.Compile();
    if (failure == 1)
      d.on_submit = [&] { source.Cancel(); };
    if (failure == 2)
      d.fail_before = 5;
    if (failure == 3)
      d.fail_after = 5;
    Reject([&] { (void)g.ExecuteDeferred(d, selected); });
    Require(d.submitted.size() == (failure < 2    ? 4U
                                   : failure == 2 ? 5U
                                                  : 6U) &&
                d.destroyed == 8 && d.pending.empty() && !d.unsafe_retirement && d.idle > 0,
            "failed ordered DAG did not join/drain accepted prefix");
  }
  jobs.Stop();
  std::cout << "GRAPH_GPU_ORDERED_MODEL cap64=1 admission=1 no_prefix_wait=1 dependencies=1 "
               "serial_parallel=1 lifetime=1 retry=1 cancellation=1 errors=1 default_preserved=1\n";
}

std::vector<std::byte> NativeRun(bool deferred, bool parallel, bool timeline = false,
                                 bool gpu_ordered = false) {
#if defined(_WIN32)
  constexpr auto backend = rhi::Backend::Direct3D12;
#elif defined(__APPLE__)
  constexpr auto backend = rhi::Backend::Metal;
#else
  constexpr auto backend = rhi::Backend::Vulkan;
#endif
  rhi::DeviceCreationOptions creation;
  creation.enable_owned_deferred_submission = deferred;
  creation.enable_native_submission_timeline = timeline && deferred;
  creation.enable_recording_resource_reuse = true;
  if constexpr (backend == rhi::Backend::Direct3D12)
    creation.d3d12_adapter_policy = rhi::D3D12AdapterPolicy::Software;
  auto device = rhi::CreateDeviceWithOptions(backend, creation);
  Require(device && !device->Capabilities().validation_only &&
              device->Capabilities().owned_deferred_submission_enabled == deferred,
          "actual explicitly admitted native graph backend");
  if constexpr (backend != rhi::Backend::Metal)
    Require(device->Capabilities().software_device, "actual cloud software native GPU");
  const auto pipeline = device->CreatePipeline({1, 1, Descriptor.format, "owned graph triangle"});
  std::array<rhi::TextureHandle, 12> imported{};
  std::array<rhi::TextureHandle, 24> transient{};
  for (auto &target : imported)
    target = device->CreateTexture(Descriptor);
  core::JobSystem jobs{4};
  jobs.Start();
  RenderGraphExecution ticket;
  RenderGraph::Statistics statistics;
  {
    RenderGraph graph;
    std::array<renderer::GraphTexture, 12> outputs{};
    for (std::size_t i = 0; i < outputs.size(); ++i)
      outputs[i] = graph.ImportTexture(imported[i], Descriptor);
    for (std::size_t i = 0; i < transient.size(); ++i) {
      const auto scratch = graph.CreateTransientTexture(Descriptor);
      const auto output = outputs[i % outputs.size()];
      RenderGraph::PassDescriptor pass;
      pass.name = "native owning color cohort";
      pass.writes = {{scratch, rhi::ResourceState::RenderTarget},
                     {output, rhi::ResourceState::RenderTarget}};
      pass.allow_parallel_recording = true;
      pass.execute = [&, i, scratch, output](rhi::CommandList &commands,
                                             std::span<const rhi::TextureHandle> textures) {
        transient[i] = textures[scratch.id];
        for (auto target : {textures[scratch.id], textures[output.id]}) {
          commands.BeginRendering({target, Descriptor.width, Descriptor.height});
          commands.BindPipeline(pipeline);
          commands.Draw(3);
          commands.EndRendering();
        }
      };
      (void)graph.AddPass(std::move(pass));
    }
    graph.Compile();
    auto options = parallel ? Parallel(jobs) : RenderGraph::ExecutionOptions{};
    if (gpu_ordered)
      options.dependency_completion = RenderGraph::DependencyCompletion::GpuOrdered;
    if (deferred)
      ticket = graph.ExecuteDeferred(*device, options);
    else
      graph.Execute(*device, options);
    statistics = graph.GetStatistics();
  } // The execution owner must not reference its graph or recording callbacks.
  Require(statistics.submitted_pass_count == 24 && device->Diagnostics().readbacks == 0 &&
              device->Diagnostics().draw_calls == 48,
          "actual two-scope draws with no production readback");
  if (deferred) {
    Require(ticket.Submission() > 0 &&
                statistics.deferred_pass_count == (gpu_ordered ? 24U
                                                   : parallel  ? 4U
                                                               : 1U) &&
                statistics.completed_pass_count == (gpu_ordered ? 0U
                                                    : parallel  ? 20U
                                                                : 23U) &&
                device->Diagnostics().owned_deferred_submissions == 24 &&
                device->Diagnostics().synchronous_submission_waits == 0,
            "actual graph submitted owned cohorts without synchronous Submit waits");
    if (gpu_ordered)
      Require(device->Capabilities().gpu_ordered_owned_dependencies &&
                  device->Diagnostics().native_timeline_wait_requests == 0,
              "GPU ordered graph performed an implicit native timeline wait");
    // These abandoned probes record no GPU work. They prove the graph-created images remain
    // valid after graph teardown, even when a fast software GPU already finished its last fence.
    for (auto target : transient) {
      auto commands = device->CreateCommandList(rhi::QueueType::Graphics);
      commands->Transition(
          {target, rhi::ResourceState::RenderTarget, rhi::ResourceState::ShaderRead});
    }
    ticket.Wait();
    Require(ticket.Ready() && ticket.Collect() &&
                device->Diagnostics().owned_deferred_retirements == 24 &&
                device->Diagnostics().owned_deferred_pending == 0,
            "actual completed graph commands did not retire before transient images");
  } else {
    Require(statistics.completed_pass_count == 24 && !statistics.deferred_pass_count &&
                device->Diagnostics().owned_deferred_submissions == 0 &&
                device->Diagnostics().synchronous_submission_waits == 24,
            "native serial reference changed default synchronous behavior");
  }
  for (auto target : transient)
    Reject([&] { device->DestroyTexture(target); }); // Already released by the owning execution.
  std::vector<std::byte> pixels(imported.size() * Descriptor.width * Descriptor.height * 4);
  const auto size = Descriptor.width * Descriptor.height * 4;
  for (std::size_t i = 0; i < imported.size(); ++i)
    device->ReadTextureForTesting(imported[i], std::span(pixels).subspan(i * size, size));
  bool colored = false;
  for (std::size_t i = 0; i < pixels.size(); i += 4) {
    Require(pixels[i + 3] == std::byte{255}, "native reference alpha/canary coverage");
    colored |=
        pixels[i] != std::byte{} || pixels[i + 1] != std::byte{} || pixels[i + 2] != std::byte{};
  }
  Require(colored, "empty native triangle output cannot establish graph output preservation");
  if (timeline && deferred) {
    const auto expected =
        backend == rhi::Backend::Vulkan       ? rhi::NativeSubmissionTimeline::VulkanSemaphore
        : backend == rhi::Backend::Direct3D12 ? rhi::NativeSubmissionTimeline::D3D12Fence
                                              : rhi::NativeSubmissionTimeline::MetalSharedEvent;
    const auto observed = device->Diagnostics();
    Require(device->Capabilities().native_submission_timeline_enabled &&
                observed.native_submission_timeline == expected &&
                observed.native_timeline_signals >= 24 && observed.native_timeline_queries > 0 &&
                observed.native_timeline_wait_requests > 0,
            "actual graph consumes native timeline signal/query/explicit waits");
  }
  jobs.Stop();
  for (auto target : imported)
    device->DestroyTexture(target);
  device->DestroyPipeline(pipeline);
  return pixels;
}
void Native(bool timeline = false, bool gpu_ordered = false) {
  const auto synchronous = NativeRun(false, false);
  const auto serial_owned = NativeRun(true, false, timeline, gpu_ordered);
  const auto parallel_owned = NativeRun(true, true, timeline, gpu_ordered);
  Require(synchronous == serial_owned && synchronous == parallel_owned,
          "every actual owned graph pixel must match the ordinary synchronous native reference");
  if (gpu_ordered) {
    std::cout << "GRAPH_GPU_ORDERED_NATIVE lists=72 draws=144 compared_bytes=24576 "
                 "no_prefix_wait=1 serial_parallel=1 actual_pixels=1 graph_teardown=1 "
                 "transient_release=1 default_sync=1\n";
    return;
  }
  if (timeline) {
    std::cout << "GRAPH_NATIVE_TIMELINE lists=72 draws=144 compared_bytes=24576 same_authority=1 "
                 "owned_serial=1 owned_parallel=1 actual_pixels=1 graph_teardown=1 "
                 "transient_release=1 no_submit_wait=1 default_sync=1\n";
    return;
  }
  std::cout
      << "GRAPH_OWNED_NATIVE lists=72 draws=144 compared_bytes=24576 owned_serial=1 "
         "owned_parallel=1 "
         "actual_pixels=1 graph_teardown=1 transient_release=1 no_submit_wait=1 default_sync=1\n";
}
} // namespace
int main(int argc, char **argv) {
  try {
    Require(argc == 1 || (argc == 2 && (std::string_view(argv[1]) == "--native" ||
                                        std::string_view(argv[1]) == "--timeline" ||
                                        std::string_view(argv[1]) == "--ordered" ||
                                        std::string_view(argv[1]) == "--ordered-model")),
            "known mode");
    if (argc == 2 && std::string_view(argv[1]) == "--ordered-model") {
      Model();
      OrderedModel();
    } else if (argc == 2)
      Native(std::string_view(argv[1]) != "--native", std::string_view(argv[1]) == "--ordered");
    else
      Model();
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
  return 0;
}
