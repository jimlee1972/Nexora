#include "Nexora/Renderer/RenderGraph.h"
#include "Nexora/Core/Diagnostics.h"

#include <algorithm>
#include <array>
#include <exception>
#include <limits>
#include <numeric>
#include <optional>
#include <queue>
#include <stdexcept>
#include <thread>
#include <unordered_set>

namespace nexora::renderer {
namespace {
std::uint64_t EdgeKey(std::size_t before, std::size_t after) {
  return (static_cast<std::uint64_t>(before) << 32U) | static_cast<std::uint64_t>(after);
}
} // namespace

struct RenderGraphTexturePool::State final {
  static constexpr std::size_t Capacity = 64;
  struct Entry final {
    rhi::TextureHandle handle;
    std::uint32_t width{}, height{};
    rhi::TextureFormat format{};
    rhi::ResourceState state{rhi::ResourceState::Undefined};
    rhi::QueueType queue{rhi::QueueType::Graphics};
    bool leased{}, quarantined{};
    std::uint64_t last_return{};
    std::uint64_t Bytes() const { return std::uint64_t(width) * height * 4; }
  };
  rhi::Device &device;
  Limits limits;
  const std::thread::id owner{std::this_thread::get_id()};
  std::array<Entry, Capacity> entries{};
  std::uint64_t bytes{}, created{}, hits{}, returned{}, discarded{};
  bool closed{};
  State(rhi::Device &d, Limits l) : device(d), limits(l) {
    if (l.maintenance.fragmentation_percent > 100 || !l.maximum_textures ||
        l.maximum_textures > Capacity || !l.maximum_bytes || l.maximum_bytes > 256U * 1024U * 1024U)
      throw std::invalid_argument("invalid graph texture pool limits");
  }
  void CheckThread() const {
    if (std::this_thread::get_id() != owner)
      throw std::logic_error("graph texture pool requires its owner thread");
  }
  static void Validate(const rhi::TextureDescriptor &d) {
    if (!d.width || !d.height || d.width > 16384 || d.height > 16384 ||
        (d.format != rhi::TextureFormat::Rgba8Unorm &&
         d.format != rhi::TextureFormat::Bgra8Unorm) ||
        d.initial_state != rhi::ResourceState::Undefined)
      throw std::invalid_argument("unsupported pooled transient descriptor");
  }
  bool Contains(rhi::TextureHandle handle) const {
    return std::ranges::any_of(
        entries, [&](const auto &e) { return e.handle.IsValid() && e.handle == handle; });
  }
  void Maintain() {
    if (!limits.maintenance.microseconds)
      return;
    std::array<rhi::TextureHandle, Capacity> idle{};
    std::size_t count{};
    for (const auto &e : entries)
      if (e.handle.IsValid() && !e.leased && !e.quarantined)
        idle[count++] = e.handle;
    (void)device.MaintainIdleTextures(std::span(idle).first(count), limits.maintenance);
  }
  bool EvictIdle() {
    const auto pending = device.GpuMemoryUsage().pending_texture;
    auto oldest = entries.size();
    for (std::size_t i = 0; i < entries.size(); ++i) {
      const auto &e = entries[i];
      if (e.handle.IsValid() && !e.leased && !e.quarantined &&
          (!pending.IsValid() || !device.IsTextureMoving(e.handle)) &&
          (oldest == entries.size() || e.last_return < entries[oldest].last_return))
        oldest = i;
    }
    if (oldest == entries.size())
      return false;
    Destroy(oldest);
    return true;
  }
  std::size_t Acquire(const rhi::TextureDescriptor &d) {
    CheckThread();
    Validate(d);
    if (closed)
      throw std::logic_error("graph texture pool closed");
    auto usage = device.GpuMemoryUsage();
    while (usage.over_budget_bytes) {
      if (!EvictIdle())
        throw rhi::GpuBudgetExceeded{};
      usage = device.GpuMemoryUsage();
    }
    for (std::size_t i = 0; i < entries.size(); ++i) {
      auto &e = entries[i];
      if (e.handle.IsValid() && !e.leased && !e.quarantined &&
          (!usage.pending_texture.IsValid() || !device.IsTextureMoving(e.handle)) &&
          e.width == d.width && e.height == d.height && e.format == d.format) {
        e.leased = true;
        ++hits;
        return i;
      }
    }
    const auto size = std::uint64_t(d.width) * d.height * 4;
    auto residents =
        std::ranges::count_if(entries, [](const auto &e) { return e.handle.IsValid(); });
    while (static_cast<std::size_t>(residents) >= limits.maximum_textures ||
           size > limits.maximum_bytes - bytes) {
      if (!usage.budget_bytes || size > limits.maximum_bytes || !EvictIdle())
        throw std::length_error("graph texture pool capacity exhausted");
      --residents;
    }
    for (std::size_t i = 0; i < entries.size(); ++i)
      if (!entries[i].handle.IsValid()) {
        rhi::TextureHandle handle;
        for (;;) {
          try {
            handle = device.CreateTexture(d);
            break;
          } catch (const rhi::GpuBudgetExceeded &) {
            if (!EvictIdle())
              throw;
          }
        }
        if (!handle.IsValid())
          throw std::runtime_error("graph texture pool received invalid native texture");
        entries[i] = {handle, d.width, d.height, d.format};
        entries[i].leased = true;
        bytes += size;
        ++created;
        return i;
      }
    throw std::logic_error("graph texture pool slot accounting");
  }
  void Destroy(std::size_t index) {
    auto &e = entries[index];
    device.RetireTexture(e.handle); // Update accounting only after ownership transfers.
    bytes -= e.Bytes();
    e = {};
    ++discarded;
  }
  void Return(std::size_t index, rhi::ResourceState final_state, rhi::QueueType final_queue,
              bool reusable) {
    CheckThread();
    auto &e = entries.at(index);
    if (!e.handle.IsValid() || !e.leased || e.quarantined)
      throw std::logic_error("invalid graph texture lease return");
    if (closed || !reusable || device.GpuMemoryUsage().over_budget_bytes)
      Destroy(index);
    else {
      e.state = final_state;
      e.queue = final_queue;
      e.leased = false;
      e.last_return = returned + 1;
    }
    ++returned;
  }
  std::size_t Trim() {
    CheckThread();
    std::size_t count{};
    const auto pending = device.GpuMemoryUsage().pending_texture;
    for (std::size_t i = 0; i < entries.size(); ++i)
      if (entries[i].handle.IsValid() && !entries[i].leased &&
          (closed || !pending.IsValid() || !device.IsTextureMoving(entries[i].handle))) {
        Destroy(i);
        ++count;
      }
    return count;
  }
  ~State() {
    if (owner == std::this_thread::get_id())
      for (std::size_t i = 0; i < entries.size(); ++i)
        if (entries[i].handle.IsValid() && !entries[i].leased)
          try {
            Destroy(i);
          } catch (...) {
            // Native device ownership retains failed destruction; never retry leased resources.
          }
  }
};
RenderGraphTexturePool::RenderGraphTexturePool(rhi::Device &device)
    : RenderGraphTexturePool(device, Limits{}) {}
RenderGraphTexturePool::RenderGraphTexturePool(rhi::Device &device, Limits limits)
    : state_(std::make_shared<State>(device, limits)) {}
RenderGraphTexturePool::~RenderGraphTexturePool() {
  if (state_->owner == std::this_thread::get_id()) {
    state_->closed = true;
    try {
      (void)state_->Trim();
    } catch (...) {
    }
  }
}
RenderGraphTexturePool::Statistics RenderGraphTexturePool::GetStatistics() const {
  state_->CheckThread();
  Statistics s;
  s.resident_bytes = state_->bytes;
  s.created_textures = state_->created;
  s.cache_hits = state_->hits;
  s.returned_textures = state_->returned;
  s.discarded_textures = state_->discarded;
  for (const auto &e : state_->entries)
    if (e.handle.IsValid()) {
      ++s.resident_textures;
      s.leased_textures += e.leased;
      s.cached_textures += !e.leased;
      s.quarantined_textures += e.quarantined;
    }
  return s;
}
std::size_t RenderGraphTexturePool::Trim() { return state_->Trim(); }

GraphBuffer RenderGraph::ImportBuffer(rhi::BufferHandle buffer, rhi::BufferAccess initial_access,
                                      rhi::QueueType initial_queue) {
  if (!buffer.IsValid() || !rhi::IsValidBufferAccess(initial_access) ||
      !rhi::IsValidQueue(initial_queue))
    throw std::invalid_argument("invalid imported buffer");
  if (std::ranges::any_of(buffers_, [&](const auto &record) { return record.imported == buffer; }))
    throw std::invalid_argument("buffer already imported; reuse its graph ID");
  buffers_.push_back({buffer, initial_access, initial_queue});
  compiled_ = false;
  return {static_cast<std::uint32_t>(buffers_.size() - 1)};
}

GraphTexture RenderGraph::ImportTexture(rhi::TextureHandle texture,
                                        const rhi::TextureDescriptor &descriptor) {
  if (!texture.IsValid())
    throw std::invalid_argument("imported texture handle is invalid");
  if (std::ranges::any_of(textures_, [&](const auto &record) {
        return !record.transient && !record.external && record.imported == texture;
      }))
    throw std::invalid_argument("texture already imported; reuse its graph ID");
  textures_.push_back({descriptor, texture, false, 0, 0});
  compiled_ = false;
  return {static_cast<std::uint32_t>(textures_.size() - 1)};
}
GraphTexture RenderGraph::CreateTransientTexture(const rhi::TextureDescriptor &descriptor) {
  if (descriptor.width == 0 || descriptor.height == 0)
    throw std::invalid_argument("invalid transient texture extent");
  textures_.push_back({descriptor, {}, true, 0, 0});
  compiled_ = false;
  return {static_cast<std::uint32_t>(textures_.size() - 1)};
}
GraphTexture RenderGraph::ImportExternalTexture(const rhi::TextureDescriptor &descriptor) {
  if (descriptor.width == 0 || descriptor.height == 0)
    throw std::invalid_argument("invalid external texture extent");
  textures_.push_back({descriptor, {}, false, 0, 0, true});
  compiled_ = false;
  return {static_cast<std::uint32_t>(textures_.size() - 1)};
}
std::size_t RenderGraph::AddExternalPass(std::string name, std::vector<TextureUse> reads,
                                         std::vector<TextureUse> writes,
                                         std::function<void(const ExternalPassContext &)> execute) {
  return AddPass({std::move(name),
                  rhi::QueueType::Graphics,
                  std::move(reads),
                  std::move(writes),
                  {},
                  std::move(execute)});
}
std::size_t RenderGraph::AddPass(PassDescriptor descriptor) {
  if (descriptor.name.empty() ||
      static_cast<bool>(descriptor.execute) == static_cast<bool>(descriptor.external_execute))
    throw std::invalid_argument("invalid render pass");
  if (!rhi::IsValidQueue(descriptor.queue))
    throw std::invalid_argument("invalid pass queue");
  if (descriptor.external_execute &&
      (!descriptor.buffer_reads.empty() || !descriptor.buffer_writes.empty()))
    throw std::invalid_argument("external passes cannot declare RHI buffers");
  std::unordered_set<std::uint32_t> buffer_uses;
  const auto validate_buffer = [&](const BufferUse &use, bool write) {
    if (use.buffer.id >= buffers_.size() || !buffer_uses.insert(use.buffer.id).second)
      throw std::invalid_argument("unknown or duplicate pass buffer");
    if (write ? use.access != rhi::BufferAccess::StorageReadWrite
              : (use.access != rhi::BufferAccess::ShaderRead &&
                 use.access != rhi::BufferAccess::IndirectRead))
      throw std::invalid_argument("invalid pass buffer access");
  };
  for (const auto &use : descriptor.buffer_reads)
    validate_buffer(use, false);
  for (const auto &use : descriptor.buffer_writes)
    validate_buffer(use, true);
  const auto validate = [this, &descriptor](const TextureUse &use) {
    if (use.texture.id >= textures_.size())
      throw std::invalid_argument("pass references unknown texture");
    if (textures_[use.texture.id].external != static_cast<bool>(descriptor.external_execute))
      throw std::invalid_argument("pass execution mode does not match texture ownership");
  };
  if (descriptor.external_execute && descriptor.queue != rhi::QueueType::Graphics)
    throw std::invalid_argument("external passes require the owner graphics queue");
  std::ranges::for_each(descriptor.reads, validate);
  std::ranges::for_each(descriptor.writes, validate);
  std::unordered_set<std::uint32_t> uses;
  for (const auto &read : descriptor.reads) {
    if (!uses.insert(read.texture.id).second)
      throw std::invalid_argument("pass declares a texture more than once");
  }
  for (const auto &write : descriptor.writes) {
    if (!uses.insert(write.texture.id).second)
      throw std::invalid_argument("pass cannot read and write the same texture");
  }
  passes_.push_back(std::move(descriptor));
  explicit_edges_.emplace_back();
  compiled_ = false;
  return passes_.size() - 1;
}
void RenderGraph::AddDependency(std::size_t before, std::size_t after) {
  if (before >= passes_.size() || after >= passes_.size() || before == after) {
    throw std::invalid_argument("invalid render pass dependency");
  }
  explicit_edges_[before].push_back(after);
  compiled_ = false;
}
void RenderGraph::Compile() {
  compiled_ = false;
  std::vector<std::vector<std::size_t>> edges = explicit_edges_;
  std::unordered_set<std::uint64_t> unique_edges;
  for (std::size_t before = 0; before < edges.size(); ++before) {
    for (const auto after : edges[before])
      unique_edges.insert(EdgeKey(before, after));
  }
  // Track all readers since the last write: a queue/state handoff must wait for each.
  struct Reader {
    std::size_t pass;
    std::uint8_t state;
    rhi::QueueType queue;
  };
  struct Dependencies {
    std::optional<std::size_t> writer;
    std::vector<Reader> readers;
  };
  std::vector<Dependencies> texture_dependencies(textures_.size());
  std::vector<Dependencies> buffer_dependencies(buffers_.size());
  const auto track = [&](Dependencies &dependency, std::size_t pass, std::uint8_t state,
                         bool write) {
    if (dependency.writer)
      unique_edges.insert(EdgeKey(*dependency.writer, pass));
    for (const auto &reader : dependency.readers)
      if (write || reader.state != state || reader.queue != passes_[pass].queue)
        unique_edges.insert(EdgeKey(reader.pass, pass));
    if (write) {
      dependency.readers.clear();
      dependency.writer = pass;
    } else {
      dependency.readers.push_back({pass, state, passes_[pass].queue});
    }
  };
  for (std::size_t pass = 0; pass < passes_.size(); ++pass) {
    for (const auto &use : passes_[pass].reads)
      track(texture_dependencies[use.texture.id], pass, static_cast<std::uint8_t>(use.state),
            false);
    for (const auto &use : passes_[pass].writes)
      track(texture_dependencies[use.texture.id], pass, static_cast<std::uint8_t>(use.state), true);
    for (const auto &use : passes_[pass].buffer_reads)
      track(buffer_dependencies[use.buffer.id], pass, static_cast<std::uint8_t>(use.access), false);
    for (const auto &use : passes_[pass].buffer_writes)
      track(buffer_dependencies[use.buffer.id], pass, static_cast<std::uint8_t>(use.access), true);
  }
  edges.assign(passes_.size(), {});
  std::vector<std::size_t> indegree(passes_.size());
  for (const auto key : unique_edges) {
    const auto before = static_cast<std::size_t>(key >> 32U);
    const auto after = static_cast<std::size_t>(key & 0xFFFFFFFFULL);
    if (before >= passes_.size() || after >= passes_.size())
      throw std::logic_error("invalid graph edge");
    edges[before].push_back(after);
    ++indegree[after];
  }
  std::priority_queue<std::size_t, std::vector<std::size_t>, std::greater<>> ready;
  for (std::size_t pass = 0; pass < passes_.size(); ++pass)
    if (indegree[pass] == 0)
      ready.push(pass);
  execution_order_.clear();
  while (!ready.empty()) {
    const auto pass = ready.top();
    ready.pop();
    execution_order_.push_back(pass);
    for (const auto dependent : edges[pass])
      if (--indegree[dependent] == 0)
        ready.push(dependent);
  }
  if (execution_order_.size() != passes_.size())
    throw std::logic_error("render graph contains a cycle");

  for (auto &texture : textures_) {
    texture.first_use = std::numeric_limits<std::size_t>::max();
    texture.last_use = 0;
  }
  for (std::size_t order = 0; order < execution_order_.size(); ++order) {
    const auto &pass = passes_[execution_order_[order]];
    const auto mark = [this, order](const TextureUse &use) {
      auto &texture = textures_[use.texture.id];
      texture.first_use = std::min(texture.first_use, order);
      texture.last_use = order;
    };
    std::ranges::for_each(pass.reads, mark);
    std::ranges::for_each(pass.writes, mark);
  }
  predecessors_.assign(passes_.size(), {});
  for (std::size_t before = 0; before < edges.size(); ++before)
    for (const auto after : edges[before])
      predecessors_[after].push_back(before);
  texture_barriers_.assign(passes_.size(), {});
  buffer_barriers_.assign(passes_.size(), {});
  std::vector<rhi::ResourceState> states;
  std::vector<std::optional<rhi::QueueType>> owners;
  for (const auto &texture : textures_) {
    states.push_back(texture.descriptor.initial_state);
    owners.push_back(texture.transient ? std::nullopt : std::optional{rhi::QueueType::Graphics});
  }
  auto buffer_states = buffers_;
  std::vector<bool> buffer_used(buffers_.size());
  for (const auto pass_index : execution_order_) {
    const auto &pass = passes_[pass_index];
    const auto texture_transition = [&](const TextureUse &use) {
      const auto id = use.texture.id;
      if (states[id] != use.state || (owners[id] && *owners[id] != pass.queue))
        texture_barriers_[pass_index].push_back(
            {use.texture, states[id], use.state, owners[id].value_or(pass.queue), pass.queue});
      states[id] = use.state;
      owners[id] = pass.queue;
    };
    std::ranges::for_each(pass.reads, texture_transition);
    std::ranges::for_each(pass.writes, texture_transition);
    const auto buffer_transition = [&](const BufferUse &use) {
      auto &state = buffer_states[use.buffer.id];
      if (!buffer_used[use.buffer.id] || state.initial_access != use.access ||
          state.initial_queue != pass.queue ||
          state.initial_access == rhi::BufferAccess::StorageReadWrite)
        buffer_barriers_[pass_index].push_back(
            {state.imported, state.initial_access, use.access, state.initial_queue, pass.queue});
      buffer_used[use.buffer.id] = true;
      state.initial_access = use.access;
      state.initial_queue = pass.queue;
    };
    std::ranges::for_each(pass.buffer_reads, buffer_transition);
    std::ranges::for_each(pass.buffer_writes, buffer_transition);
  }
  statistics_ = {passes_.size(),
                 static_cast<std::size_t>(std::ranges::count_if(
                     textures_, [](const TextureRecord &t) { return t.transient; })),
                 0, 0};
  compiled_ = true;
}

const char *RenderGraphCancelled::what() const noexcept {
  return "render graph recording cancelled";
}

struct RenderGraphExecution::Implementation final {
  rhi::Device *device;
  std::vector<rhi::TextureHandle> transients;
  std::shared_ptr<RenderGraphTexturePool::State> pool;
  std::vector<std::size_t> pool_slots;
  std::vector<rhi::ResourceState> final_states;
  std::vector<rhi::QueueType> final_queues;
  std::uint64_t completion{};
  bool released{}, reusable{};
  Implementation(rhi::Device &owner, std::size_t texture_slots,
                 std::shared_ptr<RenderGraphTexturePool::State> pooled = {})
      : device(&owner), transients(texture_slots), pool(std::move(pooled)),
        pool_slots(pool ? texture_slots : 0, RenderGraphTexturePool::State::Capacity),
        final_states(pool ? texture_slots : 0), final_queues(pool ? texture_slots : 0) {}
  void ReleaseTextures() {
    for (std::size_t i = 0; i < transients.size(); ++i) {
      auto &texture = transients[i];
      if (texture.IsValid()) {
        if (pool && pool_slots[i] != RenderGraphTexturePool::State::Capacity)
          pool->Return(pool_slots[i], final_states[i], final_queues[i], reusable);
        else
          device->RetireTexture(texture);
        texture = {};
      }
    }
    released = true;
    pool.reset();
    device = nullptr;
  }
  bool Ready() const noexcept {
    if (!released && pool && pool->owner != std::this_thread::get_id())
      return false;
    return released || !completion || device->CompletedSubmissionValue() >= completion;
  }
  bool Collect() {
    if (released)
      return true;
    if (pool)
      pool->CheckThread();
    if (!Ready())
      return false;
    device->CollectCompletedSubmissions();
    ReleaseTextures();
    return true;
  }
  void Wait() {
    if (released)
      return;
    if (pool)
      pool->CheckThread();
    if (completion)
      device->WaitForSubmission(completion);
    device->CollectCompletedSubmissions();
    ReleaseTextures();
  }
  ~Implementation() {
    if (released)
      return;
    if (pool && pool->owner != std::this_thread::get_id())
      return; // Contract violation: keep leased native resources pinned, never drain off-thread.
    try {
      Wait();
    } catch (...) {
      try {
        device->WaitIdle();
        ReleaseTextures();
      } catch (...) {
        // A failed drain cannot authorize destruction of in-flight textures. Native device
        // ownership retains them until host device-loss teardown; recovery is a separate scope.
        if (pool && pool->owner == std::this_thread::get_id())
          for (std::size_t i = 0; i < transients.size(); ++i)
            if (transients[i].IsValid() && pool_slots[i] != RenderGraphTexturePool::State::Capacity)
              pool->entries[pool_slots[i]].quarantined = true;
      }
    }
  }
};
RenderGraphExecution::RenderGraphExecution() noexcept = default;
RenderGraphExecution::RenderGraphExecution(std::unique_ptr<Implementation> implementation)
    : implementation_(std::move(implementation)) {}
RenderGraphExecution::~RenderGraphExecution() = default;
RenderGraphExecution::RenderGraphExecution(RenderGraphExecution &&) noexcept = default;
RenderGraphExecution &RenderGraphExecution::operator=(RenderGraphExecution &&) noexcept = default;
std::uint64_t RenderGraphExecution::Submission() const noexcept {
  return implementation_ ? implementation_->completion : 0;
}
bool RenderGraphExecution::Ready() const noexcept {
  return !implementation_ || implementation_->Ready();
}
bool RenderGraphExecution::Collect() { return !implementation_ || implementation_->Collect(); }
void RenderGraphExecution::Wait() {
  if (implementation_)
    implementation_->Wait();
}

void RenderGraph::Execute(rhi::Device &device) { Execute(device, {}); }

void RenderGraph::Execute(rhi::Device &device, const ExecutionOptions &options) {
  (void)ExecuteImpl(device, options, false);
  if (options.memory_maintenance.microseconds)
    (void)device.MaintainGpuMemory(options.memory_maintenance);
}
RenderGraphExecution RenderGraph::ExecuteDeferred(rhi::Device &device) {
  return ExecuteDeferred(device, {});
}
RenderGraphExecution RenderGraph::ExecuteDeferred(rhi::Device &device,
                                                  const ExecutionOptions &options) {
  const auto pool = options.transient_pool ? options.transient_pool->state_ : nullptr;
  auto execution = ExecuteImpl(device, options, true);
  if (options.memory_maintenance.microseconds)
    (void)device.MaintainGpuMemory(options.memory_maintenance);
  else if (pool && !pool->closed)
    pool->Maintain();
  return execution;
}
RenderGraphExecution RenderGraph::ExecuteImpl(rhi::Device &device, const ExecutionOptions &options,
                                              bool deferred_submission) {
  if (!compiled_)
    throw std::logic_error("render graph must be compiled before execution");
  if (std::ranges::any_of(textures_, [](const auto &texture) { return texture.external; }) ||
      std::ranges::any_of(
          passes_, [](const auto &pass) { return static_cast<bool>(pass.external_execute); }))
    throw std::logic_error("external graph requires its owner executor");
  if (options.memory_maintenance.microseconds &&
      options.memory_maintenance.fragmentation_percent > 100)
    throw std::invalid_argument("invalid GPU fragmentation threshold");
  if (options.recording_mode != RecordingMode::Serial &&
      options.recording_mode != RecordingMode::Parallel)
    throw std::invalid_argument("invalid command recording mode");
  if (options.max_parallel_passes == 0)
    throw std::invalid_argument("parallel batch limit must be nonzero");
  if (deferred_submission && !device.Capabilities().owned_deferred_submission_enabled)
    throw std::logic_error("render graph owned deferred submission was not enabled");
  if (options.dependency_completion != DependencyCompletion::CpuWait &&
      options.dependency_completion != DependencyCompletion::GpuOrdered)
    throw std::invalid_argument("invalid dependency completion mode");
  const bool gpu_ordered = options.dependency_completion == DependencyCompletion::GpuOrdered;
  if (gpu_ordered) {
    if (!deferred_submission || !device.Capabilities().gpu_ordered_owned_dependencies)
      throw std::logic_error("GPU ordered graph dependencies were not admitted");
    if (execution_order_.size() > rhi::Device::MaximumOwnedSubmissions)
      throw std::length_error("GPU ordered graph exceeds owned submission capacity");
    const bool copy = device.Capabilities().native_copy_queue_enabled;
    if (std::ranges::any_of(passes_, [copy](const auto &pass) {
          return pass.queue == rhi::QueueType::Copy &&
                 (!copy || !pass.reads.empty() || !pass.writes.empty());
        }))
      throw std::invalid_argument("GPU ordered Copy requires an admitted buffer-only queue");
  }
  const auto pool = options.transient_pool ? options.transient_pool->state_ : nullptr;
  const bool alias = options.alias_transient_heaps;
  if (alias && (pool || !deferred_submission || !device.Capabilities().texture_heap_aliasing))
    throw std::invalid_argument(
        "heap aliasing requires a supported deferred device without a pool");
  if (options.reuse_transient_lifetimes && !pool)
    throw std::invalid_argument(
        "transient lifetime reuse requires an explicit deferred texture pool");
  if (pool) {
    pool->CheckThread();
    if (!deferred_submission || &pool->device != &device)
      throw std::invalid_argument("graph texture pool requires deferred execution on its device");
  }
  if (pool || alias) {
    for (std::size_t i = 0; i < textures_.size(); ++i) {
      const auto &texture = textures_[i];
      if (!texture.transient) {
        if (pool && pool->Contains(texture.imported))
          throw std::invalid_argument("pooled texture cannot also be imported");
      } else if (texture.first_use != std::numeric_limits<std::size_t>::max()) {
        RenderGraphTexturePool::State::Validate(texture.descriptor);
        const auto &first = passes_[execution_order_[texture.first_use]];
        if (first.queue != rhi::QueueType::Graphics ||
            std::ranges::none_of(first.writes, [i](const auto &use) {
              return use.texture.id == i && use.state == rhi::ResourceState::RenderTarget;
            }))
          throw std::invalid_argument("transient reuse requires first Graphics RenderTarget write");
      }
    }
  }
  statistics_.submitted_pass_count = 0;
  statistics_.deferred_pass_count = 0;
  statistics_.completed_pass_count = 0;
  statistics_.parallel_recorded_pass_count = 0;
  statistics_.parallel_batch_count = 0;
  statistics_.serial_recorded_pass_count = 0;
  statistics_.parallel_fallback_pass_count = 0;
  statistics_.max_parallel_batch_size = 0;
  statistics_.barrier_count = 0;
  statistics_.queue_transfer_count = 0;
  statistics_.buffer_barrier_count = 0;
  statistics_.buffer_queue_transfer_count = 0;
  statistics_.physical_transient_texture_count = 0;
  statistics_.reused_transient_lifetime_count = 0;
  statistics_.transient_heap_count = statistics_.aliased_texture_count = 0;
  if (alias)
    for (const auto &pass : passes_)
      if (pass.queue != rhi::QueueType::Graphics && (!pass.reads.empty() || !pass.writes.empty()))
        throw std::invalid_argument("heap textures require graphics execution");
  const auto check_cancellation = [&] {
    if (options.cancellation.IsCancellationRequested())
      throw RenderGraphCancelled{};
  };
  // A pre-cancelled call makes no RHI allocation, recording, submission or GPU wait.
  check_cancellation();
  if (deferred_submission && execution_order_.empty())
    return {};
  const bool reuse_lifetimes = options.reuse_transient_lifetimes;
  const bool project_slots = reuse_lifetimes || alias;
  std::vector<std::size_t> physical_owners(project_slots ? textures_.size() : 0);
  std::vector<rhi::ResourceState> physical_states(reuse_lifetimes ? textures_.size() : 0);
  std::vector<rhi::QueueType> physical_queues(reuse_lifetimes ? textures_.size() : 0);
  if (project_slots) {
    std::iota(physical_owners.begin(), physical_owners.end(), 0);
    std::vector<std::size_t> lifetimes;
    for (std::size_t i = 0; i < textures_.size(); ++i)
      if (textures_[i].transient &&
          textures_[i].first_use != std::numeric_limits<std::size_t>::max())
        lifetimes.push_back(i);
    std::ranges::sort(lifetimes, [&](auto a, auto b) {
      return textures_[a].first_use != textures_[b].first_use
                 ? textures_[a].first_use < textures_[b].first_use
                 : a < b;
    });
    struct Slot final {
      std::size_t owner, last_use;
    };
    std::vector<Slot> slots;
    for (const auto logical : lifetimes) {
      const auto &record = textures_[logical];
      const auto found = std::ranges::find_if(slots, [&](const auto &slot) {
        const auto &prior = textures_[slot.owner].descriptor;
        return slot.last_use < record.first_use && prior.width == record.descriptor.width &&
               prior.height == record.descriptor.height && prior.format == record.descriptor.format;
      });
      if (found == slots.end())
        slots.push_back({logical, record.last_use});
      else {
        physical_owners[logical] = found->owner;
        found->last_use = record.last_use;
        if (alias)
          ++statistics_.aliased_texture_count;
        else
          ++statistics_.reused_transient_lifetime_count;
      }
    }
  }
  // Reserve the resource owner before native allocations or queue acceptance.
  auto deferred =
      deferred_submission
          ? std::make_unique<RenderGraphExecution::Implementation>(device, textures_.size(), pool)
          : nullptr;
  auto pooled_barriers = pool ? texture_barriers_ : decltype(texture_barriers_){};
  const auto &execution_barriers = pool ? pooled_barriers : texture_barriers_;
  std::vector<rhi::TextureHandle> handles(textures_.size());
  const auto release_transients = [&] {
    if (deferred) {
      deferred->ReleaseTextures();
      return;
    }
    for (std::size_t index = 0; index < textures_.size(); ++index) {
      if (textures_[index].transient && handles[index].IsValid())
        device.RetireTexture(handles[index]);
    }
  };
  try {
    for (std::size_t index = 0; index < textures_.size(); ++index) {
      // An unused transient has no lifetime and must not consume a GPU allocation.
      if (textures_[index].transient &&
          textures_[index].first_use != std::numeric_limits<std::size_t>::max()) {
        if (project_slots && physical_owners[index] != index)
          continue;
        if (pool) {
          const auto slot = pool->Acquire(textures_[index].descriptor);
          const auto &entry = pool->entries[slot];
          handles[index] = entry.handle;
          deferred->transients[index] = entry.handle;
          deferred->pool_slots[index] = slot;
          if (reuse_lifetimes) {
            physical_states[index] = entry.state;
            physical_queues[index] = entry.queue;
            ++statistics_.physical_transient_texture_count;
            continue;
          }
          const auto first_pass = execution_order_[textures_[index].first_use];
          auto &barriers = pooled_barriers[first_pass];
          const auto barrier = std::ranges::find_if(
              barriers, [index](const auto &b) { return b.texture.id == index; });
          if (barrier == barriers.end())
            throw std::logic_error("pooled first-write transition missing");
          barrier->before = entry.state;
          barrier->source_queue = entry.queue;
          if (barrier->before == barrier->after &&
              barrier->source_queue == barrier->destination_queue)
            barriers.erase(barrier);
          for (const auto pass_index : execution_order_) {
            const auto &pass = passes_[pass_index];
            const auto final = [&](const auto &use) {
              if (use.texture.id == index) {
                deferred->final_states[index] = use.state;
                deferred->final_queues[index] = pass.queue;
              }
            };
            std::ranges::for_each(pass.reads, final);
            std::ranges::for_each(pass.writes, final);
          }
        } else {
          handles[index] = alias ? device.CreateHeapTexture(textures_[index].descriptor, {})
                                 : device.CreateTexture(textures_[index].descriptor);
          if (alias)
            ++statistics_.transient_heap_count;
          if (deferred)
            deferred->transients[index] = handles[index];
        }
        ++statistics_.physical_transient_texture_count;
      } else if (!textures_[index].transient) {
        handles[index] = textures_[index].imported;
      }
    }
    if (alias) {
      // Slot owners may have higher logical IDs. Allocate all roots before their aliases.
      for (std::size_t i = 0; i < textures_.size(); ++i)
        if (physical_owners[i] != i) {
          handles[i] =
              device.CreateHeapTexture(textures_[i].descriptor, handles[physical_owners[i]]);
          deferred->transients[i] = handles[i];
          ++statistics_.physical_transient_texture_count;
        }
    }
    if (reuse_lifetimes) {
      for (std::size_t i = 0; i < textures_.size(); ++i)
        if (textures_[i].transient)
          handles[i] = handles[physical_owners[i]];
      for (const auto pass_index : execution_order_) {
        const auto &pass = passes_[pass_index];
        auto &barriers = pooled_barriers[pass_index];
        std::erase_if(barriers,
                      [&](const auto &barrier) { return textures_[barrier.texture.id].transient; });
        const auto transition = [&](const auto &use) {
          if (!textures_[use.texture.id].transient)
            return;
          const auto owner = physical_owners[use.texture.id];
          if (physical_states[owner] != use.state || physical_queues[owner] != pass.queue)
            barriers.push_back({use.texture, physical_states[owner], use.state,
                                physical_queues[owner], pass.queue});
          physical_states[owner] = use.state;
          physical_queues[owner] = pass.queue;
          deferred->final_states[owner] = use.state;
          deferred->final_queues[owner] = pass.queue;
        };
        std::ranges::for_each(pass.reads, transition);
        std::ranges::for_each(pass.writes, transition);
      }
    }
    struct Recorded final {
      std::unique_ptr<rhi::CommandList> commands;
      std::size_t texture_barriers{};
      std::size_t texture_transfers{};
      std::size_t buffer_barriers{};
      std::size_t buffer_transfers{};
      bool succeeded{};
    };
    const auto record = [&](std::size_t index, Recorded &result) {
      core::DiagnosticScope diagnostic_scope(passes_[index].name);
      for (const auto &barrier : execution_barriers[index]) {
        result.commands->Transition({handles[barrier.texture.id], barrier.before, barrier.after,
                                     barrier.source_queue, barrier.destination_queue});
        ++result.texture_barriers;
        if (barrier.source_queue != barrier.destination_queue)
          ++result.texture_transfers;
      }
      for (const auto &barrier : buffer_barriers_[index]) {
        result.commands->TransitionBuffer(barrier);
        ++result.buffer_barriers;
        if (barrier.source_queue != barrier.destination_queue)
          ++result.buffer_transfers;
      }
      passes_[index].execute(*result.commands, handles);
      result.succeeded = true;
    };
    const auto account = [&](const Recorded &result) {
      statistics_.barrier_count += result.texture_barriers;
      statistics_.queue_transfer_count += result.texture_transfers;
      statistics_.buffer_barrier_count += result.buffer_barriers;
      statistics_.buffer_queue_transfer_count += result.buffer_transfers;
    };
    const bool requested = options.recording_mode == RecordingMode::Parallel;
    // Snapshot lifecycle-dependent pool metadata on the coordinator. The caller serializes
    // Start/Stop and keeps the pool, device and resources alive until Execute returns.
    auto worker_limit =
        requested && options.recording_jobs && !options.recording_jobs->IsWorkerThread()
            ? std::min(options.max_parallel_passes, options.recording_jobs->WorkerCount())
            : 0;
    if (deferred)
      worker_limit = std::min(worker_limit, rhi::Device::MaximumOwnedSubmissions);
    const auto submit = [&](Recorded &result) {
      const auto completion = deferred ? device.SubmitOwned(std::move(result.commands))
                                       : device.Submit(*result.commands);
      if (deferred) {
        if (!completion || completion <= deferred->completion)
          throw std::logic_error("nonmonotonic graph owned completion value");
        deferred->completion = completion;
      }
      ++statistics_.submitted_pass_count;
      return completion;
    };
    const bool shared_reads =
        worker_limit > 1 && device.Capabilities().shared_buffer_read_recording;
    const auto eligible = [&](std::size_t index) {
      const auto &pass = passes_[index];
      if (worker_limit < 2 || !pass.allow_parallel_recording)
        return false;
      const auto capabilities = device.Capabilities();
      if (pass.queue == rhi::QueueType::Compute)
        return capabilities.independent_compute_recording && pass.reads.empty() &&
               pass.writes.empty() && (!pass.buffer_reads.empty() || !pass.buffer_writes.empty());
      return capabilities.independent_graphics_recording &&
             pass.queue == rhi::QueueType::Graphics && pass.reads.empty() && !pass.writes.empty() &&
             pass.buffer_writes.empty() &&
             std::ranges::all_of(pass.writes, [](const TextureUse &use) {
               return use.state == rhi::ResourceState::RenderTarget;
             });
    };
    for (std::size_t order = 0; order < execution_order_.size();) {
      check_cancellation();
      std::size_t end = order;
      std::unordered_set<std::uint32_t> batch_buffers;
      std::unordered_set<std::uint32_t> batch_buffer_writes;
      std::unordered_set<std::uint32_t> batch_textures;
      while (end < execution_order_.size() && end - order < worker_limit &&
             eligible(execution_order_[end])) {
        const auto index = execution_order_[end];
        const auto &pass = passes_[index];
        const auto overlaps = [&](const BufferUse &use) {
          return batch_buffers.contains(use.buffer.id);
        };
        const auto read_overlaps = [&](const BufferUse &use) {
          return shared_reads ? batch_buffer_writes.contains(use.buffer.id)
                              : batch_buffers.contains(use.buffer.id);
        };
        const auto texture_overlaps = [&](const TextureUse &use) {
          return batch_textures.contains(static_cast<std::uint32_t>(
              project_slots ? physical_owners[use.texture.id] : use.texture.id));
        };
        bool dependent = false;
        for (auto earlier = order; earlier < end; ++earlier)
          if (std::ranges::find(predecessors_[index], execution_order_[earlier]) !=
              predecessors_[index].end())
            dependent = true;
        if (dependent || std::ranges::any_of(pass.buffer_reads, read_overlaps) ||
            std::ranges::any_of(pass.buffer_writes, overlaps) ||
            std::ranges::any_of(pass.reads, texture_overlaps) ||
            std::ranges::any_of(pass.writes, texture_overlaps))
          break;
        for (const auto &use : pass.buffer_reads)
          batch_buffers.insert(use.buffer.id);
        for (const auto &use : pass.buffer_writes) {
          batch_buffers.insert(use.buffer.id);
          batch_buffer_writes.insert(use.buffer.id);
        }
        for (const auto &use : pass.reads)
          batch_textures.insert(static_cast<std::uint32_t>(
              project_slots ? physical_owners[use.texture.id] : use.texture.id));
        for (const auto &use : pass.writes)
          batch_textures.insert(static_cast<std::uint32_t>(
              project_slots ? physical_owners[use.texture.id] : use.texture.id));
        ++end;
      }
      if (end - order < 2) {
        const auto index = execution_order_[order];
        Recorded result;
        result.commands = device.CreateCommandList(passes_[index].queue);
        try {
          record(index, result);
        } catch (...) {
          account(result);
          throw;
        }
        account(result);
        ++statistics_.serial_recorded_pass_count;
        if (requested)
          ++statistics_.parallel_fallback_pass_count;
        check_cancellation();
        try {
          const auto completion = submit(result);
          if (!deferred || (!gpu_ordered && order + 1 < execution_order_.size())) {
            device.WaitForSubmission(completion);
            ++statistics_.completed_pass_count;
          } else {
            ++statistics_.deferred_pass_count;
          }
        } catch (...) {
          device.WaitIdle();
          throw;
        }
        ++order;
        continue;
      }
      const auto count = end - order;
      std::vector<Recorded> recorded(count);
      std::vector<core::JobHandle> jobs;
      jobs.reserve(count); // No allocation may lose a handle after its job starts.
      // Allocate all command allocators/lists on the coordinator, then give each job one owner.
      for (std::size_t offset = 0; offset < count; ++offset)
        recorded[offset].commands =
            device.CreateCommandList(passes_[execution_order_[order + offset]].queue);
      ++statistics_.parallel_batch_count;
      statistics_.max_parallel_batch_size = std::max(statistics_.max_parallel_batch_size, count);
      std::exception_ptr failure;
      try {
        for (std::size_t offset = 0; offset < count; ++offset) {
          const auto index = execution_order_[order + offset];
          jobs.push_back(
              options.recording_jobs->Submit({[&, offset, index](const core::CancellationToken &) {
                                                record(index, recorded[offset]);
                                              },
                                              core::JobPriority::Normal,
                                              {},
                                              passes_[index].name}));
        }
      } catch (...) {
        failure = std::current_exception();
      }
      // A callback or Submit failure cannot release resources while any started job still uses
      // them. Wait in graph order; choose the earliest callback error ahead of a later scheduling
      // error.
      std::exception_ptr callback_failure;
      for (const auto &job : jobs) {
        try {
          options.recording_jobs->Wait(job);
        } catch (...) {
          if (!callback_failure)
            callback_failure = std::current_exception();
        }
      }
      for (const auto &result : recorded) {
        account(result);
        if (result.succeeded)
          ++statistics_.parallel_recorded_pass_count;
      }
      if (callback_failure)
        std::rethrow_exception(callback_failure);
      if (failure)
        std::rethrow_exception(failure);
      // Recording jobs are never themselves cancelled: every started callback joins, and
      // callback/scheduler failures take precedence over a cancellation request.
      check_cancellation();
      // No worker submits. Keep lists/pools alive through completion, then destroy on the
      // coordinator.
      try {
        // Once accepted, finish this entire batch; observe cancellation before the next one.
        std::uint64_t last{};
        for (auto &result : recorded) {
          last = submit(result);
          if (!deferred) {
            device.WaitForSubmission(last);
            ++statistics_.completed_pass_count;
          }
        }
        if (deferred) {
          if (!gpu_ordered && end < execution_order_.size()) {
            // A dependent callback keeps the established completion-before-recording contract.
            device.WaitForSubmission(last);
            statistics_.completed_pass_count += count;
          } else {
            statistics_.deferred_pass_count += count;
          }
        }
      } catch (...) {
        // A submission can fail after native work was accepted. Drain before freeing allocators.
        device.WaitIdle();
        throw;
      }
      order = end;
    }
    if (deferred) {
      deferred->reusable = true;
      return RenderGraphExecution(std::move(deferred));
    }
    device.WaitIdle();
    release_transients();
    return {};
  } catch (...) {
    device.WaitIdle();
    release_transients();
    throw;
  }
}
void RenderGraph::ExecuteExternal() {
  if (!compiled_)
    throw std::logic_error("render graph must be compiled before execution");
  if (!buffers_.empty() ||
      std::ranges::any_of(textures_, [](const auto &texture) { return !texture.external; }) ||
      std::ranges::any_of(passes_, [](const auto &pass) { return !pass.external_execute; }))
    throw std::logic_error("external executor cannot own RHI textures or passes");
  statistics_.barrier_count = 0; // GPU barrier emission belongs to the external owner.
  statistics_.queue_transfer_count = 0;
  statistics_.external_transition_count = 0;
  statistics_.completed_pass_count = 0;
  for (const auto index : execution_order_) {
    const auto &pass = passes_[index];
    core::DiagnosticScope diagnostic_scope(pass.name);
    std::vector<ExternalTextureTransition> transitions;
    for (const auto &barrier : texture_barriers_[index])
      transitions.push_back({barrier.texture, barrier.before, barrier.after});
    pass.external_execute({pass.name, pass.reads, pass.writes, transitions});
    statistics_.external_transition_count += transitions.size();
    ++statistics_.completed_pass_count;
  }
}

} // namespace nexora::renderer
