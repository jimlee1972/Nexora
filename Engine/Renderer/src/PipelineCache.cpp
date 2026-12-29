#include "Nexora/Renderer/PipelineCache.h"

#include <atomic>
#include <condition_variable>
#include <exception>
#include <mutex>
#include <stdexcept>
#include <unordered_map>
#include <vector>

namespace nexora::renderer {
PipelineCacheKey MakePipelineCacheKey(const rhi::PipelineDescriptor &descriptor,
                                      std::uint64_t shader_generation) noexcept {
  return {descriptor.layout_hash,
          descriptor.shader_hash,
          shader_generation,
          descriptor.color_format,
          descriptor.type,
          descriptor.graphics_requirements,
          descriptor.topology,
          descriptor.patch_control_points,
          descriptor.graphics_shader,
          descriptor.shading_rate,
          descriptor.compute_shader,
          descriptor.allow_preview_shader_models,
          descriptor.sample_mips};
}
struct PipelineFuture::State final {
  std::atomic_bool ready{false};
  bool done{false};
  std::mutex mutex;
  std::condition_variable completed;
  std::exception_ptr failure;
  rhi::PipelineHandle pipeline;
};
bool PipelineFuture::IsReady() const noexcept {
  return state_ && state_->ready.load(std::memory_order_acquire);
}
void PipelineFuture::Wait() const {
  if (!state_)
    throw std::logic_error("pipeline future is invalid");
  std::unique_lock lock{state_->mutex};
  state_->completed.wait(lock, [this] { return state_->done; });
}
rhi::PipelineHandle PipelineFuture::Get() const {
  Wait();
  std::lock_guard lock{state_->mutex};
  if (state_->failure)
    std::rethrow_exception(state_->failure);
  if (!state_->ready.load(std::memory_order_acquire))
    throw std::logic_error("pipeline is not ready");
  return state_->pipeline;
}

struct PipelineCache::Implementation final {
  struct KeyHash final {
    std::size_t operator()(const PipelineCacheKey &key) const noexcept {
      auto hash = static_cast<std::size_t>(key.layout_hash);
      hash ^= static_cast<std::size_t>(key.shader_hash) + 0x9e3779b9U + (hash << 6U) + (hash >> 2U);
      hash ^= static_cast<std::size_t>(key.shader_generation) + 0x9e3779b9U + (hash << 6U) +
              (hash >> 2U);
      hash ^=
          static_cast<std::size_t>(key.color_format) + 0x9e3779b9U + (hash << 6U) + (hash >> 2U);
      hash ^= static_cast<std::size_t>(key.type) + 0x9e3779b9U + (hash << 6U) + (hash >> 2U);
      for (const auto value : {static_cast<std::size_t>(key.topology),
                               static_cast<std::size_t>(key.patch_control_points),
                               static_cast<std::size_t>(key.graphics_shader),
                               static_cast<std::size_t>(key.shading_rate),
                               static_cast<std::size_t>(key.compute_shader),
                               static_cast<std::size_t>(key.allow_preview_shader_models),
                               static_cast<std::size_t>(key.sample_mips)})
        hash ^= value + 0x9e3779b9U + (hash << 6U) + (hash >> 2U);
      const auto mix_version = [&hash](rhi::FeatureVersion version) {
        const auto value = (static_cast<std::size_t>(version.major) << 16U) | version.minor;
        hash ^= value + 0x9e3779b9U + (hash << 6U) + (hash >> 2U);
      };
      for (const auto version : key.graphics_requirements.minimum_tiers)
        mix_version(version);
      mix_version(key.graphics_requirements.minimum_dxil_shader_model);
      return hash;
    }
  };
  struct Entry final {
    std::shared_ptr<PipelineFuture::State> state;
    core::JobHandle job;
  };
  Implementation(rhi::Device &device, core::JobSystem &jobs) : device(device), jobs(jobs) {}
  rhi::Device &device;
  core::JobSystem &jobs;
  mutable std::mutex mutex;
  std::unordered_map<PipelineCacheKey, Entry, KeyHash> entries;
};
PipelineCache::PipelineCache(rhi::Device &device, core::JobSystem &jobs)
    : implementation_(std::make_unique<Implementation>(device, jobs)) {}
PipelineCache::~PipelineCache() {
  std::vector<Implementation::Entry> entries;
  {
    std::lock_guard lock{implementation_->mutex};
    for (const auto &[key, entry] : implementation_->entries) {
      (void)key;
      entries.push_back(entry);
    }
  }
  for (const auto &entry : entries) {
    try {
      implementation_->jobs.Wait(entry.job);
    } catch (...) {
      continue;
    }
    if (entry.state->ready.load(std::memory_order_acquire)) {
      implementation_->device.DestroyPipeline(entry.state->pipeline);
    }
  }
}
PipelineFuture PipelineCache::Request(const rhi::PipelineDescriptor &descriptor) {
  return Request(descriptor, 0);
}
PipelineFuture PipelineCache::Request(const rhi::PipelineDescriptor &descriptor,
                                      std::uint64_t shader_generation) {
  const auto key = MakePipelineCacheKey(descriptor, shader_generation);
  std::lock_guard lock{implementation_->mutex};
  if (const auto found = implementation_->entries.find(key);
      found != implementation_->entries.end()) {
    return {found->second.state, found->second.job};
  }
  auto state = std::make_shared<PipelineFuture::State>();
  auto job =
      implementation_->jobs.Submit({[this, state, descriptor](const core::CancellationToken &) {
                                      try {
                                        const auto pipeline =
                                            implementation_->device.CreatePipeline(descriptor);
                                        std::lock_guard state_lock{state->mutex};
                                        state->pipeline = pipeline;
                                        state->ready.store(true, std::memory_order_release);
                                        state->done = true;
                                      } catch (...) {
                                        std::lock_guard state_lock{state->mutex};
                                        state->failure = std::current_exception();
                                        state->done = true;
                                        state->completed.notify_all();
                                        throw;
                                      }
                                      state->completed.notify_all();
                                    },
                                    core::JobPriority::Normal,
                                    {},
                                    "Create pipeline"});
  implementation_->entries.emplace(key, Implementation::Entry{state, job});
  return {std::move(state), std::move(job)};
}
std::size_t PipelineCache::Size() const noexcept {
  std::lock_guard lock{implementation_->mutex};
  return implementation_->entries.size();
}
} // namespace nexora::renderer
