#pragma once

#include "Nexora/RHI/Device.h"
#include <algorithm>
#include <list>
#include <map>
#include <mutex>
#include <vector>

namespace nexora::rhi::detail {
// Occupied ranges are the only metadata. Erasing a range coalesces both adjacent
// holes without allocating, so reclamation also works under memory pressure.
class GpuPages final {
  using Size = std::uint64_t;
  struct Page final {
    Size id, bytes, kind;
    std::shared_ptr<void> native;
    std::map<Size, Size> occupied;
  };
  mutable std::mutex mutex_;
  std::list<Page> pages_;
  Size page_size_{}, next_id_{};
  bool retain_{};
  GpuMemoryStatistics stats_{};

  Size TrimLocked(Size limit) noexcept {
    const auto before = stats_.reserved_bytes;
    for (auto it = pages_.begin(); it != pages_.end() && stats_.reserved_bytes > limit;) {
      if (!it->occupied.empty()) {
        ++it;
        continue;
      }
      stats_.reserved_bytes -= it->bytes;
      it = pages_.erase(it);
    }
    stats_.reclaimed_bytes += before - stats_.reserved_bytes;
    return before - stats_.reserved_bytes;
  }

  template <class F> static void Gaps(const Page &page, F visit) {
    Size cursor{};
    for (auto [offset, size] : page.occupied) {
      if (cursor < offset)
        visit(cursor, offset);
      cursor = offset + size;
    }
    if (cursor < page.bytes)
      visit(cursor, page.bytes);
  }

public:
  struct Range final {
    GpuPages *pool{};
    Page *page{};
    Size offset{}, bytes{}, alignment{};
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
    if (stats_.budget_bytes)
      page_size_ = options.gpu_buffer_page_bytes;
    retain_ = options.enable_gpu_memory_reuse;
  }
  bool Enabled() const noexcept { return page_size_ != 0; }

  // Only equal native memory classes may share a page. Dedicated charges (kind 0)
  // account for externally owned resources and never admit another allocation.
  template <class Factory>
  Lease Allocate(Size bytes, Size alignment, Size kind, Factory create,
                 const Range *before = nullptr) {
    if (!Enabled() || !bytes || !alignment || (alignment & (alignment - 1)))
      throw std::invalid_argument("invalid GPU allocation");
    auto result = std::make_shared<Range>();
    std::lock_guard lock{mutex_};
    Page *best{};
    Size start{}, waste = UINT64_MAX;
    if (kind)
      for (auto &page : pages_) {
        if (page.kind != kind || (before && page.id > before->page->id))
          continue;
        Gaps(page, [&](Size begin, Size end) {
          const Size padding = (-begin) & (alignment - 1);
          if (padding > end - begin || bytes > end - begin - padding)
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
    if (!before && stats_.reserved_bytes > stats_.budget_bytes)
      Refuse();
    const bool fresh = !best;
    if (fresh) {
      if (bytes > stats_.budget_bytes)
        Refuse();
      TrimLocked(stats_.budget_bytes - bytes);
      const Size room = stats_.budget_bytes - stats_.reserved_bytes;
      if (bytes > room)
        Refuse();
      const Size capacity = kind && bytes < page_size_ && page_size_ <= room ? page_size_ : bytes;
      pages_.push_back({++next_id_, capacity, kind, create(capacity), {}});
      best = &pages_.back();
    }
    try {
      if (!best->occupied.emplace(start, bytes).second)
        throw std::logic_error("GPU page overlap");
    } catch (...) {
      if (fresh)
        pages_.pop_back();
      throw;
    }
    if (fresh) {
      stats_.reserved_bytes += best->bytes;
      stats_.peak_bytes = (std::max)(stats_.peak_bytes, stats_.reserved_bytes);
    }
    ++stats_.allocation_count;
    stats_.live_bytes += bytes;
    result->page = best;
    result->offset = start;
    result->bytes = bytes;
    result->alignment = alignment;
    result->pool = this;
    return result;
  }

  Lease Charge(Size bytes) {
    if (!Enabled())
      return {};
    return Allocate(bytes, 1, 0, [](Size) { return std::shared_ptr<void>{}; });
  }
  void SetBudget(Size limit) {
    std::lock_guard lock{mutex_};
    if (!Enabled())
      throw std::logic_error("GPU budget disabled");
    stats_.budget_bytes = limit;
    TrimLocked(limit);
  }
  Size Trim() {
    std::lock_guard lock{mutex_};
    return TrimLocked(0);
  }
  GpuMemoryStatistics Usage() const {
    std::lock_guard lock{mutex_};
    auto out = stats_;
    out.page_count = pages_.size();
    out.over_budget_bytes = out.reserved_bytes - (std::min)(out.reserved_bytes, out.budget_bytes);
    for (auto &page : pages_) {
      Size free{}, largest{};
      Gaps(page, [&](Size a, Size b) {
        free += b - a;
        largest = (std::max)(largest, b - a);
      });
      out.largest_free_range = (std::max)(out.largest_free_range, largest);
      out.fragmented_bytes += free - largest;
      if (page.occupied.empty())
        out.empty_bytes += page.bytes;
    }
    return out;
  }

  // Called exclusively after idle. A failed copy leaves the old lease authoritative.
  template <class Records, class Move> Size Compact(Records &records, Size limit, Move move) {
    using Record = typename Records::mapped_type;
    std::vector<Record *> order;
    for (auto &entry : records)
      if (entry.second.slice && entry.second.slice->page->kind)
        order.push_back(&entry.second);
    std::sort(order.begin(), order.end(), [](const Record *a, const Record *b) {
      const auto &x = *a->slice, &y = *b->slice;
      return x.page->id != y.page->id ? x.page->id > y.page->id : x.offset < y.offset;
    });
    Size moved{};
    for (auto *record : order) {
      if (moved == limit)
        break;
      auto &old = *record->slice;
      auto target = Allocate(
          old.bytes, old.alignment, old.page->kind,
          [](Size) -> std::shared_ptr<void> {
            throw std::logic_error("compaction cannot grow residency");
          },
          &old);
      if (!target)
        continue;
      move(*record, target);
      record->slice = std::move(target);
      ++record->revision;
      ++moved;
      std::lock_guard lock{mutex_};
      ++stats_.relocations;
      stats_.moved_bytes += record->slice->bytes;
    }
    Trim();
    return moved;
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
    if (page.occupied.empty() &&
        (!page.kind || !retain_ || stats_.reserved_bytes > stats_.budget_bytes)) {
      auto it = std::find_if(pages_.begin(), pages_.end(), [&](auto &p) { return &p == &page; });
      stats_.reserved_bytes -= page.bytes;
      stats_.reclaimed_bytes += page.bytes;
      pages_.erase(it);
    }
  }
};

class ManagedDevice : public Device {
protected:
  GpuPages pages_;
  std::shared_ptr<int> recording_pin_;
  void ConfigureMemory(const DeviceCreationOptions &options) {
    pages_.Configure(options);
    if (pages_.Enabled())
      recording_pin_ = std::make_shared<int>(0);
  }
  void BeginCompaction() {
    if (!pages_.Enabled())
      throw std::logic_error("GPU compaction disabled");
    WaitIdle();
    if (recording_pin_.use_count() != 1)
      throw std::logic_error("release recorded command lists before GPU compaction");
  }

public:
  GpuMemoryStatistics GpuMemoryUsage() const override { return pages_.Usage(); }
  void SetGpuMemoryBudget(std::uint64_t bytes) override { pages_.SetBudget(bytes); }
  std::uint64_t TrimGpuMemory() override { return pages_.Trim(); }
};
} // namespace nexora::rhi::detail
