#pragma once

#include "Nexora/RHI/Device.h"

#include <array>
#include <limits>
#include <utility>

namespace nexora::rhi::detail {
inline bool HeapCompatible(const TextureDescriptor &a, const TextureDescriptor &b) noexcept {
  return a.width == b.width && a.height == b.height && a.format == b.format &&
         a.initial_state == ResourceState::Undefined &&
         b.initial_state == ResourceState::Undefined &&
         (a.format == TextureFormat::Rgba8Unorm || a.format == TextureFormat::Bgra8Unorm);
}
// Device mutex protects this bounded cache. Placement heaps have their own lifetime
// and must never enter it. Match the final texture state as well as its geometry.
template <class Buffer, class Texture> class RetiredResources final {
  struct Slot {
    std::uint64_t bytes{}, length{};
    Buffer buffer{};
    Texture texture{};
    std::uint32_t width{}, height{};
    TextureFormat format{};
    ResourceState state{};
    std::uint32_t native_state{};
  };
  std::array<Slot, 32> slots_{};
  Slot *Reserve(std::uint64_t bytes, DeviceDiagnostics &stats) noexcept {
    if (!bytes || bytes > (64ULL << 20) - stats.cached_gpu_bytes)
      return nullptr;
    for (auto &slot : slots_)
      if (!slot.bytes) {
        slot.bytes = bytes;
        stats.cached_gpu_bytes += bytes;
        return &slot;
      }
    return nullptr;
  }
  static void Consume(Slot &slot, DeviceDiagnostics &stats) noexcept {
    stats.cached_gpu_bytes -= slot.bytes;
    ++stats.gpu_memory_reuses;
    slot = {};
  }

public:
  void PutBuffer(Buffer buffer, std::uint64_t length, std::uint64_t bytes, DeviceDiagnostics &stats,
                 std::uint32_t state = 0) noexcept {
    if (auto *slot = Reserve(bytes, stats)) {
      slot->buffer = std::move(buffer);
      slot->length = length;
      slot->native_state = state;
    }
  }
  Buffer TakeBuffer(std::uint64_t length, DeviceDiagnostics &stats,
                    std::uint32_t *state = nullptr) noexcept {
    for (auto &slot : slots_)
      if (slot.bytes && slot.length == length && length) {
        auto buffer = std::move(slot.buffer);
        if (state)
          *state = slot.native_state;
        Consume(slot, stats);
        return buffer;
      }
    return {};
  }
  void PutTexture(Texture texture, const TextureDescriptor &desc, ResourceState state,
                  std::uint64_t bytes, DeviceDiagnostics &stats) noexcept {
    if (auto *slot = Reserve(bytes, stats)) {
      slot->texture = std::move(texture);
      slot->width = desc.width;
      slot->height = desc.height;
      slot->format = desc.format;
      slot->state = state;
    }
  }
  Texture TakeTexture(const TextureDescriptor &desc, DeviceDiagnostics &stats) noexcept {
    for (auto &slot : slots_)
      if (slot.bytes && !slot.length && slot.width == desc.width && slot.height == desc.height &&
          slot.format == desc.format && slot.state == desc.initial_state) {
        auto texture = std::move(slot.texture);
        Consume(slot, stats);
        return texture;
      }
    return {};
  }
};
using QueueValues = std::array<std::uint64_t, 3>;

// A native counter says nothing about smaller submission IDs on another queue.
// Slots may be recycled out of order, but all unretired IDs must have a slot.
template <class Entries>
constexpr std::uint64_t CompletedPrefix(const Entries &entries, const QueueValues &counters,
                                        std::uint64_t completed, std::uint64_t submitted) noexcept {
  auto prefix = submitted;
  std::uint64_t count{};
  for (const auto &entry : entries)
    if (entry.value > completed) {
      ++count;
      if (entry.value > counters[entry.queue] && entry.value <= prefix)
        prefix = entry.value - 1;
    }
  return count == submitted - completed ? prefix : completed;
}

template <class Entries>
constexpr QueueValues PrefixWaits(const Entries &entries, std::uint64_t completed,
                                  std::uint64_t target) noexcept {
  QueueValues waits{};
  for (const auto &entry : entries)
    if (entry.value > completed && entry.value <= target && waits[entry.queue] < entry.value)
      waits[entry.queue] = entry.value;
  return waits;
}

// Coordinator-only fixed storage. All native calls/finalization happen outside device locks.
// Own before native acceptance; no queue allocation or ownership loss after acceptance.
class OwnedCommandQueue final {
public:
  std::size_t Reserve(std::unique_ptr<CommandList> commands) {
    if (!commands)
      throw std::invalid_argument("null owned command list");
    if (poisoned_)
      throw std::logic_error("uncertain accepted submission requires idle drain");
    if (size_ == entries_.size())
      throw std::logic_error("owned command retirement capacity exhausted");
    for (std::size_t i = 0; i < entries_.size(); ++i)
      if (!entries_[i].commands) {
        entries_[i].commands = std::move(commands);
        ++size_;
        return i;
      }
    throw std::logic_error("inconsistent owned command retirement capacity");
  }
  CommandList &Commands(std::size_t index) {
    auto &entry = entries_.at(index);
    if (!entry.commands)
      throw std::logic_error("empty owned command slot");
    return *entry.commands;
  }
  void Publish(std::size_t index, std::uint64_t value) {
    auto &entry = entries_.at(index);
    if (!entry.commands || entry.value || !value || value <= last_published_)
      throw std::logic_error("invalid owned submission completion value");
    entry.value = value;
    last_published_ = value;
  }
  void Reject(std::size_t index, bool accepted) noexcept {
    auto &entry = entries_[index];
    if (accepted) {
      entry.value = 0; // Never collect an uncertain accepted command from a guessed value.
      poisoned_ = true;
    } else {
      entry.commands.reset();
      entry.value = 0;
      --size_;
    }
  }
  template <class Finalize> std::size_t Collect(std::uint64_t completed, Finalize finalize) {
    std::size_t retired = 0;
    for (;;) {
      Entry *oldest = nullptr;
      for (auto &entry : entries_)
        if (entry.commands && entry.value && entry.value <= completed &&
            (!oldest || entry.value < oldest->value))
          oldest = &entry;
      if (!oldest)
        break;
      finalize(*oldest->commands, oldest->value);
      oldest->commands.reset();
      oldest->value = 0;
      --size_;
      ++retired;
    }
    return retired;
  }
  // Call only after native idle has proved every accepted command finished. A zero value
  // suppresses cache/timing success for the uncertain accepted-failure case.
  template <class Finalize> std::size_t Drain(Finalize finalize) {
    const auto published = Collect((std::numeric_limits<std::uint64_t>::max)(), finalize);
    for (auto &entry : entries_)
      if (entry.commands) {
        finalize(*entry.commands, entry.value);
        entry.commands.reset();
        entry.value = 0;
        --size_;
      }
    poisoned_ = false;
    return published;
  }
  [[nodiscard]] std::size_t Size() const noexcept { return size_; }
  [[nodiscard]] bool Poisoned() const noexcept { return poisoned_; }

private:
  struct Entry final {
    std::unique_ptr<CommandList> commands;
    std::uint64_t value{};
  };
  std::array<Entry, Device::MaximumOwnedSubmissions> entries_{};
  std::size_t size_{};
  std::uint64_t last_published_{};
  bool poisoned_{};
};
} // namespace nexora::rhi::detail
