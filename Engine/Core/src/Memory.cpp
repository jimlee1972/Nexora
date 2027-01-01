#include "Nexora/Core/Memory.h"

#include <algorithm>
#include <new>
#include <stdexcept>

#if defined(NEXORA_USE_MIMALLOC)
#include <mimalloc.h>
#endif

namespace nexora::core {
namespace {
void *AlignedAllocate(std::size_t size, std::size_t alignment) {
#if defined(NEXORA_USE_MIMALLOC)
  void *memory = mi_malloc_aligned(size, alignment);
  if (memory == nullptr)
    throw std::bad_alloc{};
  return memory;
#else
  return ::operator new(size, std::align_val_t{alignment});
#endif
}

void AlignedDeallocate(void *memory, std::size_t alignment) noexcept {
#if defined(NEXORA_USE_MIMALLOC)
  (void)alignment;
  mi_free(memory);
#else
  ::operator delete(memory, std::align_val_t{alignment});
#endif
}
} // namespace

void *TrackingAllocator::Allocate(std::size_t size, std::size_t alignment, MemoryTag tag,
                                  std::source_location site) {
  if (size == 0 || alignment == 0 || (alignment & (alignment - 1)) != 0) {
    throw std::invalid_argument("allocation size and alignment must be valid");
  }
  alignment = std::max(alignment, alignof(std::max_align_t));
  void *memory = AlignedAllocate(size, alignment);
  try {
    std::lock_guard lock{mutex_};
    if (size > SIZE_MAX - statistics_.live_bytes || statistics_.allocation_count == SIZE_MAX)
      throw std::bad_alloc{};
    auto &total = bytes_by_tag_[tag];
    allocations_.emplace(memory,
                         Allocation{size, tag, alignment, statistics_.allocation_count + 1, site});
    statistics_.live_bytes += size;
    statistics_.peak_bytes = std::max(statistics_.peak_bytes, statistics_.live_bytes);
    ++statistics_.allocation_count;
    total += size;
    return memory;
  } catch (...) {
    AlignedDeallocate(memory, alignment);
    throw;
  }
}

AllocationSnapshot TrackingAllocator::Snapshot(std::uint64_t since) const {
  std::lock_guard lock{mutex_};
  AllocationSnapshot snapshot{statistics_.allocation_count, statistics_, {}};
  for (const auto &[ptr, a] : allocations_) {
    if (a.id <= since)
      continue;
    std::string_view file = a.site.file_name();
    file.remove_prefix(file.find_last_of("/\\") + 1);
    snapshot.outstanding.push_back({a.id, a.size, a.tag, std::string(file), a.site.line()});
  }
  return snapshot;
}

void TrackingAllocator::Deallocate(void *memory) noexcept {
  if (memory == nullptr)
    return;
  std::size_t alignment = alignof(std::max_align_t);
  {
    std::lock_guard lock{mutex_};
    const auto found = allocations_.find(memory);
    if (found == allocations_.end())
      return;
    alignment = found->second.alignment;
    statistics_.live_bytes -= found->second.size;
    ++statistics_.free_count;
    bytes_by_tag_[found->second.tag] -= found->second.size;
    allocations_.erase(found);
  }
  AlignedDeallocate(memory, alignment);
}

MemoryStatistics TrackingAllocator::Statistics() const noexcept {
  std::lock_guard lock{mutex_};
  return statistics_;
}

std::size_t TrackingAllocator::BytesForTag(MemoryTag tag) const noexcept {
  std::lock_guard lock{mutex_};
  const auto found = bytes_by_tag_.find(tag);
  return found == bytes_by_tag_.end() ? 0 : found->second;
}

namespace {
class ScratchPool final : public std::pmr::memory_resource {
  // Keep small container nodes on the worker. Large requests bypass pooling.
  std::pmr::unsynchronized_pool_resource pool_{{32, 4096}};
  MemoryStatistics stats_{};
  bool trim_{};
  void *do_allocate(std::size_t bytes, std::size_t alignment) override {
    auto *ptr = pool_.allocate(bytes, alignment);
    stats_.live_bytes += bytes;
    trim_ = trim_ || stats_.live_bytes > 4 * 1024 * 1024;
    stats_.peak_bytes = std::max(stats_.peak_bytes, stats_.live_bytes);
    ++stats_.allocation_count;
    return ptr;
  }
  void do_deallocate(void *ptr, std::size_t bytes, std::size_t alignment) override {
    pool_.deallocate(ptr, bytes, alignment);
    stats_.live_bytes -= bytes;
    ++stats_.free_count;
    if (trim_ && stats_.free_count == stats_.allocation_count)
      Trim();
  }
  bool do_is_equal(const std::pmr::memory_resource &other) const noexcept override {
    return this == &other;
  }

public:
  MemoryStatistics Stats() const { return stats_; }
  bool Trim() {
    if (stats_.allocation_count != stats_.free_count)
      return false;
    pool_.release();
    trim_ = false;
    return true;
  }
};
ScratchPool &LocalScratch() {
  thread_local ScratchPool pool;
  return pool;
}
} // namespace
std::pmr::memory_resource *ThreadScratch() { return &LocalScratch(); }
MemoryStatistics ThreadScratchStatistics() { return LocalScratch().Stats(); }
bool TrimThreadScratch() { return LocalScratch().Trim(); }

FrameArena::FrameArena(std::size_t capacity)
    : storage_(std::make_unique<std::byte[]>(capacity)), capacity_(capacity) {
  if (capacity == 0)
    throw std::invalid_argument("frame arena capacity must be non-zero");
}

// Size/alignment ordering mirrors the standard aligned-allocation APIs.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
void *FrameArena::Allocate(std::size_t size, std::size_t alignment) {
  if (alignment == 0 || (alignment & (alignment - 1)) != 0) {
    throw std::invalid_argument("alignment must be a power of two");
  }
  void *result = storage_.get() + offset_;
  auto available = capacity_ - offset_;
  if (!std::align(alignment, size, result, available))
    throw std::bad_alloc{};
  offset_ = capacity_ - available + size;
  return result;
}

void FrameArena::Reset() noexcept {
  offset_ = 0;
  ++generation_;
  if (generation_ == 0)
    generation_ = 1;
}

} // namespace nexora::core
