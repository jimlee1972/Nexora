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
    c.texture_heap_aliasing = heap_enabled;
    c.independent_graphics_recording = true;
    return c;
  }
  rhi::TextureHandle CreateTexture(const rhi::TextureDescriptor &d) override {
    if (created - destroyed >= resident_limit)
      throw rhi::GpuBudgetExceeded{};
    if (created == fail_create_at)
      throw std::runtime_error("texture allocation failure");
    ++created;
    last_created = inner->CreateTexture(d);
    return last_created;
  }
  bool heap_enabled{};
  std::size_t heap_roots{}, heap_children{};
  rhi::TextureHandle CreateHeapTexture(const rhi::TextureDescriptor &desc,
                                       rhi::TextureHandle root) override {
    if (root.IsValid())
      ++heap_children;
    else
      ++heap_roots;
    return CreateTexture(desc);
  }
  rhi::TextureHandle retired_move{};
  void RetireTexture(rhi::TextureHandle h) override {
    if (h == memory.pending_texture) {
      Require(!retired_move.IsValid(), "duplicate move retirement");
      retired_move = h;
    } else
      DestroyTexture(h);
  }
  void DestroyTexture(rhi::TextureHandle h) override {
    Require(h != memory.pending_texture, "destroyed moving image");
    Require(active == 0 && last_use[Key(h)] <= completed,
            "transient released before workers/native consumers finished");
    if (fail_destroy) {
      --fail_destroy;
      throw std::runtime_error("texture destruction failure");
    }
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
  unsigned fail_wait{}, fail_idle{}, fail_collect{}, fail_destroy{};
  std::size_t maintenanceCalls{}, idleCandidates{};
  rhi::GpuMemoryStep MaintainIdleTextures(std::span<const rhi::TextureHandle> candidates,
                                          rhi::GpuMemoryMaintenance policy) override {
    Require(policy.microseconds == 250 && policy.fragmentation_percent == 20, "pool policy");
    ++maintenanceCalls;
    idleCandidates = candidates.size();
    return rhi::GpuMemoryStep::Idle;
  }
  rhi::GpuMemoryStatistics memory{};
  rhi::GpuMemoryStatistics GpuMemoryUsage() const override { return memory; }
  std::size_t resident_limit{SIZE_MAX};
  std::size_t fail_create_at{static_cast<std::size_t>(-1)};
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
  unsigned arrived{}, required{4};
  void Meet() {
    std::unique_lock lock(mutex);
    ++arrived;
    condition.notify_all();
    Require(condition.wait_for(lock, std::chrono::seconds(5), [&] { return arrived == required; }),
            "independent callbacks did not overlap");
  }
};
void Fill(RenderGraph &g, ModelDevice &d, std::size_t count,
          std::function<void(std::size_t)> hook = {},
          std::function<void(std::size_t, rhi::TextureHandle)> texture_hook = {}) {
  for (std::size_t i = 0; i < count; ++i) {
    const auto target = g.CreateTransientTexture(Descriptor);
    RenderGraph::PassDescriptor p;
    p.name = "owning color cohort";
    p.writes = {{target, rhi::ResourceState::RenderTarget}};
    p.allow_parallel_recording = true;
    p.execute = [&, i, target, hook, texture_hook](rhi::CommandList &c,
                                                   std::span<const rhi::TextureHandle> textures) {
      Active active(d);
      auto &commands = dynamic_cast<ModelDevice::Commands &>(c);
      commands.marker = i;
      if (texture_hook)
        texture_hook(i, textures[target.id]);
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

void PoolModel() {
  using Pool = renderer::RenderGraphTexturePool;
  RenderGraph::ExecutionOptions options;
  options.dependency_completion = RenderGraph::DependencyCompletion::GpuOrdered;
  {
    ModelDevice d;
    {
      Pool pool{d};
      options.transient_pool = &pool;
      RenderGraph g;
      Fill(g, d, 1);
      auto pending = g.ExecuteDeferred(d, options);
      pending.Wait();
      d.memory.pending_texture = d.last_created;
      Require(!pool.Trim(), "explicit trim retired moving texture");
    }
    Require(d.retired_move == d.last_created && d.retired_move.IsValid() && !d.destroyed && !d.idle,
            "pool teardown failed to transfer a moving image without waiting");
    d.memory.pending_texture = {};
    d.DestroyTexture(d.retired_move);
  }
  {
    ModelDevice d;
    d.resident_limit = 1;
    Pool pool{d, {4, 4096}};
    options.transient_pool = &pool;
    RenderGraph first, second;
    Fill(first, d, 1);
    auto pending = first.ExecuteDeferred(d, options);
    auto desc = Descriptor;
    desc.width = 8;
    auto target = second.CreateTransientTexture(desc);
    RenderGraph::PassDescriptor pass;
    pass.name = "pressure";
    pass.writes = {{target, rhi::ResourceState::RenderTarget}};
    pass.execute = [=](rhi::CommandList &c, std::span<const rhi::TextureHandle> textures) {
      c.BeginRendering({textures[target.id], desc.width, desc.height});
      c.EndRendering();
    };
    (void)second.AddPass(std::move(pass));
    second.Compile();
    Reject([&] { (void)second.ExecuteDeferred(d, options); });
    Require(!d.destroyed, "pressure evicted leased texture");
    pending.Wait();
    d.memory.pending_texture = d.last_created;
    Require(pool.Trim() == 0, "trim touched moving texture");
    Reject([&] { (void)first.ExecuteDeferred(d, options); });
    Reject([&] { (void)second.ExecuteDeferred(d, options); });
    Require(!d.destroyed, "pressure released moving texture");
    d.memory.pending_texture = {};
    auto retry = second.ExecuteDeferred(d, options);
    retry.Wait();
    Require(d.destroyed == 1 && d.created == 2 && pool.GetStatistics().cached_textures == 1,
            "pressure failed to evict idle texture and retry");
  }
  {
    ModelDevice d;
    Pool pool{d, {4, 4096}};
    options.transient_pool = &pool;
    RenderGraph first;
    Fill(first, d, 4);
    auto pending = first.ExecuteDeferred(d, options);
    Require(d.maintenanceCalls == 1 && !d.idleCandidates, "pool offered leased handles");
    Require(!pending.Collect() && pool.GetStatistics().leased_textures == 4 && pool.Trim() == 0,
            "pool reused or trimmed pending textures");
    RenderGraph second;
    Fill(second, d, 1);
    Reject([&] { (void)second.ExecuteDeferred(d, options); });
    Require(d.created == 4 && d.destroyed == 0 && pool.GetStatistics().leased_textures == 4,
            "capacity failure reused a completed but uncollected execution lease");
    d.fail_collect = 1;
    Reject([&] { (void)pending.Collect(); });
    Require(pool.GetStatistics().cached_textures == 0 && pending.Collect() &&
                pool.GetStatistics().cached_textures == 4,
            "pool collection retry lost leases");
    auto next = second.ExecuteDeferred(d, options);
    Require(d.maintenanceCalls == 2 && d.idleCandidates == 3, "idle pool candidate accounting");
    Require(pool.GetStatistics().cache_hits == 1 && d.created == 4 && d.destroyed == 0,
            "exact completed descriptor did not reuse its native allocation");
    next.Wait();
    Require(pool.GetStatistics().returned_textures == 5 && pool.Trim() == 4 && d.destroyed == 4,
            "pool return/trim accounting");
  }
  {
    ModelDevice d;
    Pool pool{d};
    options.transient_pool = &pool;
    RenderGraph g;
    Fill(g, d, 64);
    auto pending = g.ExecuteDeferred(d, options);
    d.completed = 63;
    Require(!pending.Collect() && pool.GetStatistics().leased_textures == 64,
            "prefix completion released pooled DAG resources");
    d.completed = 64;
    Require(pending.Collect() && pool.GetStatistics().cached_textures == 64 && pool.Trim() == 64,
            "exact64 pooled lease boundary");
  }
  {
    ModelDevice d;
    Pool pool{d, {2, 1024}};
    options.transient_pool = &pool;
    RenderGraph g;
    Fill(g, d, 1);
    auto pending = g.ExecuteDeferred(d, options);
    std::atomic<unsigned> refused{};
    std::thread foreign([&] {
      Reject([&] { (void)pool.GetStatistics(); });
      Reject([&] { (void)pool.Trim(); });
      Reject([&] { (void)g.ExecuteDeferred(d, options); });
      Reject([&] { (void)pending.Collect(); });
      Reject([&] { pending.Wait(); });
      Require(!pending.Ready(), "foreign pool poll entered native device");
      refused = 5;
    });
    foreign.join();
    Require(refused == 5 && d.idle == 0 && d.waits.empty(),
            "pool foreign thread performed RHI work");
    pending.Wait();
    d.fail_destroy = 1;
    Reject([&] { (void)pool.Trim(); });
    Require(pool.GetStatistics().resident_bytes == 1024 && pool.Trim() == 1,
            "failed trim lost cached resource/accounting");
  }
  {
    ModelDevice d;
    auto pool = std::make_unique<Pool>(d);
    options.transient_pool = pool.get();
    RenderGraphExecution pending;
    {
      RenderGraph g;
      Fill(g, d, 1);
      pending = g.ExecuteDeferred(d, options);
    }
    pool.reset();
    Require(d.destroyed == 0 && !pending.Ready(), "facade teardown destroyed a leased texture");
    pending.Wait();
    Require(d.destroyed == 1 && !d.unsafe_retirement, "closed pool did not retire completed lease");
  }
  for (unsigned failure = 0; failure < 5; ++failure) {
    ModelDevice d;
    core::CancellationSource source;
    Pool pool{d};
    options.transient_pool = &pool;
    auto selected = options;
    selected.cancellation = source.Token();
    RenderGraph g;
    Fill(g, d, 3, [failure](std::size_t i) {
      if (failure == 0 && i == 1)
        throw std::runtime_error("pooled callback failure");
    });
    if (failure == 1)
      d.fail_after = 1;
    if (failure == 2)
      d.fail_create_at = 1;
    if (failure == 3)
      source.Cancel();
    if (failure == 4)
      d.on_submit = [&] { source.Cancel(); };
    Reject([&] { (void)g.ExecuteDeferred(d, selected); });
    Require(pool.GetStatistics().resident_textures == 0 && d.pending.empty() &&
                d.created == d.destroyed && !d.unsafe_retirement,
            "failed pooled graph cached uncertain state or leaked completed resources");
  }
  {
    ModelDevice d;
    auto pool = std::make_unique<Pool>(d);
    options.transient_pool = pool.get();
    {
      RenderGraph g;
      Fill(g, d, 1);
      auto pending = g.ExecuteDeferred(d, options);
      d.fail_wait = d.fail_idle = 1;
    }
    Require(pool->GetStatistics().quarantined_textures == 1 && pool->Trim() == 0 &&
                d.destroyed == 0,
            "failed healthy drain recycled uncertain native resource");
    pool.reset();
    Require(d.destroyed == 0, "closed pool destroyed a quarantined lease");
    d.WaitIdle();
    d.DestroyTexture(d.last_created); // Model host device-loss teardown, outside pool recovery.
    Require(!d.unsafe_retirement, "quarantine teardown preceded native completion");
  }
  {
    ModelDevice d, foreign;
    for (const auto limits : {Pool::Limits{0, 1}, Pool::Limits{65, 1}, Pool::Limits{1, 0},
                              Pool::Limits{1, 256U * 1024U * 1024U + 1}})
      Reject([&] { Pool invalid{d, limits}; });
    Pool pool{d, {2, 1024}};
    options.transient_pool = &pool;
    RenderGraph g;
    Fill(g, d, 1);
    Reject([&] { (void)g.ExecuteDeferred(foreign, options); });
    Reject([&] { g.Execute(d, options); });
    auto pending = g.ExecuteDeferred(d, options);
    pending.Wait();
    RenderGraph alias;
    const auto imported = alias.ImportTexture(d.last_created, Descriptor);
    (void)imported;
    alias.Compile();
    Reject([&] { (void)alias.ExecuteDeferred(d, options); });
    for (unsigned invalid = 0; invalid < 7; ++invalid) {
      auto descriptor = Descriptor;
      if (invalid == 0)
        descriptor.width = 17; // Byte quota, exact descriptor key mismatch.
      if (invalid == 1)
        descriptor.width = 16385;
      if (invalid == 2)
        descriptor.format = rhi::TextureFormat::Depth32Float;
      if (invalid == 3)
        descriptor.initial_state = rhi::ResourceState::ShaderRead;
      if (invalid == 5)
        descriptor.format = rhi::TextureFormat::Bgra8Unorm;
      if (invalid == 6) {
        descriptor.width = 8;
        descriptor.height = 32;
      }
      RenderGraph bad;
      const auto target = bad.CreateTransientTexture(descriptor);
      RenderGraph::PassDescriptor p;
      p.name = "pool admission";
      if (invalid == 4)
        p.reads = {{target, rhi::ResourceState::ShaderRead}};
      else
        p.writes = {{target, rhi::ResourceState::RenderTarget}};
      p.execute = [](auto &, auto) {};
      (void)bad.AddPass(std::move(p));
      bad.Compile();
      Reject([&] { (void)bad.ExecuteDeferred(d, options); });
    }
    Require(d.created == 1 && pool.GetStatistics().cached_textures == 1 &&
                pool.GetStatistics().resident_bytes == 1024 && pool.Trim() == 1,
            "pool admission/byte quota modified existing cache");
  }
  std::cout << "GRAPH_TEXTURE_POOL_MODEL cap64=1 bytes=1 exact_key=1 pending_lease=1 collect=1 "
               "thread=1 facade=1 trim_retry=1 errors=1 quarantine=1 admission=1\n";
}

void LifetimeModel() {
  using Pool = renderer::RenderGraphTexturePool;
  core::JobSystem jobs{4};
  jobs.Start();
  auto options = Parallel(jobs);
  options.dependency_completion = RenderGraph::DependencyCompletion::GpuOrdered;
  {
    ModelDevice d;
    RenderGraph g;
    std::array<rhi::TextureHandle, 4> handles{};
    Fill(g, d, 4, {}, [&](auto i, auto h) { handles[i] = h; });
    auto selected = options;
    selected.alias_transient_heaps = true;
    Reject([&] { (void)g.ExecuteDeferred(d, selected); });
    Require(!d.created, "unsupported aliasing allocated textures");
    d.heap_enabled = true;
    auto pending = g.ExecuteDeferred(d, selected);
    Require(d.heap_roots == 1 && d.heap_children == 3 && !d.destroyed &&
                g.GetStatistics().aliased_texture_count == 3 &&
                !g.GetStatistics().parallel_recorded_pass_count,
            "alias slots or recording overlap");
    for (std::size_t i = 0; i < handles.size(); ++i)
      for (std::size_t j = 0; j < i; ++j)
        Require(handles[i] != handles[j], "alias textures must have separate handles");
    pending.Wait();
    Require(d.destroyed == 4, "alias retirement");
    Pool pool{d, {8, 8192}};
    selected.transient_pool = &pool;
    Reject([&] { (void)g.ExecuteDeferred(d, selected); });
  }
  options.reuse_transient_lifetimes = true;
  {
    ModelDevice d;
    Pool pool{d, {8, 8192}};
    options.transient_pool = &pool;
    RenderGraph g;
    std::array<rhi::TextureHandle, 8> handles{};
    Fill(g, d, 8, {}, [&](auto i, auto h) { handles[i] = h; });
    (void)g.CreateTransientTexture(Descriptor); // Unused logical ID does not consume a slot.
    g.Compile();
    auto pending = g.ExecuteDeferred(d, options);
    auto s = g.GetStatistics();
    Require(
        s.physical_transient_texture_count == 1 && s.reused_transient_lifetime_count == 7 &&
            s.parallel_recorded_pass_count == 0 && s.parallel_fallback_pass_count == 8 &&
            std::ranges::all_of(handles, [&](auto h) { return h == handles[0]; }) &&
            d.created == 1 && d.waits.empty() && !pending.Collect() && pool.Trim() == 0,
        "physical conflicts recorded together or nonoverlapping logical textures did not reuse");
    auto moved = std::move(pending);
    d.completed = d.last;
    d.fail_collect = 1;
    Reject([&] { (void)moved.Collect(); });
    Require(d.destroyed == 0 && moved.Collect() && pool.GetStatistics().cached_textures == 1,
            "shared physical owner collection retry/double release");
    auto ordinary = options;
    ordinary.reuse_transient_lifetimes = false;
    auto separate = g.ExecuteDeferred(d, ordinary);
    s = g.GetStatistics();
    std::vector<std::uint64_t> identities;
    for (auto h : handles)
      identities.push_back(Key(h));
    std::ranges::sort(identities);
    Require(std::unique(identities.begin(), identities.end()) == identities.end() &&
                s.physical_transient_texture_count == 8 && s.reused_transient_lifetime_count == 0,
            "reuse changed immutable compiled plan or default separate allocations");
    separate.Wait();
    Require(pool.Trim() == 8 && d.created == 8 && d.destroyed == 8 && !d.unsafe_retirement,
            "physical ownership survived toggling reuse/default execution");
  }
  {
    ModelDevice d;
    Pool pool{d, {2, 2048}};
    options.transient_pool = &pool;
    RenderGraph g;
    std::array<rhi::TextureHandle, 8> handles{};
    Gate pair;
    pair.required = 2;
    Fill(
        g, d, 8,
        [&](auto i) {
          if (i < 2)
            pair.Meet();
        },
        [&](auto i, auto h) { handles[i] = h; });
    RenderGraph::PassDescriptor late;
    late.name = "declared late reader extends first logical lifetime";
    late.reads = {{{0}, rhi::ResourceState::ShaderRead}};
    late.execute = [](auto &, auto) {};
    (void)g.AddPass(std::move(late));
    g.Compile();
    auto pending = g.ExecuteDeferred(d, options);
    const auto s = g.GetStatistics();
    Require(handles[0] != handles[1] &&
                std::all_of(handles.begin() + 1, handles.end(),
                            [&](auto h) { return h == handles[1]; }) &&
                s.physical_transient_texture_count == 2 && s.reused_transient_lifetime_count == 6 &&
                s.parallel_recorded_pass_count == 2 && s.max_parallel_batch_size == 2,
            "late read was overwritten or independent physical objects stopped recording together");
    pending.Wait();
    Require(pool.Trim() == 2 && !d.unsafe_retirement, "overlapping interval ownership");
  }
  {
    ModelDevice d;
    Pool pool{d, {1, 1024}};
    options.transient_pool = &pool;
    RenderGraph g;
    const auto later = g.CreateTransientTexture(Descriptor);
    const auto first = g.CreateTransientTexture(Descriptor);
    std::array<rhi::TextureHandle, 2> handles{};
    for (const auto target : {first, later}) {
      RenderGraph::PassDescriptor p;
      p.name = "creation order differs from first-use order";
      p.writes = {{target, rhi::ResourceState::RenderTarget}};
      p.execute = [&, target](auto &c, auto textures) {
        handles[target.id] = textures[target.id];
        c.BeginRendering({textures[target.id], 16, 16});
        c.EndRendering();
      };
      (void)g.AddPass(std::move(p));
    }
    g.Compile();
    auto pending = g.ExecuteDeferred(d, options);
    Require(handles[0].IsValid() && handles[0] == handles[1] && d.created == 1,
            "reversed logical IDs used an unallocated physical owner");
    pending.Wait();
    Require(pool.Trim() == 1, "reversed creation order released twice");
  }
  for (unsigned key = 0; key < 3; ++key) {
    ModelDevice d;
    Pool pool{d};
    options.transient_pool = &pool;
    RenderGraph g;
    auto different = Descriptor;
    if (key == 0)
      different.width = 17;
    if (key == 1)
      different.height = 17;
    if (key == 2)
      different.format = rhi::TextureFormat::Bgra8Unorm;
    for (const auto &descriptor : {Descriptor, different}) {
      const auto target = g.CreateTransientTexture(descriptor);
      RenderGraph::PassDescriptor p;
      p.name = "incompatible lifetime key";
      p.writes = {{target, rhi::ResourceState::RenderTarget}};
      p.execute = [target, descriptor](auto &c, auto textures) {
        c.BeginRendering({textures[target.id], descriptor.width, descriptor.height});
        c.EndRendering();
      };
      (void)g.AddPass(std::move(p));
    }
    g.Compile();
    auto pending = g.ExecuteDeferred(d, options);
    Require(g.GetStatistics().physical_transient_texture_count == 2 &&
                g.GetStatistics().reused_transient_lifetime_count == 0,
            "incompatible physical descriptors shared a slot");
    pending.Wait();
    Require(pool.Trim() == 2, "incompatible descriptor retirement");
  }
  for (unsigned failure = 0; failure < 3; ++failure) {
    ModelDevice d;
    core::CancellationSource source;
    Pool pool{d};
    auto selected = options;
    selected.transient_pool = &pool;
    selected.cancellation = source.Token();
    RenderGraph g;
    Fill(g, d, 8, [failure](auto i) {
      if (failure == 0 && i == 3)
        throw std::runtime_error("reused callback failure");
    });
    if (failure == 1)
      d.fail_after = 2;
    if (failure == 2)
      d.on_submit = [&] { source.Cancel(); };
    Reject([&] { (void)g.ExecuteDeferred(d, selected); });
    Require(d.created == 1 && d.destroyed == 1 && d.pending.empty() &&
                pool.GetStatistics().resident_textures == 0 && !d.unsafe_retirement,
            "failed reused graph did not discard exactly one completed physical owner");
  }
  {
    ModelDevice d;
    Pool pool{d};
    auto selected = options;
    selected.transient_pool = &pool;
    selected.dependency_completion = RenderGraph::DependencyCompletion::CpuWait;
    RenderGraph g;
    Fill(g, d, 8, [&](auto i) { Require(d.completed >= i, "CpuWait callback contract changed"); });
    auto pending = g.ExecuteDeferred(d, selected);
    Require(g.GetStatistics().completed_pass_count == 7 && d.created == 1,
            "reused CpuWait graph failed to preserve completion contract");
    pending.Wait();
    Require(pool.Trim() == 1, "CpuWait reused owner retirement");
  }
  {
    ModelDevice d;
    auto pool = std::make_unique<Pool>(d);
    auto selected = options;
    selected.transient_pool = pool.get();
    {
      RenderGraph g;
      Fill(g, d, 8);
      auto pending = g.ExecuteDeferred(d, selected);
      d.fail_wait = d.fail_idle = 1;
    }
    Require(pool->GetStatistics().quarantined_textures == 1 &&
                pool->GetStatistics().leased_textures == 1 && d.destroyed == 0,
            "logical aliases duplicated or released a quarantined physical owner");
    pool.reset();
    d.WaitIdle();
    d.DestroyTexture(d.last_created); // Host-only model recovery after the pool is gone.
    Require(d.destroyed == 1 && !d.unsafe_retirement, "quarantined shared physical teardown");
  }
  {
    ModelDevice d;
    RenderGraph g;
    Fill(g, d, 1);
    auto selected = options;
    selected.transient_pool = nullptr;
    Reject([&] { (void)g.ExecuteDeferred(d, selected); });
    Require(d.created == 0 && d.idle == 0, "unadmitted lifetime reuse performed work");
  }
  jobs.Stop();
  std::cout << "GRAPH_TRANSIENT_LIFETIME_MODEL intervals=1 overlap=1 exact_key=1 reversed_ids=1 "
               "physical_conflicts=1 independent_workers=1 unique_owner=1 collect_retry=1 "
               "errors_cancel=1 cpu_wait=1 quarantine=1 immutable_default=1 unused=1\n";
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
std::vector<std::byte> PoolNativeRun(bool pooled, bool parallel) {
#if defined(_WIN32)
  constexpr auto backend = rhi::Backend::Direct3D12;
#elif defined(__APPLE__)
  constexpr auto backend = rhi::Backend::Metal;
#else
  constexpr auto backend = rhi::Backend::Vulkan;
#endif
  rhi::DeviceCreationOptions creation;
  creation.enable_owned_deferred_submission = pooled;
  creation.enable_native_submission_timeline = pooled;
  if constexpr (backend == rhi::Backend::Direct3D12)
    creation.d3d12_adapter_policy = rhi::D3D12AdapterPolicy::Software;
  auto device = rhi::CreateDeviceWithOptions(backend, creation);
  Require(device && !device->Capabilities().validation_only, "actual native texture pool backend");
  if constexpr (backend != rhi::Backend::Metal)
    Require(device->Capabilities().software_device, "actual cloud software texture pool backend");
  const auto pipeline = device->CreatePipeline({1, 1, Descriptor.format, "pooled target triangle"});
  auto pool = pooled ? std::make_unique<renderer::RenderGraphTexturePool>(
                           *device, renderer::RenderGraphTexturePool::Limits{4, 4096})
                     : nullptr;
  core::JobSystem jobs{4};
  jobs.Start();
  std::array<rhi::TextureHandle, 4> previous{};
  std::vector<std::byte> pixels(8 * 4096);
  for (std::size_t frame = 0; frame < 8; ++frame) {
    std::array<rhi::TextureHandle, 4> physical{};
    RenderGraphExecution pending;
    RenderGraph::Statistics statistics;
    const auto waits_before = device->Diagnostics().native_timeline_wait_requests;
    {
      RenderGraph graph;
      Gate gate;
      std::array<renderer::GraphTexture, 4> targets{};
      auto descriptor = Descriptor;
      descriptor.debug_name = "pool frame " + std::to_string(frame); // Hints do not affect keys.
      for (std::size_t i = 0; i < targets.size(); ++i) {
        if (!pooled)
          physical[i] = device->CreateTexture(descriptor);
        targets[i] = pooled ? graph.CreateTransientTexture(descriptor)
                            : graph.ImportTexture(physical[i], descriptor);
        const auto target = targets[i];
        RenderGraph::PassDescriptor pass;
        pass.name = "pooled color write";
        pass.writes = {{target, rhi::ResourceState::RenderTarget}};
        pass.allow_parallel_recording = true;
        pass.execute = [&, i, target](auto &commands, auto textures) {
          if (parallel)
            gate.Meet();
          physical[i] = textures[target.id];
          commands.BeginRendering({physical[i], Descriptor.width, Descriptor.height});
          commands.BindPipeline(pipeline);
          if ((frame + i) % 2 == 0)
            commands.Draw(3);
          commands.EndRendering();
        };
        (void)graph.AddPass(std::move(pass));
      }
      for (const auto target : targets) {
        RenderGraph::PassDescriptor pass;
        pass.name = "pooled final shader-read state";
        pass.reads = {{target, rhi::ResourceState::ShaderRead}};
        pass.execute = [](auto &, auto) {};
        (void)graph.AddPass(std::move(pass));
      }
      graph.Compile();
      auto options = parallel ? Parallel(jobs) : RenderGraph::ExecutionOptions{};
      options.transient_pool = pool.get();
      if (pooled) {
        options.dependency_completion = RenderGraph::DependencyCompletion::GpuOrdered;
        pending = graph.ExecuteDeferred(*device, options);
      } else
        graph.Execute(*device, options);
      statistics = graph.GetStatistics();
    }
    Require(device->Diagnostics().readbacks == frame * 4 && statistics.submitted_pass_count == 8,
            "pool graph performed production readback or lost a state pass");
    if (pooled) {
      Require(statistics.deferred_pass_count == 8 && statistics.completed_pass_count == 0 &&
                  device->Diagnostics().native_timeline_wait_requests == waits_before &&
                  pool->GetStatistics().leased_textures == 4 && pool->Trim() == 0,
              "pool waited implicitly or returned resources before owning collection");
      if (frame)
        Require(previous == physical, "completed pool did not reuse exact native image handles");
      pending.Wait();
      Require(pending.Collect() && pool->GetStatistics().cached_textures == 4 &&
                  pool->GetStatistics().resident_bytes == 4096,
              "completed native pool owner did not return all resources");
    }
    // Test-only borrowed probes; ReadTextureForTesting restores native/logical state. Production
    // callers must not retain or mutate callback handles after returning them to the pool.
    for (std::size_t i = 0; i < physical.size(); ++i)
      device->ReadTextureForTesting(physical[i],
                                    std::span(pixels).subspan(frame * 4096 + i * 1024, 1024));
    previous = physical;
    if (!pooled)
      for (const auto target : physical)
        device->DestroyTexture(target);
  }
  const auto diagnostics = device->Diagnostics();
  Require(diagnostics.draw_calls == 16 && diagnostics.submitted_command_lists == 64 &&
              diagnostics.validation_errors == 0 &&
              diagnostics.synchronous_submission_waits == (pooled ? 0U : 64U),
          "native pool changed rendering/submission/default behavior");
  if (pooled) {
    const auto s = pool->GetStatistics();
    Require(s.created_textures == 4 && s.cache_hits == 28 && s.returned_textures == 32 &&
                s.leased_textures == 0 && diagnostics.owned_deferred_retirements == 64 &&
                diagnostics.owned_deferred_pending == 0 && pool->Trim() == 4 &&
                pool->GetStatistics().resident_bytes == 0,
            "native cache allocation/hit/return/trim ownership accounting");
  }
  Require(!std::equal(pixels.begin(), pixels.begin() + 4096, pixels.begin() + 7 * 4096),
          "frame-varying draw/clear pixels did not replace previously cached contents");
  jobs.Stop();
  pool.reset();
  device->DestroyPipeline(pipeline);
  return pixels;
}
void PoolNative() {
  const auto reference = PoolNativeRun(false, false);
  Require(reference == PoolNativeRun(true, false) && reference == PoolNativeRun(true, true),
          "every pooled native frame pixel must match its fresh ordinary reference");
  std::cout << "GRAPH_TEXTURE_POOL_NATIVE lists=192 draws=48 compared_bytes=65536 allocations=8 "
               "cache_hits=56 states=1 frame_pixels=1 owner_collect=1 trim=1 no_prefix_wait=1 "
               "default_off=1\n";
}

std::vector<std::byte> LifetimeNativeRun(bool reused, bool parallel, bool alias = false) {
#if defined(_WIN32)
  constexpr auto backend = rhi::Backend::Direct3D12;
#elif defined(__APPLE__)
  constexpr auto backend = rhi::Backend::Metal;
#else
  constexpr auto backend = rhi::Backend::Vulkan;
#endif
  rhi::DeviceCreationOptions creation;
  creation.enable_owned_deferred_submission = reused;
  creation.enable_native_submission_timeline = reused;
  creation.enable_native_queue_handoffs = alias && backend == rhi::Backend::Metal;
  if constexpr (backend == rhi::Backend::Direct3D12)
    creation.d3d12_adapter_policy = rhi::D3D12AdapterPolicy::Software;
  auto device = rhi::CreateDeviceWithOptions(backend, creation);
  Require(device && !device->Capabilities().validation_only, "actual native lifetime backend");
  if constexpr (backend != rhi::Backend::Metal)
    Require(device->Capabilities().software_device, "actual native software lifetime backend");
  const auto pipeline = device->CreatePipeline({1, 1, Descriptor.format, "lifetime triangle"});
  auto pool = reused && !alias ? std::make_unique<renderer::RenderGraphTexturePool>(
                                     *device, renderer::RenderGraphTexturePool::Limits{2, 2048})
                               : nullptr;
  core::JobSystem jobs{4};
  jobs.Start();
  std::vector<std::byte> pixels(2 * 16384);
  for (std::size_t frame = 0; frame < 2; ++frame) {
    std::array<rhi::TextureHandle, 16> imported{}, scratch{};
    for (auto &target : imported)
      target = device->CreateTexture(Descriptor);
    RenderGraphExecution pending;
    RenderGraph::Statistics statistics;
    const auto before = device->Diagnostics();
    {
      RenderGraph graph;
      std::array<renderer::GraphTexture, 16> outputs{}, temporary{};
      for (std::size_t i = 0; i < outputs.size(); ++i)
        outputs[i] = graph.ImportTexture(imported[i], Descriptor);
      for (auto &target : temporary)
        target = graph.CreateTransientTexture(Descriptor);
      (void)graph.CreateTransientTexture(Descriptor); // Deliberately unused.
      for (std::size_t stage = 0; stage < 8; ++stage) {
        const std::array targets{temporary[stage * 2], temporary[stage * 2 + 1]};
        const std::array destination{outputs[stage * 2], outputs[stage * 2 + 1]};
        RenderGraph::PassDescriptor pass;
        pass.name = "two overlapping logical lifetimes per stage";
        pass.writes = {{targets[0], rhi::ResourceState::RenderTarget},
                       {targets[1], rhi::ResourceState::RenderTarget},
                       {destination[0], rhi::ResourceState::RenderTarget},
                       {destination[1], rhi::ResourceState::RenderTarget}};
        pass.allow_parallel_recording = true;
        pass.execute = [&, stage, targets, destination](auto &commands, auto textures) {
          for (std::size_t lane = 0; lane < 2; ++lane) {
            scratch[stage * 2 + lane] = textures[targets[lane].id];
            for (const auto target : {textures[targets[lane].id], textures[destination[lane].id]}) {
              commands.BeginRendering({target, 16, 16});
              commands.BindPipeline(pipeline);
              if ((frame + stage + lane) % 2 == 0)
                commands.Draw(3);
              commands.EndRendering();
            }
          }
        };
        (void)graph.AddPass(std::move(pass));
      }
      RenderGraph::PassDescriptor final;
      final.name = "last logical pair leaves physical ShaderRead state";
      final.reads = {{temporary[14], rhi::ResourceState::ShaderRead},
                     {temporary[15], rhi::ResourceState::ShaderRead}};
      final.execute = [](auto &, auto) {};
      (void)graph.AddPass(std::move(final));
      graph.Compile();
      auto options = parallel ? Parallel(jobs) : RenderGraph::ExecutionOptions{};
      options.transient_pool = pool.get();
      options.reuse_transient_lifetimes = reused && !alias;
      options.alias_transient_heaps = alias;
      if (reused) {
        options.dependency_completion = RenderGraph::DependencyCompletion::GpuOrdered;
        pending = graph.ExecuteDeferred(*device, options);
      } else
        graph.Execute(*device, options);
      statistics = graph.GetStatistics();
    }
    Require(statistics.submitted_pass_count == 9 &&
                statistics.physical_transient_texture_count == (reused && !alias ? 2U : 16U) &&
                statistics.reused_transient_lifetime_count == (reused && !alias ? 14U : 0U) &&
                device->Diagnostics().readbacks == before.readbacks,
            "lifetime plan used incorrect physical count or production readback");
    if (alias) {
      Require(statistics.transient_heap_count == 2 && statistics.aliased_texture_count == 14 &&
                  statistics.parallel_recorded_pass_count == 0 &&
                  statistics.deferred_pass_count == 9 &&
                  device->Diagnostics().native_timeline_wait_requests ==
                      before.native_timeline_wait_requests,
              "heap placement escaped lifetime intervals");
      for (std::size_t i = 0; i < scratch.size(); ++i)
        for (std::size_t j = 0; j < i; ++j)
          Require(scratch[i] != scratch[j], "placed textures used one object");
      // Inspect the final occupant of each heap before releasing the execution owner.
      device->WaitForSubmission(pending.Submission());
      for (std::size_t lane = 0; lane < 2; ++lane) {
        std::array<std::byte, 1024> actual{}, expected{};
        device->ReadTextureForTesting(scratch[14 + lane], actual);
        device->ReadTextureForTesting(imported[14 + lane], expected);
        Require(actual == expected, "placed texture pixels differ from committed output");
      }
      pending.Wait();
    } else if (reused) {
      Require(statistics.completed_pass_count == 0 && statistics.deferred_pass_count == 9 &&
                  device->Diagnostics().native_timeline_wait_requests ==
                      before.native_timeline_wait_requests &&
                  pool->GetStatistics().leased_textures == 2 && pool->Trim() == 0 &&
                  scratch[0] != scratch[1],
              "overlapping native lifetimes shared or retired early");
      for (std::size_t i = 0; i < scratch.size(); ++i)
        Require(scratch[i] == scratch[i % 2],
                "disjoint native lifetimes did not reuse exact handles");
      if (parallel)
        Require(statistics.parallel_recorded_pass_count == 0 &&
                    statistics.parallel_fallback_pass_count == 9,
                "physical aliases recorded in one parallel cohort");
      pending.Wait();
      Require(pending.Collect() && pool->GetStatistics().cached_textures == 2,
              "unique native lifetime owners were not returned once");
    }
    for (std::size_t i = 0; i < imported.size(); ++i)
      device->ReadTextureForTesting(imported[i],
                                    std::span(pixels).subspan(frame * 16384 + i * 1024, 1024));
    if (reused && !alias) {
      // Test-only pool-owned final-image probe; never retain callback handles in product code.
      std::array<std::byte, 1024> actual{};
      for (std::size_t lane = 0; lane < 2; ++lane) {
        device->ReadTextureForTesting(scratch[14 + lane], actual);
        const auto expected = std::span(pixels).subspan(frame * 16384 + (14 + lane) * 1024, 1024);
        Require(std::equal(actual.begin(), actual.end(), expected.begin()),
                "last shared physical pixels differ from their independent output");
      }
    }
    for (auto target : imported)
      device->DestroyTexture(target);
  }
  const auto d = device->Diagnostics();
  Require(d.submitted_command_lists == 18 && d.draw_calls == 32 && d.validation_errors == 0 &&
              d.synchronous_submission_waits == (reused ? 0U : 18U),
          "native lifetime/default diagnostics");
  if (reused && !alias) {
    const auto s = pool->GetStatistics();
    Require(s.created_textures == 2 && s.cache_hits == 2 && s.returned_textures == 4 &&
                s.resident_bytes == 2048 && s.leased_textures == 0 &&
                d.owned_deferred_retirements == 18 && d.owned_deferred_pending == 0 &&
                pool->Trim() == 2,
            "shared native allocations/hits/return/trim bookkeeping");
  }
  Require(!std::equal(pixels.begin(), pixels.begin() + 16384, pixels.begin() + 16384),
          "native lifetime frames did not replace previous contents");
  jobs.Stop();
  pool.reset();
  device->DestroyPipeline(pipeline);
  return pixels;
}
void LifetimeNative() {
  const auto reference = LifetimeNativeRun(false, false);
  Require(reference == LifetimeNativeRun(true, true, true), "native heap aliasing changed pixels");
  Require(reference == LifetimeNativeRun(true, false) && reference == LifetimeNativeRun(true, true),
          "every native output pixel must match fresh nonreused lifetime reference");
  std::cout
      << "GRAPH_TRANSIENT_LIFETIME_NATIVE lists=54 draws=96 compared_bytes=73728 allocations=4 "
         "cache_hits=4 logical=64 reused=56 physical=2 conflict_fallback=1 state=1 pixels=1 "
         "scratch=1 default_off=1 owner_retire=1\n";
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
                                        std::string_view(argv[1]) == "--ordered-model" ||
                                        std::string_view(argv[1]) == "--pool" ||
                                        std::string_view(argv[1]) == "--pool-model" ||
                                        std::string_view(argv[1]) == "--lifetime" ||
                                        std::string_view(argv[1]) == "--lifetime-model")),
            "known mode");
    if (argc == 2 && std::string_view(argv[1]) == "--lifetime")
      LifetimeNative();
    else if (argc == 2 && std::string_view(argv[1]) == "--lifetime-model") {
      Model();
      PoolModel();
      LifetimeModel();
    } else if (argc == 2 && std::string_view(argv[1]) == "--pool")
      PoolNative();
    else if (argc == 2 && std::string_view(argv[1]) == "--pool-model") {
      Model();
      PoolModel();
    } else if (argc == 2 && std::string_view(argv[1]) == "--ordered-model") {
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
