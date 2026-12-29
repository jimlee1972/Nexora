#pragma once

#include "Nexora/Presentation/Surface.h"
#include <algorithm>
#include <bitset>
#include <chrono>
#include <cstring>
#include <memory>
#include <new>

namespace Nexora::Presentation::detail {
// Canonical content of one validated batch: its referenced contiguous vertex interval and
// locally rebased indices. Combined-upload offsets, materials and instances are not identity.
struct MeshGeometryView final {
  std::span<const SceneVertex> vertices;
  std::span<const std::uint16_t> indices;
  std::uint16_t base{};
  std::uint64_t fingerprint{};

  static std::optional<MeshGeometryView> From(const SceneDrawData &data,
                                              const SceneMeshBatch &batch) noexcept {
    if (data.vertices.empty() || data.vertices.size() > 65535 || !batch.indexCount ||
        batch.indexCount > 1048576 || batch.firstIndex > data.indices.size() ||
        batch.indexCount > data.indices.size() - batch.firstIndex)
      return std::nullopt;
    const auto indices = data.indices.subspan(batch.firstIndex, batch.indexCount);
    const auto [low, high] = std::minmax_element(indices.begin(), indices.end());
    if (*high >= data.vertices.size())
      return std::nullopt;
    MeshGeometryView view{data.vertices.subspan(*low, *high - *low + 1), indices, *low,
                          14695981039346656037ULL};
    const auto hash = [&](unsigned char byte) {
      view.fingerprint = (view.fingerprint ^ byte) * 1099511628211ULL;
    };
    for (const auto byte : std::as_bytes(view.vertices))
      hash(std::to_integer<unsigned char>(byte));
    for (const auto index : indices) {
      const auto local = static_cast<std::uint16_t>(index - view.base);
      hash(static_cast<unsigned char>(local));
      hash(static_cast<unsigned char>(local >> 8));
    }
    return view;
  }
  std::size_t VertexBytes() const noexcept { return vertices.size_bytes(); }
  std::size_t Bytes() const noexcept { return VertexBytes() + indices.size_bytes(); }
};

class MeshGeometryKey final {
public:
  static MeshGeometryKey Capture(const MeshGeometryView &view) noexcept {
    MeshGeometryKey key;
    if (view.vertices.empty() || view.indices.empty() || view.vertices.size() > 65535 ||
        view.indices.size() > 1048576)
      return key;
    key.payload_.reset(new (std::nothrow) std::byte[view.Bytes()]);
    if (!key.payload_)
      return key;
    key.vertexBytes_ = view.VertexBytes();
    key.bytes_ = view.Bytes();
    key.fingerprint_ = view.fingerprint;
    std::memcpy(key.payload_.get(), view.vertices.data(), key.vertexBytes_);
    for (std::size_t i = 0; i < view.indices.size(); ++i) {
      const auto local = static_cast<std::uint16_t>(view.indices[i] - view.base);
      std::memcpy(key.payload_.get() + key.vertexBytes_ + i * sizeof(local), &local, sizeof(local));
    }
    return key;
  }
  bool Matches(const MeshGeometryView &view) const noexcept {
    // The fingerprint only rejects candidates; exact bytes always authorize a cache hit.
    if (!payload_ || fingerprint_ != view.fingerprint || bytes_ != view.Bytes() ||
        vertexBytes_ != view.VertexBytes() ||
        std::memcmp(payload_.get(), view.vertices.data(), vertexBytes_) != 0)
      return false;
    for (std::size_t i = 0; i < view.indices.size(); ++i) {
      std::uint16_t local{};
      std::memcpy(&local, payload_.get() + vertexBytes_ + i * sizeof(local), sizeof(local));
      if (local != view.indices[i] - view.base)
        return false;
    }
    return true;
  }
  explicit operator bool() const noexcept { return payload_ != nullptr; }
  const std::byte *Data() const noexcept { return payload_.get(); }
  std::size_t Bytes() const noexcept { return bytes_; }
  std::size_t VertexBytes() const noexcept { return vertexBytes_; }

private:
  std::unique_ptr<std::byte[]> payload_;
  std::size_t bytes_{}, vertexBytes_{};
  std::uint64_t fingerprint_{};
};

// All callers first validate the complete submission. Adapters retain native resources through
// the callback; duplicate ranges share a result, including a failed admission's legacy fallback.
using MeshResidencyBindings = std::array<std::uint8_t, 4096>;
template <class Retain>
bool PrepareMeshResidencyBindings(const SceneDrawData &data, MeshResidencyBindings &bindings,
                                  SceneGeometryResidencyDiagnostics &stats, Retain retain) {
  bindings.fill(UINT8_MAX);
  if (!data.retainMeshGeometry)
    return false;
  stats.available = true;
  const SceneMeshBatch whole{
      0, static_cast<std::uint32_t>(data.indices.size()), 0,
      static_cast<std::uint32_t>(std::max<std::size_t>(1, data.instances.size())), 0};
  const auto batches =
      data.batches.empty() ? std::span<const SceneMeshBatch>(&whole, 1) : data.batches;
  if (batches.size() > bindings.size())
    return false;
  struct RangeMemo final {
    std::uint32_t firstIndex{}, indexCount{};
    std::uint8_t slot{UINT8_MAX};
  };
  std::array<RangeMemo, 64> memo{};
  std::size_t ranges{};
  bool complete = true;
  for (std::size_t index = 0; index < batches.size(); ++index) {
    std::optional<std::size_t> duplicate;
    for (std::size_t prior = 0; prior < ranges; ++prior)
      if (memo[prior].firstIndex == batches[index].firstIndex &&
          memo[prior].indexCount == batches[index].indexCount) {
        duplicate = prior;
        break;
      }
    if (duplicate) {
      bindings[index] = memo[*duplicate].slot;
      if (bindings[index] != UINT8_MAX)
        ++stats.hits;
    } else if (ranges < memo.size()) {
      auto &range = memo[ranges++];
      range.firstIndex = batches[index].firstIndex;
      range.indexCount = batches[index].indexCount;
      if (const auto view = MeshGeometryView::From(data, batches[index]))
        if (const auto slot = retain(*view))
          range.slot = static_cast<std::uint8_t>(*slot);
      bindings[index] = range.slot;
    }
    complete = complete && bindings[index] != UINT8_MAX;
  }
  return complete;
}

// Resource is an owning movable native allocation with a boolean validity check. Native
// adapters stage allocation/copy before Commit and complete prior GPU work before any eviction.
template <class Resource> class SceneGeometryResidency final {
public:
  static constexpr std::size_t kEntries = 64;
  static constexpr std::size_t kBudget = 32 * 1024 * 1024;
  static constexpr std::size_t kCandidateBudget = 8 * 1024 * 1024;
  struct Entry final {
    MeshGeometryKey key;
    Resource resource;
    std::size_t allocationBytes{};
    std::uint64_t age{};
    bool leased{};
    std::uint8_t heat{};
    std::uint64_t lastFrame{};
  };
  struct Admission final {
    std::size_t slot{};
    std::bitset<kEntries> retire;
  };
  void BeginFrame() noexcept {
    ++frame_;
    for (auto &entry : entries_) {
      entry.leased = false;
      if (frame_ - entry.lastFrame > 30)
        entry.heat = 0;
    }
  }
  std::optional<std::size_t> Find(const MeshGeometryView &view,
                                  SceneGeometryResidencyDiagnostics &stats) noexcept {
    for (std::size_t slot = 0; slot < kEntries; ++slot) {
      auto &entry = entries_[slot];
      if (entry.resource && entry.key.Matches(view)) {
        if (entry.lastFrame != frame_ && entry.heat < 3)
          ++entry.heat;
        entry.lastFrame = frame_;
        entry.leased = true;
        entry.age = NextAge();
        stats.available = true;
        ++stats.hits;
        return slot;
      }
    }
    return std::nullopt;
  }
  std::optional<Admission> Plan(std::size_t allocationBytes) const noexcept {
    if (!allocationBytes)
      return std::nullopt;
    std::size_t resident{};
    for (const auto &entry : entries_)
      resident += entry.allocationBytes;
    return PlanShared(allocationBytes, resident,
                      [&](auto slot, const auto &) { return entries_[slot].allocationBytes; });
  }
  template <class Freed>
  std::optional<Admission> PlanShared(std::size_t allocationBytes, std::size_t resident,
                                      Freed freed) const noexcept {
    if (allocationBytes > kCandidateBudget)
      return std::nullopt;
    Admission plan;
    std::optional<std::size_t> empty;
    for (std::size_t slot = 0; slot < kEntries; ++slot) {
      if (!entries_[slot].resource && !empty)
        empty = slot;
    }
    while (!empty || resident > kBudget - allocationBytes) {
      std::optional<std::size_t> oldest;
      for (std::size_t slot = 0; slot < kEntries; ++slot) {
        const auto &entry = entries_[slot];
        if (entry.resource && !entry.leased && !plan.retire[slot] &&
            (!oldest || entry.heat < entries_[*oldest].heat ||
             (entry.heat == entries_[*oldest].heat && entry.age < entries_[*oldest].age)))
          oldest = slot;
      }
      if (!oldest)
        return std::nullopt;
      plan.retire.set(*oldest);
      resident -= freed(*oldest, plan.retire);
      if (!empty)
        empty = *oldest;
    }
    plan.slot = *empty;
    return plan;
  }
  // Caller holds an unchanged plan, a complete immutable candidate, and (when retire.any())
  // proof that prior submitted work is complete. Leases exclude the current unsubmitted draw.
  void Commit(const Admission &plan, MeshGeometryKey key, Resource resource,
              std::size_t allocationBytes, SceneGeometryResidencyDiagnostics &stats) noexcept {
    for (std::size_t slot = 0; slot < kEntries; ++slot)
      if (plan.retire[slot]) {
        stats.retainedCpuBytes -= entries_[slot].key.Bytes();
        stats.nativeAllocationBytes -= entries_[slot].allocationBytes;
        entries_[slot] = {};
        ++stats.evictions;
      }
    auto &entry = entries_[plan.slot];
    entry.key = std::move(key);
    entry.resource = std::move(resource);
    entry.allocationBytes = allocationBytes;
    entry.age = NextAge();
    entry.lastFrame = frame_;
    entry.heat = 0;
    entry.leased = true;
    stats.available = true;
    ++stats.uploads;
    stats.retainedCpuBytes += entry.key.Bytes();
    stats.nativeAllocationBytes += allocationBytes;
  }
  Entry &At(std::size_t slot) noexcept { return entries_[slot]; }
  const Entry &At(std::size_t slot) const noexcept { return entries_[slot]; }
  void Clear(SceneGeometryResidencyDiagnostics &stats) noexcept {
    for (auto &entry : entries_) {
      stats.retainedCpuBytes -= entry.key.Bytes();
      stats.nativeAllocationBytes -= entry.allocationBytes;
      entry = {};
    }
  }

private:
  std::uint64_t frame_{};
  std::uint64_t NextAge() noexcept {
    if (age_ == UINT64_MAX) {
      for (auto &entry : entries_)
        entry.age = 0;
      age_ = 0;
    }
    return ++age_;
  }
  std::array<Entry, kEntries> entries_{};
  std::uint64_t age_{};
};
// Immutable mesh slices share host-visible pages. Entries keep the page alive.
// The last retired slice releases the native charge. A moved slice is rewritten
// from its immutable key only after all submitted readers have retired.
template <class Resource> class MeshPages {
  struct Page {
    Resource resource;
    std::size_t capacity{}, native{};
    std::uint64_t id{};
  };
  struct Slice {
    std::shared_ptr<Page> page;
    std::size_t offset{};
    explicit operator bool() const { return bool(page); }
  };
  using Cache = SceneGeometryResidency<Slice>;
  static constexpr auto limit = Cache::kEntries;
  Cache cache_;
  std::uint64_t sequence_{}, moves_{}, bytes_{}, busy_{}, skips_{};
  static std::size_t Size(const MeshGeometryKey &key) {
    return (key.Bytes() + 15) & ~std::size_t(15);
  }
  template <class Callback> void Each(Callback visit) const {
    std::array<std::size_t, limit> slots{};
    std::size_t count{};
    for (std::size_t i = 0; i < limit; ++i)
      if (cache_.At(i).resource)
        slots[count++] = i;
    std::sort(slots.begin(), slots.begin() + count, [&](auto a, auto b) {
      const auto &x = cache_.At(a).resource, &y = cache_.At(b).resource;
      return x.page->id == y.page->id ? x.offset < y.offset : x.page->id < y.page->id;
    });
    for (std::size_t i = 0; i < count;) {
      const auto start = i;
      const auto &page = cache_.At(slots[i]).resource.page;
      SurfaceMeshPage stats{page->id, page->capacity, page->native, page->capacity};
      std::size_t end{};
      do {
        const auto &entry = cache_.At(slots[i++]);
        const auto size = Size(entry.key);
        stats.freeBytes -= size;
        stats.largestGap = (std::max<std::uint64_t>)(stats.largestGap, entry.resource.offset - end);
        end = entry.resource.offset + size;
      } while (i < count && cache_.At(slots[i]).resource.page == page);
      stats.largestGap = (std::max<std::uint64_t>)(stats.largestGap, page->capacity - end);
      stats.allocations = i - start;
      if (visit(page, std::span<const std::size_t>(slots.data() + start, i - start), stats))
        break;
    }
  }

public:
  const auto &At(std::size_t slot) const { return cache_.At(slot); }
  void Clear(SceneGeometryResidencyDiagnostics &stats) {
    cache_.Clear(stats);
    stats.nativeAllocationBytes = 0;
  }
  void Describe(SurfaceMemoryProfile &out) const {
    Each([&](const auto &, auto, auto stats) {
      out.meshPages.push_back(stats);
      return false;
    });
    out.meshMoves = moves_;
    out.meshMovedBytes = bytes_;
    out.meshBusySkips = busy_;
    out.meshBudgetSkips = skips_;
  }
  template <class Idle, class Write>
  std::chrono::steady_clock::duration BeginFrame(bool pooled, Idle idle, Write write) {
    cache_.BeginFrame();
    if (!pooled || !sequence_)
      return {};
    using Clock = std::chrono::steady_clock;
    const auto start = Clock::now();
    const auto deadline = start + std::chrono::microseconds(200);
    Each([&](const auto &page, auto slots, auto stats) {
      if ((stats.freeBytes - stats.largestGap) * 5 < stats.capacity)
        return false;
      if (!idle()) {
        ++busy_;
        return true;
      }
      std::size_t end{};
      for (auto slot : slots) {
        auto &entry = cache_.At(slot);
        if (entry.resource.offset > end) {
          if (Clock::now() >= deadline || entry.key.Bytes() > 65536) {
            ++skips_;
            return true;
          }
          if (write(page->resource, end, entry.key)) {
            entry.resource.offset = end;
            ++moves_;
            bytes_ += entry.key.Bytes();
          }
          return true;
        }
        end += Size(entry.key);
      }
      return false;
    });
    return Clock::now() - start;
  }
  template <class Allocate, class Write, class Complete>
  std::optional<std::size_t> Retain(const MeshGeometryView &view,
                                    SceneGeometryResidencyDiagnostics &stats, bool pooled,
                                    Allocate allocate, Write write, Complete complete) {
    if (auto hit = cache_.Find(view, stats))
      return hit;
    auto key = MeshGeometryKey::Capture(view);
    if (!key)
      return {};
    const auto needed = Size(key);
    Slice slice;
    if (pooled)
      Each([&](const auto &page, auto slots, auto profile) {
        if (profile.largestGap < needed)
          return false;
        std::size_t end{};
        for (auto slot : slots) {
          const auto &e = cache_.At(slot);
          if (e.resource.offset - end >= needed)
            break;
          end = e.resource.offset + Size(e.key);
        }
        slice = {page, end};
        return true;
      });
    std::size_t charge{};
    if (!slice) {
      std::size_t capacity = pooled ? 65536 : 4096;
      while (capacity < needed)
        capacity *= 2;
      if (capacity > Cache::kCandidateBudget)
        return {};
      try {
        slice.page = std::make_shared<Page>();
      } catch (const std::bad_alloc &) {
        return {};
      }
      auto &page = *slice.page;
      page.capacity = capacity;
      page.id = ++sequence_;
      charge = page.native = allocate(page.resource, capacity);
      if (charge < capacity)
        return {};
    }
    std::size_t resident = stats.nativeAllocationBytes;
    auto plan =
        cache_.PlanShared(charge, resident, [&](auto slot, const auto &retire) -> std::size_t {
          const auto &page = At(slot).resource.page;
          if (page == slice.page)
            return 0;
          for (std::size_t i = 0; i < limit; ++i)
            if (!retire[i] && At(i).resource.page == page)
              return 0;
          resident -= page->native;
          return page->native;
        });
    if (!plan || !write(slice.page->resource, slice.offset, key) ||
        (plan->retire.any() && !complete()))
      return {};
    cache_.Commit(*plan, std::move(key), std::move(slice), 0, stats);
    stats.nativeAllocationBytes = resident + charge;
    return plan->slot;
  }
};
} // namespace Nexora::Presentation::detail
