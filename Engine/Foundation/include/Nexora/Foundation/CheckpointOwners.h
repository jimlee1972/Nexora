#pragma once
#include <cstdint>
#include <memory>
#include <mutex>
#include <set>
#include <stdexcept>

namespace nexora::detail {
// One registry per handle domain. Reload forks share a lease. A trusted replacement
// can reclaim an old ID only after every other holder has let go of it.
class CheckpointOwners final {
  struct Registry {
    std::mutex mutex;
    std::set<std::uint64_t> live, imported;
    std::uint64_t next{1};
  };
  struct Reservation {
    std::shared_ptr<Registry> registry;
    std::uint64_t id{};
    ~Reservation() {
      if (registry) {
        std::lock_guard lock(registry->mutex);
        registry->live.erase(id);
      }
    }
  };
  std::shared_ptr<Registry> registry_ = std::make_shared<Registry>();

public:
  using Lease = std::shared_ptr<const std::uint64_t>;
  Lease Allocate() { return Take(0); }
  Lease Reclaim(std::uint64_t saved) {
    return saved && saved != UINT64_MAX ? Take(saved) : Lease{};
  }

private:
  Lease Take(std::uint64_t saved) {
    auto token = std::make_shared<Reservation>();
    auto &r = *registry_;
    std::lock_guard lock(r.mutex);
    if (!saved) {
      // Skip imported IDs even after retirement. A large saved ID must never
      // push the ordinary allocation counter to exhaustion.
      while (r.imported.erase(r.next))
        ++r.next;
      if (r.next == UINT64_MAX)
        throw std::overflow_error("handle owner exhausted");
      token->id = r.next++;
    } else {
      if (saved >= r.next)
        r.imported.insert(saved);
      token->id = saved;
    }
    if (!r.live.insert(token->id).second)
      return {};
    token->registry = registry_;
    return Lease(token, &token->id);
  }
};
} // namespace nexora::detail
