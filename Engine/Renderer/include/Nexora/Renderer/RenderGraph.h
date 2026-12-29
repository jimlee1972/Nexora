#pragma once

#include "Nexora/Core/JobSystem.h"
#include "Nexora/RHI/Device.h"
#include "Nexora/Renderer/Api.h"

#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace nexora::renderer {
struct GraphTexture final {
  std::uint32_t id{};
  friend bool operator==(GraphTexture, GraphTexture) = default;
};
struct GraphBuffer final {
  std::uint32_t id{};
  friend bool operator==(GraphBuffer, GraphBuffer) = default;
};
struct BufferUse final {
  GraphBuffer buffer;
  rhi::BufferAccess access;
};
struct TextureUse final {
  GraphTexture texture;
  rhi::ResourceState state;
};

// Native owners keep physical resources private; callbacks materialize requested transitions.
// Context spans and names are borrowed only for the callback. These are logical graph IDs,
// never RHI texture handles or native images/devices.
struct ExternalTextureTransition final {
  GraphTexture texture;
  rhi::ResourceState before;
  rhi::ResourceState after;
};
struct ExternalPassContext final {
  std::string_view name;
  std::span<const TextureUse> reads;
  std::span<const TextureUse> writes;
  std::span<const ExternalTextureTransition> transitions;
};

// MSVC exports the virtual member, avoiding a dll-interface requirement on std::exception.
// Other platforms expose the type's RTTI as well for catches across shared-library boundaries.
class
#if !defined(_WIN32)
    NEXORA_RENDERER_API
#endif
        RenderGraphCancelled final : public std::exception {
public:
  [[nodiscard]] NEXORA_RENDERER_API const char *what() const noexcept override;
};

// Caller-serialized on its construction thread. The borrowed healthy device must outlive the
// facade AND every pending execution lease. Facade teardown never waits for leased resources.
class NEXORA_RENDERER_API RenderGraphTexturePool final {
public:
  struct Limits final {
    std::size_t maximum_textures{64};
    // Logical RGBA/BGRA texel bytes, not native heap/driver allocation size.
    std::uint64_t maximum_bytes{64U * 1024U * 1024U};
    rhi::GpuMemoryMaintenance maintenance{250, 20};
  };
  struct Statistics final {
    std::size_t resident_textures{}, leased_textures{}, cached_textures{}, quarantined_textures{};
    std::uint64_t resident_bytes{}, created_textures{}, cache_hits{}, returned_textures{},
        discarded_textures{};
  };
  explicit RenderGraphTexturePool(rhi::Device &device);
  RenderGraphTexturePool(rhi::Device &device, Limits limits);
  ~RenderGraphTexturePool();
  RenderGraphTexturePool(const RenderGraphTexturePool &) = delete;
  RenderGraphTexturePool &operator=(const RenderGraphTexturePool &) = delete;
  [[nodiscard]] Statistics GetStatistics() const;
  // Explicitly destroys idle cached textures only. No eviction or GPU wait on acquisition.
  std::size_t Trim();

private:
  struct State;
  std::shared_ptr<State> state_;
  friend class RenderGraph;
  friend class RenderGraphExecution;
};

// Move-only final-cohort completion owner. The borrowed healthy device, imported assets and all
// referenced pipelines must outlive pending execution; graph-created textures remain owned until
// Wait/Collect/destruction.
class NEXORA_RENDERER_API RenderGraphExecution final {
public:
  RenderGraphExecution() noexcept;
  ~RenderGraphExecution();
  RenderGraphExecution(RenderGraphExecution &&) noexcept;
  RenderGraphExecution &operator=(RenderGraphExecution &&) noexcept;
  RenderGraphExecution(const RenderGraphExecution &) = delete;
  RenderGraphExecution &operator=(const RenderGraphExecution &) = delete;
  [[nodiscard]] std::uint64_t Submission() const noexcept;
  [[nodiscard]] bool Ready() const noexcept;
  // Nonblocking; true means completion, command collection and transient release succeeded.
  bool Collect();
  void Wait();

private:
  struct Implementation;
  explicit RenderGraphExecution(std::unique_ptr<Implementation>);
  std::unique_ptr<Implementation> implementation_;
  friend class RenderGraph;
};

class NEXORA_RENDERER_API RenderGraph final {
public:
  using ExecuteFunction =
      std::function<void(rhi::CommandList &, std::span<const rhi::TextureHandle>)>;
  struct PassDescriptor final {
    std::string name;
    rhi::QueueType queue{rhi::QueueType::Graphics};
    std::vector<TextureUse> reads;
    std::vector<TextureUse> writes;
    ExecuteFunction execute;
    std::function<void(const ExternalPassContext &)> external_execute{};
    std::vector<BufferUse> buffer_reads{};
    std::vector<BufferUse> buffer_writes{};
    // Promise: admitted compute/color-target commands, complete resource declarations,
    // immutable pre-created pipelines and thread-safe captures.
    bool allow_parallel_recording{false};
  };
  enum class RecordingMode : std::uint8_t { Serial, Parallel };
  enum class DependencyCompletion : std::uint8_t { CpuWait, GpuOrdered };
  struct ExecutionOptions final {
    RecordingMode recording_mode{RecordingMode::Serial};
    // Borrowed, started pool. A coordinator from this same pool falls back to serial.
    core::JobSystem *recording_jobs{};
    std::size_t max_parallel_passes{4};
    // Optional; observed before recording and before submitting an unsubmitted batch.
    core::CancellationToken cancellation{};
    // Explicit deferred-only promise: callbacks record GPU work and do not consume completed
    // GPU results. Requires an admitted ordered native stream and at most64 used passes.
    // Capacity pressure refuses; no implicit CPU wait or synchronous fallback.
    DependencyCompletion dependency_completion{DependencyCompletion::CpuWait};
    // Optional deferred-only pool. Undefined-initial RGBA8/BGRA8 transients must first be written
    // as a Graphics RenderTarget. Exact dimensions/format match; debug names are hints only.
    RenderGraphTexturePool *transient_pool{};
    // Optional pooled/deferred same-object reuse for exact compatible, nonoverlapping lifetimes.
    // Physical conflicts serialize recording cohorts. This is not native heap aliasing.
    bool reuse_transient_lifetimes{};
    // Distinct graphics images on shared native heap slots. Mutually exclusive with pooling.
    bool alias_transient_heaps{};
    // Opt in only when the coordinator observes pending handles before their next use.
    rhi::GpuMemoryMaintenance memory_maintenance{};
  };
  struct Statistics final {
    std::size_t pass_count{};
    std::size_t transient_texture_count{};
    std::size_t barrier_count{};
    std::size_t queue_transfer_count{};
    std::size_t external_transition_count{};
    std::size_t completed_pass_count{};
    std::size_t buffer_barrier_count{};
    std::size_t buffer_queue_transfer_count{};
    std::size_t parallel_recorded_pass_count{};
    std::size_t parallel_batch_count{};
    std::size_t serial_recorded_pass_count{};
    std::size_t parallel_fallback_pass_count{};
    std::size_t max_parallel_batch_size{};
    std::size_t submitted_pass_count{};
    // Accepted passes left to the returned execution owner, not a sampled GPU pending count.
    std::size_t deferred_pass_count{};
    std::size_t physical_transient_texture_count{};
    std::size_t reused_transient_lifetime_count{};
    std::size_t transient_heap_count{}, aliased_texture_count{};
  };

  // Borrowed buffers must remain alive through execution. No transient buffers are allocated.
  [[nodiscard]] GraphBuffer
  ImportBuffer(rhi::BufferHandle buffer,
               rhi::BufferAccess initial_access = rhi::BufferAccess::Undefined,
               rhi::QueueType initial_queue = rhi::QueueType::Graphics);
  [[nodiscard]] GraphTexture ImportTexture(rhi::TextureHandle texture,
                                           const rhi::TextureDescriptor &descriptor);
  [[nodiscard]] GraphTexture CreateTransientTexture(const rhi::TextureDescriptor &descriptor);
  [[nodiscard]] std::size_t AddPass(PassDescriptor descriptor);
  [[nodiscard]] GraphTexture ImportExternalTexture(const rhi::TextureDescriptor &descriptor);
  [[nodiscard]] std::size_t
  AddExternalPass(std::string name, std::vector<TextureUse> reads, std::vector<TextureUse> writes,
                  std::function<void(const ExternalPassContext &)> execute);
  void ExecuteExternal();
  void AddDependency(std::size_t before, std::size_t after);
  void Compile();
  void Execute(rhi::Device &device);
  void Execute(rhi::Device &device, const ExecutionOptions &options);
  // Explicit admission, no synchronous fallback. Every recording job joins before return.
  [[nodiscard]] RenderGraphExecution ExecuteDeferred(rhi::Device &device);
  [[nodiscard]] RenderGraphExecution ExecuteDeferred(rhi::Device &device,
                                                     const ExecutionOptions &options);
  [[nodiscard]] std::span<const std::size_t> ExecutionOrder() const noexcept {
    return execution_order_;
  }
  [[nodiscard]] Statistics GetStatistics() const noexcept { return statistics_; }

private:
  RenderGraphExecution ExecuteImpl(rhi::Device &device, const ExecutionOptions &options,
                                   bool deferred_submission);
  struct TextureRecord final {
    rhi::TextureDescriptor descriptor;
    rhi::TextureHandle imported;
    bool transient{};
    std::size_t first_use{};
    std::size_t last_use{};
    bool external{};
  };
  struct BufferRecord final {
    rhi::BufferHandle imported;
    rhi::BufferAccess initial_access;
    rhi::QueueType initial_queue;
  };
  struct PlannedTextureBarrier final {
    GraphTexture texture;
    rhi::ResourceState before;
    rhi::ResourceState after;
    rhi::QueueType source_queue;
    rhi::QueueType destination_queue;
  };
  std::vector<TextureRecord> textures_;
  std::vector<BufferRecord> buffers_;
  std::vector<std::vector<PlannedTextureBarrier>> texture_barriers_;
  std::vector<std::vector<rhi::BufferBarrier>> buffer_barriers_;
  std::vector<PassDescriptor> passes_;
  std::vector<std::vector<std::size_t>> explicit_edges_;
  std::vector<std::size_t> execution_order_;
  std::vector<std::vector<std::size_t>> predecessors_;
  Statistics statistics_;
  bool compiled_{false};
};
} // namespace nexora::renderer
