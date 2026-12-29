#pragma once

#include <cstdint>
#include <limits>
#include <stdexcept>
#include <vector>

namespace nexora::core {

template <typename Tag> struct Handle final {
  std::uint32_t index{std::numeric_limits<std::uint32_t>::max()};
  std::uint32_t generation{0};

  [[nodiscard]] constexpr bool IsValid() const noexcept { return generation != 0; }
  friend constexpr bool operator==(Handle, Handle) noexcept = default;
};

template <typename Tag> class HandlePool final {
public:
  using HandleType = Handle<Tag>;

  [[nodiscard]] HandleType Create() {
    // Moving the vector can leave a scalar head in the emptied source pool.
    if (slots_.empty())
      free_head_ = End;
    if (free_head_ != End) {
      const auto index = free_head_;
      auto &slot = slots_[index];
      free_head_ = slot.link;
      slot.link = index;
      return {index, slot.generation};
    }
    if (slots_.size() >= End)
      throw std::length_error("handle index exhausted");
    const auto index = static_cast<std::uint32_t>(slots_.size());
    slots_.push_back({1, index});
    return {index, 1};
  }

  [[nodiscard]] bool Destroy(HandleType handle) noexcept {
    if (!Contains(handle))
      return false;
    auto &slot = slots_[handle.index];
    if (slot.generation == UINT32_MAX) {
      // Retire permanently before generation wrap. Never link this slot again.
      slot.link = End;
    } else {
      ++slot.generation;
      slot.link = free_head_;
      free_head_ = handle.index;
    }
    return true;
  }

  [[nodiscard]] bool Contains(HandleType handle) const noexcept {
    return handle.IsValid() && handle.index < slots_.size() &&
           slots_[handle.index].link == handle.index &&
           slots_[handle.index].generation == handle.generation;
  }

private:
  static constexpr std::uint32_t End = UINT32_MAX;
  struct Slot final {
    std::uint32_t generation;
    // A live slot points to itself. Free slots form a stack ending at End.
    std::uint32_t link;
  };
  std::vector<Slot> slots_;
  std::uint32_t free_head_{End};
};

} // namespace nexora::core
