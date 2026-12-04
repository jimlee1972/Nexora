#pragma once

#include "Nexora/RHI/Device.h"

#include <array>
#include <limits>
#include <utility>

namespace nexora::rhi::detail {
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
