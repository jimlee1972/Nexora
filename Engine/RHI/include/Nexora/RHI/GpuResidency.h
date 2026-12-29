#pragma once
#include "Nexora/RHI/DeviceSession.h"
#include <algorithm>
#include <tuple>
#include <variant>

namespace nexora::rhi {
// One logical asset per index. The builder retains the sources across device replacement.
struct ResidencyPlan {
  using Reload = std::function<TextureHandle(Device &)>;
  struct Filtered {
    TextureDescriptor descriptor;
    TextureEncoding encoding{};
    std::vector<std::vector<std::byte>> levels;
    std::uint64_t Begin(Device &device) const {
      std::vector<std::span<const std::byte>> spans(levels.begin(), levels.end());
      const SampledUpload checked(descriptor, encoding, spans);
      const bool aligned = !(descriptor.width % 4 || descriptor.height % 4);
      if (encoding == TextureEncoding::Raw ||
          (device.SupportsSampled(encoding) &&
           (device.GetBackend() != Backend::Direct3D12 || aligned)))
        return device.BeginSampledUpload(descriptor, encoding, spans);
      std::vector<std::vector<std::byte>> decoded;
      for (unsigned i = 0; i < checked.count; ++i) {
        auto d = descriptor;
        d.width = checked.levels[i].width;
        d.height = checked.levels[i].height;
        decoded.push_back(detail::ExpandBlocks(d, encoding, spans[i]));
        spans[i] = decoded.back();
      }
      return device.BeginSampledUpload(descriptor, TextureEncoding::Raw, spans);
    }
  };
  struct Asset {
    std::variant<ResourcePlan::Buffer, ResourcePlan::Texture, Reload, Filtered> source;
    unsigned priority{};
    bool pinned{};
  };
  std::vector<Asset> assets;
  struct Mips {
    std::size_t first{}, count{};
  };
  // Independent shader textures permit eviction at level granularity.
  Mips AddMips(TextureDescriptor d, TextureEncoding encoding,
               std::vector<std::vector<std::byte>> levels, unsigned priority = 0) {
    Mips range{assets.size(), levels.size()};
    std::vector<Asset> staged;
    for (auto &level : levels) {
      if (!d.width || !d.height)
        throw std::invalid_argument("extra mip level");
      ResourcePlan::Texture source{d, std::move(level), {}, encoding};
      source.Validate();
      staged.push_back({std::move(source), priority});
      if (d.width == 1 && d.height == 1)
        d.width = 0;
      else {
        d.width = d.width > 1 ? d.width / 2 : 1;
        d.height = d.height > 1 ? d.height / 2 : 1;
      }
    }
    if (!range.count || d.width)
      throw std::invalid_argument("incomplete mip chain");
    assets.reserve(assets.size() + staged.size());
    for (auto &item : staged)
      assets.push_back(std::move(item));
    return range;
  }
};

// A session resource owner. All handles belong to this device and expire at eviction.
// Acquire pins a handle through Seal, then through completion of the supplied submission.
class GpuResidency final {
  struct Slot {
    BufferHandle buffer{};
    TextureHandle texture{};
    std::uint64_t ticket{};
    std::uint64_t fence{}, use{};
    unsigned priority{};
    bool pinned{}, recording{}, seen{};
    bool Loaded() const noexcept { return buffer.IsValid() || texture.IsValid(); }
  };
  Device &device_;
  std::shared_ptr<const ResidencyPlan> plan_;
  std::vector<Slot> slots_;
  std::uint64_t clock_{}, evictions_{}, reloads_{};

  // Slots are sized once at construction. Only scan active transfers during a poll.
  std::array<Slot *, Device::MaxUploads> active_{};
  void Publish() {
    if (device_.RequiresRecreation())
      throw DeviceLostError("residency device lost");
    for (auto &pending : active_) {
      if (!pending)
        continue;
      auto &slot = *pending;
      auto handle = device_.PollColorUpload(slot.ticket);
      if (!handle.IsValid())
        continue;
      slot.texture = handle;
      slot.use = ++clock_;
      if (slot.seen)
        ++reloads_;
      slot.seen = true;
      slot.ticket = 0;
      pending = nullptr;
    }
  }
  void Load(Slot &slot, const ResidencyPlan::Asset &asset) {
    if (auto *b = std::get_if<ResourcePlan::Buffer>(&asset.source)) {
      if (b->initial.empty() || b->initial.size() != b->descriptor.size)
        throw std::invalid_argument("resident buffer needs complete CPU contents");
      auto handle = device_.CreateBuffer(b->descriptor);
      if (!handle.IsValid())
        throw std::runtime_error("invalid resident buffer");
      try {
        device_.WriteBuffer(handle, 0, b->initial);
      } catch (const DeviceLostError &) {
        throw;
      } catch (...) {
        device_.DestroyBuffer(handle);
        throw;
      }
      slot.buffer = handle;
    } else if (auto *t = std::get_if<ResourcePlan::Texture>(&asset.source)) {
      const auto &d = t->descriptor;
      t->Validate();
      auto handle = device_.CreateTexture(d);
      if (!handle.IsValid())
        throw std::runtime_error("invalid resident texture");
      try {
        t->Write(device_, handle);
      } catch (const DeviceLostError &) {
        throw;
      } catch (...) {
        device_.DestroyTexture(handle);
        throw;
      }
      slot.texture = handle;
    } else {
      slot.texture = std::get<ResidencyPlan::Reload>(asset.source)(device_);
      if (!slot.texture.IsValid())
        throw std::runtime_error("invalid regenerated texture");
    }
    if (slot.seen)
      ++reloads_;
    slot.seen = true;
  }
  Slot &Acquire(std::size_t id, bool buffer) {
    auto &slot = slots_.at(id);
    const auto &asset = plan_->assets.at(id);
    if (buffer != std::holds_alternative<ResourcePlan::Buffer>(asset.source))
      throw std::invalid_argument("residency asset kind mismatch");
    if (device_.RequiresRecreation())
      throw DeviceLostError("residency device lost");
    if (slot.Loaded() && ((buffer && slot.buffer == device_.GpuMemoryUsage().pending_buffer) ||
                          (!buffer && device_.IsTextureMoving(slot.texture))))
      throw std::logic_error("resource relocation still pending");
    if (slot.ticket) {
      Publish();
      if (slot.ticket)
        throw std::logic_error("texture upload still pending");
    }
    if (!slot.Loaded()) {
      if (std::holds_alternative<ResidencyPlan::Filtered>(asset.source))
        throw std::logic_error("prefetch filtered texture before use");
      for (;;) {
        try {
          Load(slot, asset);
          break;
        } catch (const GpuBudgetExceeded &) {
          if (!EvictOne(slot.priority))
            throw;
        }
      }
    }
    slot.use = ++clock_;
    slot.recording = true;
    return slot;
  }

public:
  explicit GpuResidency(Device &device, std::shared_ptr<const ResidencyPlan> plan)
      : device_(device), plan_(std::move(plan)) {
    if (!plan_)
      throw std::invalid_argument("missing residency plan");
    for (const auto &asset : plan_->assets) {
      auto &slot = slots_.emplace_back();
      slot.priority = asset.priority;
      slot.pinned = asset.pinned;
    }
  }
  GpuResidency(const GpuResidency &) = delete;
  GpuResidency &operator=(const GpuResidency &) = delete;
  static auto Builder(ResidencyPlan plan) {
    return [source = std::make_shared<const ResidencyPlan>(std::move(plan))](Device &device) {
      return std::make_unique<GpuResidency>(device, source);
    };
  }
  [[nodiscard]] BufferHandle Buffer(std::size_t id) { return Acquire(id, true).buffer; }
  [[nodiscard]] TextureHandle Texture(std::size_t id) { return Acquire(id, false).texture; }
  // False means pending or busy. Poll each frame, even when the requested level changes.
  [[nodiscard]] bool Prefetch(std::size_t id) {
    Publish();
    auto &slot = slots_.at(id);
    const auto *source = std::get_if<ResourcePlan::Texture>(&plan_->assets.at(id).source);
    auto *chain = std::get_if<ResidencyPlan::Filtered>(&plan_->assets.at(id).source);
    if (!source && !chain)
      throw std::invalid_argument("prefetch needs CPU texture data");
    if (device_.RequiresRecreation())
      throw DeviceLostError("residency device lost");
    if (slot.Loaded())
      return !device_.IsTextureMoving(slot.texture);
    if (slot.ticket)
      return false;
    auto next = std::find(active_.begin(), active_.end(), nullptr);
    if (next == active_.end())
      return false;
    std::vector<std::byte> scratch;
    auto pixels = source ? source->Pixels(scratch) : std::span<const std::byte>{};
    for (;;) {
      try {
        slot.ticket =
            chain ? chain->Begin(device_) : device_.BeginColorUpload(source->descriptor, pixels);
        if (slot.ticket)
          *next = &slot;
        return false;
      } catch (const GpuBudgetExceeded &) {
        if (!EvictOne(slot.priority))
          throw;
      }
    }
  }
  [[nodiscard]] TextureHandle Stream(ResidencyPlan::Mips range, std::size_t level) {
    if (level >= range.count || range.first > slots_.size() ||
        range.count > slots_.size() - range.first)
      throw std::out_of_range("invalid mip range");
    Publish();
    const auto desired = range.first + level;
    TextureHandle fallback{};
    for (auto i = desired; i < range.first + range.count; ++i)
      if (slots_[i].texture.IsValid() && !device_.IsTextureMoving(slots_[i].texture)) {
        fallback = Texture(i);
        if (i == desired)
          return fallback;
        break;
      }
    // Bootstrap the smallest level first. Protect any fallback through Seal.
    const auto next = fallback.IsValid() ? desired : range.first + range.count - 1;
    try {
      if (Prefetch(next))
        return Texture(next);
    } catch (const GpuBudgetExceeded &) {
      if (!fallback.IsValid())
        throw;
    }
    return fallback;
  }
  void Prioritize(std::size_t id, unsigned priority, bool pinned) {
    auto &slot = slots_.at(id);
    slot.priority = priority;
    slot.pinned = pinned;
  }
  // Zero is only for discarded recordings or CPU-only access.
  void Seal(std::uint64_t submission) {
    for (auto &slot : slots_)
      if (slot.recording) {
        slot.fence = (std::max)(submission, slot.fence);
        slot.recording = false;
      }
    Maintain();
  }
  bool EvictOne(unsigned maximumPriority = ~0U) {
    device_.CollectCompletedSubmissions();
    const auto completed = device_.CompletedSubmissionValue();
    if (device_.RequiresRecreation())
      throw DeviceLostError("residency completion failed");
    const auto usage = device_.GpuMemoryUsage();
    Slot *best = nullptr;
    for (auto &slot : slots_) {
      if (!slot.Loaded() || slot.priority > maximumPriority || slot.recording || slot.pinned ||
          slot.fence > completed ||
          (slot.buffer.IsValid() && slot.buffer == usage.pending_buffer) ||
          (slot.texture.IsValid() && device_.IsTextureMoving(slot.texture)))
        continue;
      if (!best || std::tie(slot.priority, slot.use) < std::tie(best->priority, best->use))
        best = &slot;
    }
    if (!best)
      return false;
    if (best->buffer.IsValid())
      device_.RetireBuffer(best->buffer);
    else
      device_.RetireTexture(best->texture);
    best->buffer = {};
    best->texture = {};
    best->fence = 0;
    ++evictions_;
    device_.TrimGpuMemory();
    return true;
  }
  bool Maintain() {
    Publish();
    const auto usage = device_.GpuMemoryUsage();
    const auto hot = [](auto used, auto limit) { return limit && used >= limit - limit / 10; };
    return (usage.over_budget_bytes || usage.heap_over_budget_bytes ||
            hot(usage.reserved_bytes, usage.budget_bytes) ||
            hot(usage.adapter_reserved_bytes, usage.adapter_budget_bytes)) &&
           EvictOne();
  }
  bool Resident(std::size_t id) const { return slots_.at(id).Loaded(); }
  std::uint64_t Evictions() const { return evictions_; }
  std::uint64_t Reloads() const { return reloads_; }
};
} // namespace nexora::rhi
