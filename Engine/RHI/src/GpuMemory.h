#pragma once

#include "Nexora/RHI/Device.h"
#include "Nexora/RHI/GpuBudget.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <list>
#include <map>
#include <mutex>
#include <source_location>
#include <vector>

namespace nexora::rhi::detail {
// Source rows are RGBA8. Write directly to native staging, including padded D3D/Metal rows.
inline void StageColor(std::byte *output, std::size_t stride, std::span<const std::byte> input,
                       std::size_t pitch, TextureFormat format) noexcept {
  for (std::size_t offset = 0; offset < input.size(); offset += pitch) {
    auto *row = output + (offset / pitch) * stride;
    const auto *source = input.data() + offset;
    if (format != TextureFormat::Bgra8Unorm)
      std::memcpy(row, source, pitch);
    else
      for (std::size_t i = 0; i < pitch; i += 4) {
        row[i] = source[i + 2];
        row[i + 1] = source[i + 1];
        row[i + 2] = source[i];
        row[i + 3] = source[i + 3];
      }
  }
}
inline void StagePatch(std::byte *output, std::size_t stride,
                       const SampledUpload::PatchLayout &layout, TextureFormat format) noexcept {
  for (unsigned y = 0; y < layout.rows; ++y)
    StageColor(output + y * stride, stride,
               layout.bytes.subspan(layout.offset + y * layout.stride, layout.pitch), layout.pitch,
               format);
}
struct BudgetSample {
  // Vulkan exposes up to 16 heaps. Other backends use one aggregate sample.
  static constexpr std::size_t MaxHeaps = 16;
  struct Heap {
    std::uint64_t budget{}, usage{};
  };
  GpuBudgetSource source{};
  std::uint64_t budget{}, usage{};
  std::array<Heap, MaxHeaps> heaps{};
  std::uint32_t heap_count{}, primary_heap{};
};
// Occupied ranges are the only metadata. Erasing a range coalesces both adjacent
// holes without allocating, so reclamation also works under memory pressure.
class GpuPages final {
  using Size = std::uint64_t;
  using Site = std::source_location;
  struct Allocation {
    Size bytes, id;
    GpuAllocationKind category;
    Site site;
    bool relocating;
  };
  Size allocation_id_{};
  struct Page final {
    Size id, bytes, kind;
    std::size_t heap;
    std::unique_ptr<GpuBudgetDomain::Reservation> admission;
    std::shared_ptr<void> native;
    std::map<Size, Allocation> occupied;
    bool cold{};
  };
  std::shared_ptr<GpuBudgetDomain> domain_;
  using Transition = bool (*)(void *, Size, void *, bool) noexcept;
  void *context_{};
  Transition transition_{};
  Size last_refusals_{};
  mutable std::mutex mutex_;
  std::list<Page> pages_;
  Size page_size_{}, next_id_{};
  bool retain_{}, automatic_{};
  Size cap_{}, detected_limit_{};
  std::size_t primary_heap_{};
  Size pipeline_bytes_{}, base_pipeline_{};
  GpuMemoryStatistics stats_{};
  std::vector<TextureHandle> pending_siblings_;
  struct HeapState {
    Size reserved{}, limit{UINT64_MAX};
  };
  std::array<HeapState, BudgetSample::MaxHeaps> heaps_{};
  static Size Headroom(Size budget, Size usage, Size managed) {
    const auto external = usage - (std::min)(usage, managed);
    const auto usable = budget - budget / 5;
    return usable - (std::min)(usable, external);
  }

  Size TrimLocked(Size limit, std::size_t heap = BudgetSample::MaxHeaps) noexcept {
    const bool global = heap == BudgetSample::MaxHeaps;
    const auto &reserved = global ? stats_.reserved_bytes : heaps_[heap].reserved;
    const auto before = stats_.reserved_bytes;
    for (auto it = pages_.begin(); it != pages_.end() && reserved > limit;) {
      if (!it->occupied.empty() || (!global && it->heap != heap)) {
        ++it;
        continue;
      }
      heaps_[it->heap].reserved -= it->bytes;
      stats_.reserved_bytes -= it->bytes;
      it = pages_.erase(it);
    }
    stats_.reclaimed_bytes += before - stats_.reserved_bytes;
    return before - stats_.reserved_bytes;
  }

  template <class F> static void Gaps(const Page &page, F visit) {
    Size cursor{};
    for (const auto &[offset, allocation] : page.occupied) {
      if (cursor < offset)
        visit(cursor, offset);
      cursor = offset + allocation.bytes;
    }
    if (cursor < page.bytes)
      visit(cursor, page.bytes);
  }

public:
  using Category = GpuAllocationKind;
  struct Range final {
    GpuPages *pool{};
    Page *page{};
    Size offset{}, bytes{}, alignment{};
    bool alias{};
    Category category{};
    Size active{}, submitted{}, sequence{};
    void Use(Size key, Size value, Size order) noexcept {
      if (alias && (value > submitted || (value == submitted && order >= sequence))) {
        active = key;
        submitted = value;
        sequence = order;
      }
    }
    bool IsPaged() const noexcept { return page->kind != 0; }
    Range() = default;
    Range(const Range &) = delete;
    Range &operator=(const Range &) = delete;
    ~Range() {
      if (pool)
        pool->Release(*this);
    }
    template <class Native> Native &Storage() const {
      return *static_cast<Native *>(page->native.get());
    }
  };
  using Lease = std::shared_ptr<Range>;
  void Configure(const DeviceCreationOptions &options) {
    stats_.budget_bytes = options.gpu_memory_budget_bytes;
    automatic_ = options.auto_gpu_memory_budget;
    pipeline_bytes_ = options.gpu_pipeline_reserve_bytes;
    cap_ = stats_.budget_bytes ? stats_.budget_bytes : UINT64_MAX;
    if (automatic_ || stats_.budget_bytes)
      page_size_ = options.gpu_buffer_page_bytes;
    retain_ = options.enable_gpu_memory_reuse;
  }
  void Residency(GpuResidencyMode mode, void *context, Transition transition) {
    stats_.residency_mode = mode;
    context_ = context;
    transition_ = transition;
  }
  void Join(std::shared_ptr<GpuBudgetDomain> domain) { domain_ = std::move(domain); }
  bool Enabled() const noexcept { return page_size_ != 0; }

  // Only equal native memory classes may share a page. Dedicated charges (kind 0)
  // account for externally owned resources and never admit another allocation.
  template <class Factory>
  Lease Allocate(Size bytes, Size alignment, Size kind, Factory create,
                 const Range *before = nullptr, std::size_t heap = 0,
                 Category category = Category::Resource, Site site = Site::current(),
                 Size minimumGap = 0) {
    if (before)
      heap = before->page->heap;
    if ((minimumGap && !before) || heap >= heaps_.size() || !Enabled() || !bytes || !alignment ||
        (alignment & (alignment - 1)))
      throw std::invalid_argument("invalid GPU allocation");
    auto result = std::make_shared<Range>();
    std::lock_guard lock{mutex_};
    Page *best{};
    Size start{}, waste = UINT64_MAX;
    if (kind)
      for (auto &page : pages_) {
        // Compaction must not block on a driver residency restore.
        if (page.heap != heap || page.kind != kind ||
            (minimumGap && (&page == before->page || page.occupied.empty())) ||
            (before && (page.cold || page.id > before->page->id)))
          continue;
        Gaps(page, [&](Size begin, Size end) {
          const Size mask = alignment - 1;
          const Size padding = (alignment - (begin & mask)) & mask;
          if (padding > end - begin || (std::max)(bytes, minimumGap) > end - begin - padding)
            return;
          const Size offset = begin + padding;
          if (before && &page == before->page && offset >= before->offset)
            return;
          // Compaction fills the oldest page first. Ordinary admission uses best fit.
          if (!best || (before ? page.id < best->id : end - begin - bytes < waste)) {
            best = &page;
            start = offset;
            waste = end - begin - bytes;
          }
        });
      }
    if (before && !best)
      return {};
    auto &local = heaps_[heap];
    if (!before && (stats_.reserved_bytes > stats_.budget_bytes || local.reserved > local.limit))
      Refuse();
    if (best && best->cold) {
      if (!transition_(context_, best->kind, best->native.get(), true)) {
        ++stats_.residency_failures;
        TrimLocked(0);
        Refuse();
      }
      best->cold = false;
      ++stats_.residency_restores;
    }
    const bool fresh = !best;
    if (fresh) {
      if (bytes > stats_.budget_bytes || bytes > local.limit)
        Refuse();
      TrimLocked(local.limit - bytes, heap);
      if (local.reserved > local.limit - bytes)
        Refuse();
      TrimLocked(stats_.budget_bytes - bytes);
      const Size room =
          (std::min)(stats_.budget_bytes - stats_.reserved_bytes, local.limit - local.reserved);
      if (bytes > room)
        Refuse();
      Size capacity = kind && bytes < page_size_ && page_size_ <= room ? page_size_ : bytes;
      std::unique_ptr<GpuBudgetDomain::Reservation> admission;
      if (domain_) {
        if (domain_->Snapshot().Available() < bytes)
          TrimLocked(0);
        if (domain_->Snapshot().Available() < capacity)
          capacity = bytes;
        admission = std::make_unique<GpuBudgetDomain::Reservation>();
        if (!admission->Acquire(domain_, capacity, heap == primary_heap_))
          Refuse();
      }
      pages_.push_back(
          {++next_id_, capacity, kind, heap, std::move(admission), create(capacity), {}});
      best = &pages_.back();
    }
    try {
      Allocation allocation{bytes, ++allocation_id_, category, site, false};
      if (before) {
        allocation = before->page->occupied.at(before->offset);
        allocation.relocating = true;
      }
      if (!best->occupied.emplace(start, allocation).second)
        throw std::logic_error("GPU page overlap");
    } catch (...) {
      if (fresh)
        pages_.pop_back();
      throw;
    }
    if (fresh) {
      local.reserved += best->bytes;
      stats_.reserved_bytes += best->bytes;
      stats_.peak_bytes = (std::max)(stats_.peak_bytes, stats_.reserved_bytes);
    }
    ++stats_.allocation_count;
    stats_.live_bytes += bytes;
    result->page = best;
    result->offset = start;
    result->bytes = bytes;
    result->alignment = alignment;
    result->category = category;
    if (category == Category::Pipeline)
      stats_.pipeline_reserve_bytes += bytes;
    if (category == Category::Driver)
      stats_.driver_reserve_bytes += bytes;
    if (category == Category::Auxiliary)
      stats_.auxiliary_bytes += bytes;
    result->pool = this;
    return result;
  }

  Lease Charge(Size bytes, std::size_t heap = 0, Site site = Site::current()) {
    if (!Enabled())
      return {};
    return Allocate(
        bytes, 1, 0, [](Size) { return std::shared_ptr<void>{}; }, nullptr, heap,
        Category::Resource, site);
  }
  Lease Auxiliary(Size bytes, std::size_t heap = 0, Site site = Site::current()) {
    if (!Enabled())
      return {};
    if (bytes == UINT64_MAX)
      throw GpuBudgetExceeded{};
    return Allocate(
        bytes, 1, 0, [](Size) { return std::shared_ptr<void>{}; }, nullptr, heap,
        Category::Auxiliary, site);
  }
  Lease InitializeReserves(const DeviceCreationOptions &options, Site site = Site::current()) {
    auto driver = options.gpu_driver_reserve_bytes;
    if (Automatic() && options.calibrate_gpu_reserves) {
      const auto estimate = GpuReserveEstimate::From(stats_.budget_bytes);
      if (!driver)
        driver = estimate.driver;
      if (pipeline_bytes_ == (64ULL << 10))
        base_pipeline_ = pipeline_bytes_ = estimate.pipeline;
    }
    return ReserveDriver(driver, site);
  }
  Lease ReservePipeline(Site site = Site::current()) {
    Size bytes;
    {
      std::lock_guard lock{mutex_};
      bytes = pipeline_bytes_;
    }
    return ReserveInternal(Category::Pipeline, bytes, site);
  }
  Lease ReserveDriver(Size bytes, Site site = Site::current()) {
    return ReserveInternal(Category::Driver, bytes, site);
  }

private:
  Lease ReserveInternal(Category category, Size bytes, Site site) {
    if (!Enabled() || !bytes)
      return {};
    std::size_t heap;
    {
      std::lock_guard lock{mutex_};
      heap = primary_heap_;
    }
    return Allocate(
        bytes, 1, 0, [](Size) { return std::shared_ptr<void>{}; }, nullptr, heap, category, site);
  }

public:
  // Only the coordinator changes automatic policy.
  bool Automatic() const noexcept { return automatic_; }
  void Refresh(BudgetSample sample) {
    std::lock_guard lock{mutex_};
    if (!automatic_)
      throw std::logic_error("automatic budget disabled");
    if (sample.heap_count > heaps_.size() ||
        (sample.heap_count && sample.primary_heap >= sample.heap_count))
      throw std::invalid_argument("invalid GPU heap sample");
    stats_.reported_budget_bytes = sample.budget;
    stats_.reported_usage_bytes = sample.usage;
    stats_.budget_source = sample.source;
    // A host-visible allocation on another heap cannot offset local driver usage.
    const auto credit =
        sample.heap_count ? heaps_[sample.primary_heap].reserved : stats_.reserved_bytes;
    primary_heap_ = sample.heap_count ? sample.primary_heap : 0;
    stats_.unassigned_usage_bytes = sample.usage - (std::min)(sample.usage, credit);
    detected_limit_ = Headroom(sample.budget, sample.usage, credit);
    if (domain_) {
      const bool measured = sample.source == GpuBudgetSource::VulkanBudget ||
                            sample.source == GpuBudgetSource::DxgiBudget ||
                            sample.source == GpuBudgetSource::MetalWorkingSet;
      const auto shared = domain_->Refresh(sample.budget, sample.usage, measured);
      // Bound new pipeline estimates to twice the startup value. Existing leases
      // retain their original charge. Residual includes non-pipeline consumers.
      if (base_pipeline_ && measured) {
        const Size target = base_pipeline_ + (std::min)(base_pipeline_, shared.residual / 1024);
        pipeline_bytes_ = (7 * pipeline_bytes_ + target) / 8;
      }
      stats_.unassigned_usage_bytes = shared.residual;
      detected_limit_ = shared.limit;
      if (shared.Pressure() || last_refusals_ != shared.refusals)
        TrimLocked(0);
      last_refusals_ = shared.refusals;
    }
    for (std::size_t i = 0; i < heaps_.size(); ++i) {
      const auto &input = sample.heaps[i];
      auto &local = heaps_[i];
      local.limit =
          i < sample.heap_count ? Headroom(input.budget, input.usage, local.reserved) : UINT64_MAX;
      if (domain_ && i == primary_heap_)
        local.limit = detected_limit_;
      if (local.reserved > local.limit)
        TrimLocked(local.limit, i);
    }
    stats_.budget_bytes = (std::min)(cap_, detected_limit_);
    TrimLocked(stats_.budget_bytes);
    // Keep logical quota charged until destruction, even when a driver can evict storage.
    if (stats_.reserved_bytes &&
        stats_.reserved_bytes >= stats_.budget_bytes - stats_.budget_bytes / 5) {
      for (auto &page : pages_) {
        if (!page.kind || !page.occupied.empty() || page.cold)
          continue;
        if (transition_ && transition_(context_, page.kind, page.native.get(), false)) {
          page.cold = true;
          ++stats_.residency_drops;
        } else {
          if (transition_)
            ++stats_.residency_failures;
          TrimLocked(stats_.reserved_bytes - page.bytes);
        }
        break;
      }
    }
  }
  void SetBudget(Size limit) {
    std::lock_guard lock{mutex_};
    if (!Enabled())
      throw std::logic_error("GPU budget disabled");
    cap_ = limit;
    if (automatic_)
      limit = (std::min)(limit, detected_limit_);
    stats_.budget_bytes = limit;
    TrimLocked(limit);
  }
  Size Trim() {
    std::lock_guard lock{mutex_};
    return TrimLocked(0);
  }
  GpuMemoryProfile Profile(Size since) const {
    std::lock_guard lock{mutex_};
    GpuMemoryProfile profile;
    profile.checkpoint = allocation_id_;
    for (const auto &page : pages_) {
      auto &info = profile.pages.emplace_back();
      info.id = page.id;
      info.deprioritized = page.cold;
      info.heap = page.heap;
      info.memory_class = page.kind;
      info.capacity = page.bytes;
      Gaps(page, [&](Size begin, Size end) {
        info.free_bytes += end - begin;
        info.largest_gap = (std::max)(info.largest_gap, end - begin);
      });
      for (const auto &[offset, allocation] : page.occupied) {
        std::string_view file = allocation.site.file_name();
        file.remove_prefix(file.find_last_of("/\\") + 1);
        info.allocations.push_back({allocation.id, offset, allocation.bytes, allocation.category,
                                    std::string(file), allocation.site.line(),
                                    allocation.relocating});
        if (!allocation.relocating && allocation.id > since) {
          ++profile.outstanding_count;
          profile.outstanding_bytes += allocation.bytes;
        }
      }
    }
    return profile;
  }
  void RecordMaintenance(Size elapsed, bool skipped) {
    std::lock_guard lock{mutex_};
    stats_.maintenance_us = elapsed;
    if (skipped)
      ++stats_.maintenance_skips;
    else
      ++stats_.maintenance_steps;
  }
  // Page-local fragmentation can be zero even if an entire newer page
  // fits in an earlier gap. Only the maintenance caller needs these hints.
  // A hint maps a source page ID to its live bytes. Recheck all earlier
  // gaps with native alignment under the allocation lock before reserving.
  using Packing = std::map<Size, Size>;
  GpuMemoryStatistics Usage(Packing *packing = nullptr, unsigned threshold = 0) const {
    std::lock_guard lock{mutex_};
    if (packing)
      packing->clear();
    std::map<std::pair<std::size_t, Size>, Size> openings;
    auto out = stats_;
    if (domain_) {
      const auto shared = domain_->Snapshot();
      out.adapter_budget_bytes = shared.limit;
      out.unassigned_usage_bytes = shared.residual;
      out.adapter_usage_retained = shared.retained;
      out.feedback_reserve_bytes = shared.feedback;
      out.adapter_reserved_bytes = shared.reserved;
      out.adapter_refusals = shared.refusals;
    }
    out.next_pipeline_reserve_bytes = pipeline_bytes_;
    out.page_count = pages_.size();
    out.over_budget_bytes = out.reserved_bytes - (std::min)(out.reserved_bytes, out.budget_bytes);
    for (const auto &heap : heaps_)
      if (heap.reserved > heap.limit)
        out.heap_over_budget_bytes += heap.reserved - heap.limit;
    // Keep aggregate and local pressure separate. An exhausted host heap must
    // not cause the renderer to discard cached images from a different heap.
    for (auto &page : pages_) {
      if (page.cold)
        out.deprioritized_bytes += page.bytes;
      Size free{}, largest{};
      Gaps(page, [&](Size a, Size b) {
        free += b - a;
        largest = (std::max)(largest, b - a);
      });
      out.largest_free_range = (std::max)(out.largest_free_range, largest);
      out.fragmented_bytes += free - largest;
      if (page.occupied.empty())
        out.empty_bytes += page.bytes;
      else if (packing && free && page.kind && !page.cold) {
        // A page with room for only a fraction of the source may simply
        // spread live storage over more heaps. Reserve only against a
        // compatible older page that could absorb all remaining live bytes.
        auto &earlier = openings[{page.heap, page.kind}];
        if (earlier >= page.bytes - free && static_cast<long double>(free) * 100 >=
                                                static_cast<long double>(page.bytes) * threshold)
          packing->emplace(page.id, page.bytes - free);
        earlier = (std::max)(earlier, largest);
      }
    }
    return out;
  }

  // Reserve only earlier holes. Neither side can be recycled until completion.
  template <class Records, class Handle = TextureHandle>
  auto Plan(Records &records, Size completed, Lease &target, bool &busy, Size &selected,
            const std::span<const Handle> *allowed = nullptr,
            std::span<const void *const> uploading = {}, const Packing *packing = nullptr) ->
      typename Records::mapped_type * {
    using Record = typename Records::mapped_type;
    // Fully packed pages and trailing gaps cannot accept earlier records.
    struct Hole {
      Size page{}, offset{}, largest{};
    };
    std::map<std::pair<std::size_t, Size>, Hole> holes;
    if (!packing) {
      std::lock_guard lock{mutex_};
      for (const auto &page : pages_) {
        if (!page.kind || page.cold)
          continue;
        Gaps(page, [&](Size begin, Size end) {
          auto &hole = holes[{page.heap, page.kind}];
          if (!hole.page) {
            hole.page = page.id;
            hole.offset = begin;
          }
          hole.largest = (std::max)(hole.largest, end - begin);
        });
      }
    }
    std::vector<std::pair<Size, Record *>> order;
    for (auto &[key, record] : records) {
      if (!record.slice || !record.slice->page->kind)
        continue;
      if (allowed &&
          (record.slice->alias ||
           std::ranges::find(*allowed, Handle{static_cast<std::uint32_t>(key),
                                              static_cast<std::uint32_t>(static_cast<Size>(key) >>
                                                                         32)}) == allowed->end()))
        continue;
      const auto &range = *record.slice;
      if (packing) {
        if (!packing->contains(range.page->id))
          continue;
      } else {
        auto found = holes.find({range.page->heap, range.page->kind});
        if (found == holes.end())
          continue;
        const auto &hole = found->second;
        if (range.bytes > hole.largest || range.page->id < hole.page ||
            (range.page->id == hole.page && range.offset <= hole.offset))
          continue;
      }
      if (record.last_use > completed || range.submitted > completed ||
          std::ranges::find(uploading, static_cast<const void *>(&record)) != uploading.end()) {
        busy = true;
        continue;
      }
      order.emplace_back(key, &record);
    }
    std::sort(order.begin(), order.end(), [](const auto &a, const auto &b) {
      auto &x = *a.second->slice, &y = *b.second->slice;
      return x.page->id != y.page->id ? x.page->id > y.page->id : x.offset < y.offset;
    });
    for (auto [key, record] : order) {
      auto &old = *record->slice;
      target = Allocate(
          old.bytes, old.alignment, old.page->kind,
          [](Size) -> std::shared_ptr<void> {
            throw std::logic_error("compaction cannot grow residency");
          },
          &old, 0, old.category, Site::current(), packing ? packing->at(old.page->id) : 0);
      if (target) {
        selected = key;
        return record;
      }
    }
    return nullptr;
  }
  bool IsPending(TextureHandle handle) const {
    std::lock_guard lock{mutex_};
    return handle.IsValid() && (stats_.pending_texture == handle ||
                                std::find(pending_siblings_.begin(), pending_siblings_.end(),
                                          handle) != pending_siblings_.end());
  }
  bool IsPending(BufferHandle handle) const {
    std::lock_guard lock{mutex_};
    return handle.IsValid() && stats_.pending_buffer == handle;
  }
  void Pending(Size bytes, Size key = 0, bool texture = false, bool alias = false,
               std::vector<TextureHandle> siblings = {}) {
    std::lock_guard lock{mutex_};
    stats_.pending_move_bytes = bytes;
    pending_siblings_ = std::move(siblings);
    stats_.pending_alias_count = alias ? pending_siblings_.size() + 1 : 0;
    stats_.pending_texture = {};
    stats_.pending_buffer = {};
    auto index = static_cast<std::uint32_t>(key),
         generation = static_cast<std::uint32_t>(key >> 32);
    if (bytes) {
      if (texture)
        stats_.pending_texture = {index, generation};
      else
        stats_.pending_buffer = {index, generation};
    }
  }
  template <class Record> void Commit(Record &record, Lease target) {
    record.slice = std::move(target);
    ++record.revision;
    record.last_use = 0;
    std::lock_guard lock{mutex_};
    record.slice->page->occupied.at(record.slice->offset).relocating = false;
    ++stats_.relocations;
    if (stats_.pending_alias_count)
      ++stats_.alias_group_moves;
    pending_siblings_.clear();
    stats_.pending_alias_count = 0;
    stats_.moved_bytes += record.slice->bytes;
    stats_.pending_move_bytes = 0;
    stats_.pending_texture = {};
    stats_.pending_buffer = {};
    TrimLocked(0);
  }

private:
  [[noreturn]] void Refuse() {
    ++stats_.budget_refusals;
    throw GpuBudgetExceeded{};
  }
  void Release(const Range &range) noexcept {
    std::lock_guard lock{mutex_};
    auto &page = *range.page;
    page.occupied.erase(range.offset);
    --stats_.allocation_count;
    stats_.live_bytes -= range.bytes;
    if (range.category == Category::Driver)
      stats_.driver_reserve_bytes -= range.bytes;
    if (range.category == Category::Pipeline)
      stats_.pipeline_reserve_bytes -= range.bytes;
    if (range.category == Category::Auxiliary)
      stats_.auxiliary_bytes -= range.bytes;
    if (page.occupied.empty() &&
        (!page.kind || !retain_ || stats_.reserved_bytes > stats_.budget_bytes ||
         heaps_[page.heap].reserved > heaps_[page.heap].limit)) {
      auto it = std::find_if(pages_.begin(), pages_.end(), [&](auto &p) { return &p == &page; });
      heaps_[page.heap].reserved -= page.bytes;
      stats_.reserved_bytes -= page.bytes;
      stats_.reclaimed_bytes += page.bytes;
      pages_.erase(it);
    }
  }
};

class ManagedDevice : public Device {
protected:
  GpuPages pages_;
  const GpuPages::Packing *packing_{};
  std::uint64_t estimated_us_{};
  const std::span<const TextureHandle> *allowed_idle_{};
  const std::span<const BufferHandle> *allowed_buffers_{};
  GpuPages::Lease driver_reserve_;
  std::shared_ptr<int> recording_pin_;
  void ConfigureMemory(const DeviceCreationOptions &options) {
    pages_.Configure(options);
    if (pages_.Enabled())
      recording_pin_ = std::make_shared<int>(0);
  }
  // Backend records live in node-based maps. Insertions preserve their addresses.
  // Every public access and erase checks the selected node under the device mutex.
  void *moving_{};
  std::array<const void *, MaxUploads> upload_records_{};
  bool moving_texture_{}, pool_move_{};
  // Only one relocation is submitted at a time. Keep its generation as well as its
  // index so a stale or unrelated handle never consumes a pending release.
  TextureHandle retiring_texture_{};
  BufferHandle retiring_buffer_{};
  struct AliasMember {
    TextureHandle handle;
    void *record;
    std::shared_ptr<void> native;
    bool retire{};
  };
  std::vector<AliasMember> aliases_;
  bool preserve_texture_{};
  GpuPages::Lease destination_;
  void CheckAccess(const void *record) const {
    if (std::find(upload_records_.begin(), upload_records_.end(), record) != upload_records_.end())
      throw std::logic_error("texture upload pending");
    if (record == moving_ || (moving_ && moving_texture_ &&
                              std::any_of(aliases_.begin(), aliases_.end(),
                                          [&](const auto &m) { return m.record == record; })))
      throw std::logic_error("resource relocation pending");
  }
  virtual BudgetSample SampleBudget() = 0;
  virtual GpuMemoryStep Advance(bool wait) = 0;
  template <class Buffers, class Textures, class Start, class Finish>
  GpuMemoryStep Step(Buffers &buffers, Textures &textures, std::uint64_t completed, Start start,
                     Finish finish) {
    if (!pages_.Enabled())
      throw std::logic_error("GPU compaction disabled");
    if (!moving_) {
      if (recording_pin_.use_count() != 1)
        return GpuMemoryStep::Busy;
      bool busy = false;
      std::uint64_t selected{};
      auto *texture = pages_.Plan(textures, completed, destination_, busy, selected, allowed_idle_,
                                  upload_records_, packing_);
      auto *buffer = (texture || (allowed_buffers_ && allowed_buffers_->empty()))
                         ? nullptr
                         : pages_.Plan(buffers, completed, destination_, busy, selected,
                                       allowed_buffers_, {}, packing_);
      if (!texture && !buffer) {
        if (!allowed_idle_)
          pages_.Trim();
        return busy ? GpuMemoryStep::Busy : GpuMemoryStep::Idle;
      }
      try {
        preserve_texture_ = true;
        if (texture && texture->slice->alias) {
          const auto active = texture->slice->active;
          auto found = textures.find(active);
          preserve_texture_ = found != textures.end() && found->second.slice == texture->slice;
          if (preserve_texture_) {
            selected = active;
            texture = &found->second;
          }
          destination_->alias = true;
          destination_->active = preserve_texture_ ? active : 0;
          for (auto &[key, record] : textures) {
            if (&record != texture && record.slice == texture->slice)
              aliases_.push_back(
                  {{static_cast<std::uint32_t>(key),
                    static_cast<std::uint32_t>(static_cast<std::uint64_t>(key) >> 32)},
                   &record,
                   {},
                   false});
          }
        }
        pool_move_ = allowed_idle_ != nullptr;
        moving_texture_ = texture != nullptr;
        moving_ = texture ? static_cast<void *>(texture) : static_cast<void *>(buffer);
        std::vector<TextureHandle> siblings;
        siblings.reserve(aliases_.size());
        for (const auto &member : aliases_)
          siblings.push_back(member.handle);
        pages_.Pending(destination_->bytes, selected, moving_texture_, destination_->alias,
                       std::move(siblings));
        start(texture, buffer);
      } catch (...) {
        if (!quarantined_) {
          moving_ = nullptr;
          aliases_.clear();
          destination_.reset();
          pages_.Pending(0);
        }
        throw;
      }
    }
    auto *texture =
        moving_texture_ ? static_cast<typename Textures::mapped_type *>(moving_) : nullptr;
    auto *buffer =
        moving_texture_ ? nullptr : static_cast<typename Buffers::mapped_type *>(moving_);
    if (!finish(texture, buffer))
      return GpuMemoryStep::Pending;
    if (texture) {
      // All native siblings are replaced before releasing the common source lease.
      for (auto &member : aliases_) {
        auto &other = *static_cast<typename Textures::mapped_type *>(member.record);
        member.native.reset();
        other.slice = destination_;
        ++other.revision;
        other.last_use = 0;
        if constexpr (requires { other.logical_state; })
          other.logical_state = ResourceState::Undefined;
      }
      if constexpr (requires { texture->logical_state; })
        if (!preserve_texture_)
          texture->logical_state = ResourceState::Undefined;
      pages_.Commit(*texture, std::move(destination_));
    } else
      pages_.Commit(*buffer, std::move(destination_));
    moving_ = nullptr;
    return GpuMemoryStep::Moved;
  }
  bool quarantined_{};
  // Advance holds the backend mutex. Release only after it returns, since destruction
  // re-enters that mutex and must observe the newly committed native object.
  bool HasRetirements() const {
    return retiring_texture_.IsValid() || retiring_buffer_.IsValid() ||
           std::any_of(aliases_.begin(), aliases_.end(), [](auto &m) { return m.retire; });
  }
  GpuMemoryStep Progress(bool wait) {
    const bool retiring = HasRetirements();
    if (moving_ || !retiring) {
      auto result = Advance(wait);
      if (result != GpuMemoryStep::Moved)
        return result;
    }
    for (auto &m : aliases_)
      if (m.retire) {
        DestroyTexture(m.handle);
        m.retire = false;
      }
    aliases_.clear();
    if (retiring_texture_.IsValid()) {
      DestroyTexture(retiring_texture_);
      retiring_texture_ = {};
    } else if (retiring_buffer_.IsValid()) {
      DestroyBuffer(retiring_buffer_);
      retiring_buffer_ = {};
    }
    if (retiring)
      pages_.Trim();
    return retiring ? GpuMemoryStep::Retired : GpuMemoryStep::Moved;
  }
  void DrainMove() {
    if (!quarantined_ && (moving_ || HasRetirements()) && Progress(true) == GpuMemoryStep::Pending)
      throw std::runtime_error("GPU relocation drain failed");
  }

public:
  bool IsTextureMoving(TextureHandle h) const override { return pages_.IsPending(h); }
  void RetireTexture(TextureHandle handle) override {
    for (auto &m : aliases_)
      if (m.handle == handle) {
        if (m.retire)
          throw std::logic_error("alias already retired");
        if (moving_) {
          m.retire = true;
          return;
        }
      }
    if (retiring_texture_.IsValid() && retiring_texture_ == handle)
      throw std::logic_error("texture already retired");
    if (moving_ && moving_texture_ && pages_.IsPending(handle))
      retiring_texture_ = handle;
    else
      DestroyTexture(handle);
  }
  void RetireBuffer(BufferHandle handle) override {
    if (retiring_buffer_.IsValid() && retiring_buffer_ == handle)
      throw std::logic_error("buffer already retired");
    if (moving_ && !moving_texture_ && pages_.IsPending(handle))
      retiring_buffer_ = handle;
    else
      DestroyBuffer(handle);
  }
  void RefreshGpuMemoryBudget() override {
    if (!pages_.Automatic())
      throw std::logic_error("automatic budget disabled");
    pages_.Refresh(SampleBudget());
  }
  GpuMemoryProfile ProfileGpuMemory(std::uint64_t since = 0) const override {
    return pages_.Profile(since);
  }
  GpuMemoryStep MaintainIdleTextures(std::span<const TextureHandle> idle,
                                     GpuMemoryMaintenance policy) override {
    return MaintainIdleResources(idle, {}, policy);
  }
  GpuMemoryStep MaintainIdleResources(std::span<const TextureHandle> idle,
                                      std::span<const BufferHandle> buffers,
                                      GpuMemoryMaintenance policy) override {
    if (!pages_.Automatic())
      return GpuMemoryStep::Idle;
    if ((moving_ || HasRetirements()) && !pool_move_)
      return GpuMemoryStep::Busy;
    struct Reset {
      ManagedDevice &device;
      ~Reset() {
        device.allowed_idle_ = nullptr;
        device.allowed_buffers_ = nullptr;
      }
    } reset{*this};
    allowed_idle_ = &idle;
    allowed_buffers_ = &buffers;
    return MaintainGpuMemory(policy);
  }
  GpuMemoryStep MaintainGpuMemory(GpuMemoryMaintenance policy) override {
    if (!pages_.Enabled())
      return GpuMemoryStep::Idle;
    if (policy.fragmentation_percent > 100)
      throw std::invalid_argument("invalid GPU fragmentation threshold");
    const auto start = std::chrono::steady_clock::now();
    auto elapsed = [&] {
      return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(
                                            std::chrono::steady_clock::now() - start)
                                            .count());
    };
    // Completion and retirement must progress even when the caller has no time for new work.
    const bool pending = moving_ || HasRetirements();
    GpuPages::Packing packing;
    if (!pending) {
      if (pages_.Automatic())
        RefreshGpuMemoryBudget();
      const auto skip = [&] {
        estimated_us_ /= 2;
        pages_.RecordMaintenance(elapsed(), true);
        return GpuMemoryStep::Idle;
      };
      if ((allowed_idle_ && allowed_idle_->empty() && allowed_buffers_->empty()) ||
          elapsed() >= policy.microseconds)
        return skip();
      GpuMemoryStatistics usage;
      try {
        usage = pages_.Usage(policy.fragmentation_percent ? &packing : nullptr,
                             policy.fragmentation_percent);
      } catch (const std::bad_alloc &) {
        return skip();
      }
      const auto available = usage.reserved_bytes - usage.live_bytes;
      const auto fragmented =
          available && usage.fragmented_bytes &&
          static_cast<long double>(usage.fragmented_bytes) * 100 >=
              static_cast<long double>(available) * policy.fragmentation_percent;
      const bool pressure = usage.over_budget_bytes || usage.heap_over_budget_bytes ||
                            usage.adapter_reserved_bytes > usage.adapter_budget_bytes;
      if (pressure || fragmented)
        packing.clear();
      const auto spent = elapsed();
      if ((!pressure && !fragmented && packing.empty() && policy.fragmentation_percent != 0) ||
          spent >= policy.microseconds || estimated_us_ > policy.microseconds - spent)
        return skip();
    }
    struct Reset {
      ManagedDevice &device;
      ~Reset() { device.packing_ = nullptr; }
    } reset{*this};
    packing_ = packing.empty() ? nullptr : &packing;
    const auto result = Progress(false);
    const auto cost = elapsed();
    if (!pending)
      estimated_us_ = cost;
    pages_.RecordMaintenance(cost, false);
    return result;
  }
  GpuMemoryStep PumpGpuMemory() override {
    if (!moving_ && !HasRetirements() && pages_.Automatic())
      RefreshGpuMemoryBudget();
    return Progress(false);
  }
  std::uint64_t DefragmentGpuMemory(std::uint64_t limit) override {
    if (!pages_.Enabled())
      throw std::logic_error("GPU compaction disabled");
    auto moved = static_cast<std::uint64_t>(moving_ != nullptr);
    WaitIdle();
    if (recording_pin_.use_count() != 1)
      throw std::logic_error("release command lists before compaction");
    while (moved < limit && Progress(true) == GpuMemoryStep::Moved)
      ++moved;
    pages_.Trim();
    return (std::min)(moved, limit);
  }
  GpuMemoryStatistics GpuMemoryUsage() const override { return pages_.Usage(); }
  void SetGpuMemoryBudget(std::uint64_t bytes) override { pages_.SetBudget(bytes); }
  std::uint64_t TrimGpuMemory() override { return pages_.Trim(); }
};
} // namespace nexora::rhi::detail
