#pragma once

#include "Nexora/Presentation/Surface.h"
#include <algorithm>
#include <bit>
#include <chrono>
#include <memory>
#include <utility>
#include <vector>

namespace Nexora::Presentation::detail {
struct TextureKey {
  enum Domain { Sprite, Scene, Linear };
  std::uint64_t id{};
  Domain domain{};
  static TextureKey For(std::uint64_t id, bool scene, bool linear) {
    return {id, linear ? Linear : scene ? Scene : Sprite};
  }
};

// A placement owns its page. Native retirement or command-buffer retention can
// extend its lifetime on another thread, so only weak references live in the
// render-thread index. No destructor calls back into the surface.
template <class Native, class Timer = std::chrono::steady_clock> class TexturePages {
public:
  using Size = std::uint64_t;
  using Clock = Timer;
  static constexpr Size MaxImage = 16ULL << 20;
  static constexpr std::size_t MaxPages = 64, MaxSlices = 128;
  struct Page;
  struct Placement {
    std::shared_ptr<Page> page;
    TextureKey key;
    Size offset{}, bytes{}, alignment{};
    bool reused{};
  };
  using Slice = std::shared_ptr<Placement>;
  struct Page {
    Native backing{};
    Size id{}, capacity{}, highWater{};
    std::uint32_t type{};
    std::vector<std::weak_ptr<Placement>> ranges;
    SurfaceHeapPage Describe() const {
      SurfaceHeapPage out{id, capacity, capacity, capacity};
      Size end{};
      for (const auto &weak : ranges)
        if (auto slice = weak.lock()) {
          ++out.allocations;
          out.freeBytes -= slice->bytes;
          out.largestGap = std::max(out.largestGap, slice->offset - end);
          end = slice->offset + slice->bytes;
        }
      out.largestGap = std::max(out.largestGap, capacity - end);
      return out;
    }
  };

private:
  std::vector<std::weak_ptr<Page>> pages_;
  Size moves_{}, bytes_{}, failures_{}, skips_{};
  std::size_t scan_{};
  static constexpr Size TransferUnit = 512 * 1024;
  Size cooldown_{};
  static Size Capacity(Size bytes, Size alignment) {
    if (bytes <= 65536 && alignment <= 65536)
      return 256 * 1024;
    return (std::max)(Size{1} << 20, 2 * std::bit_ceil((std::max)(bytes, alignment)));
  }
  // A tiny survivor must never pin a large page.
  static bool Compatible(const Page &page, Size bytes, Size alignment) {
    const Size wanted = Capacity(bytes, alignment);
    return wanted == page.capacity || (wanted <= 1U << 20 && page.capacity <= 1U << 20);
  }
  static void Prune(auto &index) {
    std::erase_if(index, [](const auto &entry) { return entry.expired(); });
  }
  // Only admit into a gap which cannot intersect any live or retiring range.
  static Slice Fit(const std::shared_ptr<Page> &page, TextureKey key, Size bytes, Size alignment,
                   Size limit) {
    auto &ranges = page->ranges;
    Size offset{};
    auto it = ranges.begin();
    while (it != ranges.end()) {
      auto next = it->lock();
      if (!next) {
        ++it;
        continue;
      }
      if (offset + bytes <= next->offset)
        break;
      offset = (next->offset + next->bytes + alignment - 1) & ~(alignment - 1);
      ++it;
    }
    if (offset + bytes > limit)
      return {};
    auto result = std::make_shared<Placement>(
        Placement{page, key, offset, bytes, alignment, offset < page->highWater});
    // Leave the index unchanged on failure. A caller may be scanning this
    // very page for a movable source while final releases expire ranges.
    if (ranges.size() >= MaxSlices &&
        std::none_of(ranges.begin(), ranges.end(), [](const auto &weak) { return weak.expired(); }))
      return {};
    ranges.insert(it, result);
    Prune(ranges);
    page->highWater = std::max(page->highWater, offset + bytes);
    return result;
  }
  static bool Room(Size used, Size cap, Size bytes) {
    // Never consume the last 10% of a budget for optional packing.
    return cap && used < cap - cap / 10 && bytes <= cap - cap / 10 - used;
  }

public:
  // Dedicated allocations remain available for large images, incompatible
  // memory types, small budgets and drivers that decline optional placement.
  template <class Create>
  Slice Allocate(TextureKey key, std::uint32_t type, Size bytes, Size alignment,
                 const SurfaceMemoryUsage &usage, Create create) {
    // Existing gaps add no physical bytes, even at an exhausted automatic
    // limit. Room() below still refuses a new page at either zero limit.
    if (!key.id || !bytes || bytes > MaxImage || !alignment || alignment > MaxImage ||
        (alignment & (alignment - 1)))
      return {};
    try {
      Prune(pages_);
      for (const auto &weak : pages_)
        if (auto page = weak.lock();
            page && page->type == type && Compatible(*page, bytes, alignment))
          if (auto slice = Fit(page, key, bytes, alignment, page->capacity))
            return slice;
      const Size capacity = Capacity(bytes, alignment);
      if (pages_.size() >= MaxPages || !Room(usage.reservedBytes, usage.budgetBytes, capacity) ||
          ((usage.adapterBudgetActive || usage.adapterBudgetBytes || usage.adapterReservedBytes) &&
           !Room(usage.adapterReservedBytes, usage.adapterBudgetBytes, capacity)))
        return {};
      auto page = std::make_shared<Page>();
      page->type = type;
      page->capacity = capacity;
      page->id = create(page->backing, capacity);
      if (!page->id)
        return {};
      pages_.push_back(page);
      return Fit(page, key, bytes, alignment, capacity);
    } catch (const std::bad_alloc &) {
      return {};
    }
  }

  // One non-overlapping GPU copy, in graphics queue order before this frame's
  // draws. No extra page or CPU wait is needed. A placement only moves towards
  // older pages or a smaller offset, so an unchanged set converges.
  template <class Current, class Move>
  void BeginFrame(typename Clock::duration spent, Current current, Move move) {
    if (cooldown_)
      --cooldown_;
    if (pages_.empty())
      return;
    constexpr auto budget = std::chrono::microseconds(200);
    if (spent >= budget) {
      ++skips_;
      return;
    }
    const auto deadline = Clock::now() + (budget - spent);
    Prune(pages_);
    try {
      for (std::size_t n = 0; n < pages_.size(); ++n) {
        const auto index = scan_++ % pages_.size();
        auto page = pages_[index].lock();
        if (!page)
          continue;
        const auto stats = page->Describe();
        if (stats.freeBytes * 5 < stats.capacity)
          continue;
        const bool local = (stats.freeBytes - stats.largestGap) * 5 >= stats.capacity;
        if (!index && !local)
          continue;
        // Keep no iterators into ranges when adding a destination on this page.
        for (std::size_t i = page->ranges.size(); i > 0; --i) {
          if (Clock::now() >= deadline) {
            ++skips_;
            return;
          }
          auto source = page->ranges[i - 1].lock();
          if (!source || (cooldown_ && source->bytes > TransferUnit) || !current(source))
            continue;
          for (std::size_t j = 0; j < index + std::size_t(local); ++j) {
            if (Clock::now() >= deadline) {
              ++skips_;
              return;
            }
            auto target = pages_[j].lock();
            if (!target || page->type != target->type || target->capacity < source->bytes ||
                !Compatible(*target, source->bytes, source->alignment))
              continue;
            auto candidate = Fit(target, source->key, source->bytes, source->alignment,
                                 j == index ? source->offset : target->capacity);
            if (!candidate)
              continue;
            if (Clock::now() >= deadline) {
              ++skips_;
              return;
            }
            if (move(source, candidate)) {
              ++moves_;
              bytes_ += source->bytes;
              if (source->bytes > TransferUnit)
                cooldown_ = (source->bytes + TransferUnit - 1) / TransferUnit;
            } else
              ++failures_;
            return;
          }
        }
      }
    } catch (const std::bad_alloc &) {
      ++failures_;
    }
  }
  void Describe(SurfaceMemoryProfile &out) const {
    for (const auto &weak : pages_)
      if (auto page = weak.lock())
        if (auto stats = page->Describe(); stats.allocations)
          out.texturePages.push_back(stats);
    out.textureMoves = moves_;
    out.textureMovedBytes = bytes_;
    out.textureMoveFailures = failures_;
    out.textureBudgetSkips = skips_;
  }
};
} // namespace Nexora::Presentation::detail
