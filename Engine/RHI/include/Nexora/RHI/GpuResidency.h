#pragma once
#include "Nexora/RHI/BlockTexture.h"
#include "Nexora/RHI/DeviceSession.h"
#include <algorithm>
#include <set>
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
    static Filtered FromContainer(std::span<const std::byte> file) {
      const auto parsed = BlockTexture::Parse(file);
      Filtered out{{parsed.width, parsed.height, TextureFormat::Rgba8Unorm,
                    ResourceState::ShaderRead, "block texture"},
                   parsed.encoding,
                   {}};
      for (auto level : parsed.levels)
        out.levels.emplace_back(level.begin(), level.end());
      return out;
    }
    template <class F>
    std::uint64_t Visit(Device &device, unsigned base, SampledRegion area, F send) const {
      std::vector<std::span<const std::byte>> spans(levels.begin(), levels.end());
      const SampledUpload all(descriptor, encoding, spans);
      if (base >= all.count)
        throw std::out_of_range("mip base");
      auto tail = descriptor;
      tail.width = all.levels[base].width;
      tail.height = all.levels[base].height;
      spans.erase(spans.begin(), spans.begin() + base);
      const SampledUpload checked(tail, encoding, spans);
      const bool aligned = !(tail.width % 4 || tail.height % 4);
      if (encoding == TextureEncoding::Raw ||
          (device.SupportsSampled(encoding) &&
           (device.GetBackend() != Backend::Direct3D12 || aligned)))
        return send(
            SampledUpload(tail, encoding, spans, base, descriptor.width, descriptor.height, area));
      std::vector<std::vector<std::byte>> decoded;
      for (unsigned i = 0; i < checked.count; ++i) {
        auto d = tail;
        d.width = checked.levels[i].width;
        d.height = checked.levels[i].height;
        decoded.push_back(detail::ExpandBlocks(d, encoding, spans[i]));
        spans[i] = decoded.back();
      }
      return send(SampledUpload(tail, TextureEncoding::Raw, spans, base, descriptor.width,
                                descriptor.height, area));
    }
    std::uint64_t Begin(Device &device, unsigned base, SampledRegion area = {}) const {
      return Visit(device, base, area, [&](const SampledUpload &upload) {
        std::array<std::span<const std::byte>, 32> data{};
        for (unsigned i = 0; i < upload.count; ++i)
          data[i] = upload.levels[i].bytes;
        return device.BeginSampledUpload(upload.descriptor, upload.encoding,
                                         std::span(data).first(upload.count), base,
                                         descriptor.width, descriptor.height, area);
      });
    }
  };
  struct Asset {
    std::variant<ResourcePlan::Buffer, ResourcePlan::Texture, Reload, Filtered> source;
    unsigned priority{};
    bool pinned{};
    unsigned initialSparsePages{8};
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
    unsigned base{}, requested{}, reservedPages{}, requestedPages{};
    SampledRegion area{}, requestedArea{};
    SampledUpload::Pages pages{}, nextPages{};
    std::vector<SampledRegion> additions;
    SampledRegion pendingTile{};
    std::size_t pendingIndex{};
    TextureHandle previous{};
    std::uint64_t previousFence{};
    std::uint64_t fence{}, use{};
    unsigned priority{};
    bool pinned{}, recording{}, seen{};
    bool Patching() const noexcept { return ticket && !pendingTile.Full(); }
    bool Loaded() const noexcept { return buffer.IsValid() || texture.IsValid(); }
  };
  Device &device_;
  std::shared_ptr<const ResidencyPlan> plan_;
  std::vector<Slot> slots_;
  std::vector<TextureHandle> idle_;
  std::vector<BufferHandle> buffers_;
  std::uint64_t clock_{}, evictions_{}, reloads_{}, recycled_tiles_{};

  // Slots are sized once at construction. Only scan active transfers during a poll.
  std::array<Slot *, Device::MaxUploads> active_{};
  void Publish() {
    if (device_.RequiresRecreation())
      throw DeviceLostError("residency device lost");
    for (auto &pending : active_) {
      if (!pending)
        continue;
      auto &slot = *pending;
      if (slot.ticket) {
        if (slot.recording)
          continue;
        auto handle = device_.PollColorUpload(slot.ticket);
        if (!handle.IsValid())
          continue;
        if (handle == slot.texture) {
          if (slot.pendingIndex == slot.additions.size())
            slot.additions.push_back(slot.pendingTile);
          else {
            slot.additions.at(slot.pendingIndex) = slot.pendingTile;
            ++recycled_tiles_;
          }
          slot.use = ++clock_;
          slot.ticket = 0;
          pending = nullptr;
          continue;
        }
        slot.pages = slot.nextPages;
        slot.reservedPages = slot.requestedPages;
        slot.additions.clear();
        slot.previous = slot.texture;
        slot.previousFence = slot.fence;
        slot.fence = 0;
        slot.base = slot.requested;
        slot.area = slot.requestedArea;
        slot.texture = handle;
        slot.use = ++clock_;
        if (slot.seen)
          ++reloads_;
        slot.seen = true;
        slot.ticket = 0;
      }
      if (slot.previous.IsValid()) {
        device_.CollectCompletedSubmissions();
        if (device_.RequiresRecreation())
          throw DeviceLostError("mip retirement failed");
        if (device_.CompletedSubmissionValue() < slot.previousFence)
          continue;
        device_.RetireTexture(slot.previous);
        slot.previous = {};
      }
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
    if (slot.Patching())
      throw std::logic_error("tile upload still pending");
    if (slot.Loaded() && ((buffer && slot.buffer == device_.GpuMemoryUsage().pending_buffer) ||
                          (!buffer && device_.IsTextureMoving(slot.texture))))
      throw std::logic_error("resource relocation still pending");
    if (slot.ticket && !slot.Loaded()) {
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
    idle_.reserve(plan_->assets.size());
    buffers_.reserve(plan_->assets.size());
    for (const auto &asset : plan_->assets) {
      auto &slot = slots_.emplace_back();
      if (!asset.initialSparsePages || asset.initialSparsePages > 256)
        throw std::invalid_argument("invalid initial sparse page reserve");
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
  [[nodiscard]] std::optional<unsigned> ResidentBase(std::size_t id) const {
    const auto &slot = slots_.at(id);
    if (slot.Patching() || !slot.texture.IsValid())
      return {};
    return slot.base;
  }
  [[nodiscard]] std::optional<SampledRegion> ResidentRegion(std::size_t id) const {
    const auto &slot = slots_.at(id);
    if (slot.Patching() || !slot.texture.IsValid())
      return {};
    return slot.area;
  }
  // Grow an immutable sampled mip in place, one previously unmapped tile per poll.
  // A bounded spare-page reserve is charged on first allocation.
  [[nodiscard]] bool PrefetchRegions(std::size_t id, unsigned base,
                                     std::span<const SampledRegion> areas) {
    return Regions(id, base, areas, false);
  }
  // The caller replaces the previous sampling window. Only tiles outside the
  // new filtering footprint can be reused once all earlier readers finish.
  [[nodiscard]] bool StreamRegions(std::size_t id, unsigned base,
                                   std::span<const SampledRegion> areas) {
    return Regions(id, base, areas, true);
  }

private:
  bool Regions(std::size_t id, unsigned base, std::span<const SampledRegion> areas, bool recycle) {
    Publish();
    auto &slot = slots_.at(id);
    auto *source = std::get_if<ResidencyPlan::Filtered>(&plan_->assets.at(id).source);
    if (!source || areas.empty() || areas.size() > 64 || base > 14 || base >= source->levels.size())
      throw std::invalid_argument("invalid sampled regions");
    const unsigned width = (std::max)(1u, source->descriptor.width >> base),
                   height = (std::max)(1u, source->descriptor.height >> base);
    for (auto area : areas)
      area.Validate(width, height);
    if (slot.ticket || slot.previous.IsValid())
      return false;
    if (std::ranges::any_of(areas, [](auto area) { return area.Full(); }))
      return Prefetch(id, base);
    const auto initial = plan_->assets[id].initialSparsePages;
    if (!slot.Loaded() || slot.base != base)
      return Request(id, base, areas.front(), initial);
    if (device_.IsTextureMoving(slot.texture))
      return false;
    if (slot.area.Full())
      return true;
    const auto [w, h, capacity] = slot.pages;
    if (!w || !h)
      return Prefetch(id, base);
    auto coverage = [&](SampledRegion a) {
      if (a.Full())
        return SampledRegion{0, 0, width, height};
      const auto x = (a.x ? a.x - 1 : 0) / w * w, y = (a.y ? a.y - 1 : 0) / h * h;
      return SampledRegion{x, y, (std::min)(width, (a.x + a.width + w) / w * w) - x,
                           (std::min)(height, (a.y + a.height + h) / h * h) - y};
    };
    auto first = coverage(slot.area);
    auto expand = [&] {
      // Size a replacement once for the complete window. Limit sparse metadata
      // even if the request covers millions of texels.
      unsigned left = first.x, top = first.y, right = left + first.width,
               bottom = top + first.height;
      auto include = [&](SampledRegion b) {
        left = (std::min)(left, b.x);
        top = (std::min)(top, b.y);
        right = (std::max)(right, b.x + b.width);
        bottom = (std::max)(bottom, b.y + b.height);
      };
      std::set<std::pair<unsigned, unsigned>> needed;
      if (!recycle || slot.pinned)
        for (auto old : slot.additions) {
          include(old);
          needed.emplace(old.x, old.y);
        }
      for (auto region : areas) {
        const auto box = coverage(region);
        include(box);
        for (unsigned y = box.y; y < box.y + box.height && needed.size() <= 256; y += h)
          for (unsigned x = box.x; x < box.x + box.width && needed.size() <= 256; x += w)
            if (x < first.x || x >= first.x + first.width || y < first.y ||
                y >= first.y + first.height)
              needed.emplace(x, y);
      }
      if (needed.size() > capacity && needed.size() <= 256 && capacity == slot.reservedPages) {
        const auto tiles = [&](unsigned x, unsigned y) {
          return ((x + w - 1) / w) * ((y + h - 1) / h);
        };
        const auto limit = tiles(width, height) - tiles(first.width, first.height);
        const auto pages = (std::min)(limit, (std::max)(static_cast<unsigned>(needed.size()),
                                                        (std::min)(256u, capacity * 2)));
        device_.CollectCompletedSubmissions();
        if (slot.recording || slot.fence > device_.CompletedSubmissionValue())
          return false;
        // Retry with exactly the missing pages before evicting another asset.
        auto target = pages;
        for (;;) {
          try {
            if (!device_.GrowSampledPages(slot.texture, capacity, target))
              break;
            slot.pages.capacity = slot.reservedPages = target;
            return false;
          } catch (const GpuBudgetExceeded &) {
            if (target == needed.size()) {
              EvictOne(slot.priority, &slot);
              return false;
            }
            target = static_cast<unsigned>(needed.size());
          }
        }
        if (recycle && !slot.pinned)
          return Request(id, base, slot.area, pages);
      }
      if (left == 0 && top == 0 && right == width && bottom == height)
        return Prefetch(id, base);
      return Request(id, base, {left, top, right - left, bottom - top}, initial);
    };
    for (auto a : areas) {
      auto box = coverage(a);
      for (unsigned y = box.y; y < box.y + box.height; y += h)
        for (unsigned x = box.x; x < box.x + box.width; x += w) {
          if (x >= first.x && x < first.x + first.width && y >= first.y &&
              y < first.y + first.height)
            continue;
          SampledRegion tile{x, y, (std::min)(width - x, w), (std::min)(height - y, h)};
          if (std::find(slot.additions.begin(), slot.additions.end(), tile) != slot.additions.end())
            continue;
          auto index = slot.additions.size();
          if (index >= capacity) {
            if (!recycle || slot.pinned)
              return expand();
            // Inspect the full request before choosing a victim, including later rectangles.
            auto victim = std::ranges::find_if(slot.additions, [&](SampledRegion old) {
              return std::ranges::none_of(areas, [&](SampledRegion region) {
                const auto bounds = coverage(region);
                return old.x >= bounds.x && old.x < bounds.x + bounds.width && old.y >= bounds.y &&
                       old.y < bounds.y + bounds.height;
              });
            });
            if (victim == slot.additions.end())
              return expand();
            index = static_cast<std::size_t>(victim - slot.additions.begin());
          }
          device_.CollectCompletedSubmissions();
          if (slot.recording || slot.fence > device_.CompletedSubmissionValue())
            return false;
          auto next = std::find(active_.begin(), active_.end(), nullptr);
          if (next == active_.end())
            return false;
          slot.additions.reserve(capacity);
          slot.ticket = source->Visit(device_, base, tile, [&](SampledUpload upload) {
            upload.patch = static_cast<unsigned>(index + 1);
            if (index < slot.additions.size())
              upload.release = slot.additions[index];
            upload.count = 1;
            return device_.Begin(upload.descriptor, upload.levels[0].bytes, &upload, slot.texture);
          });
          if (slot.ticket) {
            slot.pendingTile = tile;
            slot.pendingIndex = index;
            *next = &slot;
          }
          return false;
        }
    }
    return true;
  }

public:
  [[nodiscard]] bool Prefetch(std::size_t id, unsigned base = 0, SampledRegion area = {}) {
    return Request(id, base, area, 0);
  }

private:
  bool Request(std::size_t id, unsigned base, SampledRegion area, unsigned spare) {
    const bool grow = spare != 0;
    Publish();
    auto &slot = slots_.at(id);
    const auto *source = std::get_if<ResourcePlan::Texture>(&plan_->assets.at(id).source);
    auto *chain = std::get_if<ResidencyPlan::Filtered>(&plan_->assets.at(id).source);
    if (!source && !chain)
      throw std::invalid_argument("prefetch needs CPU texture data");
    if (device_.RequiresRecreation())
      throw DeviceLostError("residency device lost");
    if (base && (!chain || base >= chain->levels.size()))
      throw std::out_of_range("mip base");
    if (!area.Full()) {
      if (!chain || base > 14)
        throw std::invalid_argument("regional upload requires a filtered chain");
      area.Validate((std::max)(1u, chain->descriptor.width >> base),
                    (std::max)(1u, chain->descriptor.height >> base));
    }
    if (slot.Patching())
      return false;
    if (slot.Loaded() && slot.base == base && slot.area == area &&
        (!grow || spare <= slot.pages.capacity))
      return !device_.IsTextureMoving(slot.texture);
    if (slot.ticket || slot.previous.IsValid())
      return false;
    auto next = std::find(active_.begin(), active_.end(), nullptr);
    if (next == active_.end())
      return false;
    std::vector<std::byte> scratch;
    auto pixels = source ? source->Pixels(scratch) : std::span<const std::byte>{};
    for (;;) {
      try {
        slot.pendingTile = {};
        slot.nextPages = {0, 0, spare};
        slot.ticket =
            chain ? chain->Visit(device_, base, area,
                                 [&](SampledUpload upload) {
                                   if (!device_.SupportsSampled(upload.encoding))
                                     throw std::invalid_argument("unsupported sampled encoding");
                                   if (grow && !area.Full())
                                     upload.reserve = &slot.nextPages;
                                   return device_.Begin(upload.descriptor, upload.levels[0].bytes,
                                                        &upload);
                                 })
                  : device_.BeginColorUpload(source->descriptor, pixels);
        if (slot.ticket) {
          slot.requested = base;
          slot.requestedPages = spare;
          // Dense fallback and a packed finest mip already cover every request.
          slot.requestedArea = grow && !slot.nextPages.width ? SampledRegion{} : area;
          *next = &slot;
        }
        return false;
      } catch (const GpuBudgetExceeded &) {
        if (!EvictOne(slot.priority, &slot)) {
          if (!slot.Loaded())
            throw;
          // A promotion may keep the old tail. Allow a safe demotion to free its own quota.
          if (base <= slot.base || slot.pinned || slot.recording ||
              slot.fence > device_.CompletedSubmissionValue())
            return false;
          device_.RetireTexture(slot.texture);
          slot.texture = {};
          slot.fence = 0;
          ++evictions_;
          device_.TrimGpuMemory();
        }
      }
    }
  }

public:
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
    if (!Maintain() && !device_.RequiresRecreation()) {
      const auto completed = device_.CompletedSubmissionValue();
      idle_.clear();
      buffers_.clear();
      for (const auto &slot : slots_)
        if (!slot.recording && !slot.pinned && !slot.ticket && slot.fence <= completed) {
          if (slot.texture.IsValid())
            idle_.push_back(slot.texture);
          if (slot.buffer.IsValid())
            buffers_.push_back(slot.buffer);
        }
      (void)device_.MaintainIdleResources(idle_, buffers_, {200, 20});
    }
  }
  bool EvictOne(unsigned maximumPriority = ~0U) { return EvictOne(maximumPriority, nullptr); }

private:
  bool EvictOne(unsigned maximumPriority, const Slot *preserve) {
    device_.CollectCompletedSubmissions();
    const auto completed = device_.CompletedSubmissionValue();
    if (device_.RequiresRecreation())
      throw DeviceLostError("residency completion failed");
    const auto usage = device_.GpuMemoryUsage();
    Slot *best = nullptr;
    for (auto &slot : slots_) {
      if (&slot == preserve || slot.ticket || !slot.Loaded() || slot.priority > maximumPriority ||
          slot.recording || slot.pinned || slot.fence > completed ||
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

public:
  bool Maintain() {
    Publish();
    const auto usage = device_.GpuMemoryUsage();
    const auto hot = [](auto used, auto limit) { return limit && used >= limit - limit / 10; };
    return (usage.over_budget_bytes || usage.heap_over_budget_bytes ||
            hot(usage.reserved_bytes, usage.budget_bytes) ||
            hot(usage.adapter_reserved_bytes, usage.adapter_budget_bytes)) &&
           EvictOne();
  }
  bool Resident(std::size_t id) const {
    const auto &slot = slots_.at(id);
    return slot.Loaded() && !slot.Patching();
  }
  std::uint64_t Evictions() const { return evictions_; }
  std::uint64_t Reloads() const { return reloads_; }
  std::uint64_t RecycledTiles() const { return recycled_tiles_; }
};
} // namespace nexora::rhi
