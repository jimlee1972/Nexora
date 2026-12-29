#pragma once
#include "Nexora/Presentation/Surface.h"
#include <algorithm>
#include <map>
#include <set>
#include <stdexcept>
#include <vector>

namespace nexora::player {
// One cache per surface. Only immutable world Atlas generations participate.
// The upload views borrow the current extracted frame until its draw has been recorded.
class TextureStreaming final {
  using Upload = Nexora::Presentation::UiTextureUpload;
  struct Entry {
    std::uint64_t bytes{}, lastUse{};
  };
  std::map<std::uint64_t, Entry> resident;
  std::uint64_t clock{}, used{};

public:
  struct Plan {
    std::vector<Upload> uploads;
    std::vector<std::uint64_t> evict;
    std::uint64_t bytes{};
    bool ready{true};
  };
  std::uint64_t ResidentBytes() const { return used; }
  // Called between frames after a refused acquire. No draw packet is pinned.
  std::vector<std::uint64_t> PressureBatch() const {
    std::vector<std::pair<std::uint64_t, std::uint64_t>> order;
    for (const auto &[id, entry] : resident)
      order.emplace_back(entry.lastUse, id);
    std::sort(order.begin(), order.end());
    std::vector<std::uint64_t> ids;
    for (const auto &item : order) {
      ids.push_back(item.second);
      if (ids.size() == 8)
        break;
    }
    return ids;
  }
  void Forget(std::span<const std::uint64_t> ids) {
    for (auto id : ids) {
      auto it = resident.find(id);
      if (it != resident.end()) {
        used -= it->second.bytes;
        resident.erase(it);
      }
    }
  }
  Plan Prepare(std::span<const Upload> visible, std::uint64_t uploadLimit,
               std::uint64_t cacheLimit) {
    Plan plan;
    ++clock;
    std::set<std::uint64_t> pinned;
    std::uint64_t required{};
    for (const auto &item : visible) {
      if (!item.immutable || !item.textureId || item.pixels.empty() ||
          item.pixels.size() > uploadLimit)
        throw std::runtime_error("Atlas exceeds streaming upload limit or is not immutable");
      if (!pinned.insert(item.textureId).second)
        continue;
      required += item.pixels.size();
      if (required > cacheLimit || pinned.size() > 128)
        throw std::runtime_error("Visible Atlases exceed streaming cache or packet capacity");
      if (auto found = resident.find(item.textureId); found != resident.end()) {
        found->second.lastUse = clock;
        continue;
      }
      if (item.pixels.size() > uploadLimit - plan.bytes) {
        plan.ready = false;
        continue;
      }
      plan.bytes += item.pixels.size();
      plan.uploads.push_back(item);
    }
    // The surface can only release resources between frames. Never exceed the cap even
    // transiently by admitting replacements before the old generations have drained.
    if (used + plan.bytes > cacheLimit || resident.size() + plan.uploads.size() > 256) {
      std::vector<std::pair<std::uint64_t, std::uint64_t>> cold;
      for (const auto &[id, entry] : resident)
        if (!pinned.contains(id))
          cold.emplace_back(entry.lastUse, id);
      std::sort(cold.begin(), cold.end());
      auto projected = used + plan.bytes;
      for (const auto &candidate : cold) {
        const auto id = candidate.second;
        plan.evict.push_back(id);
        projected -= resident.at(id).bytes;
        if (plan.evict.size() == 8 ||
            (projected <= cacheLimit &&
             resident.size() + plan.uploads.size() - plan.evict.size() <= 256))
          break;
      }
      plan.uploads.clear();
      plan.bytes = 0;
      plan.ready = false;
    }
    return plan;
  }
  void Recorded(const Plan &plan) {
    for (const auto &item : plan.uploads) {
      if (resident.emplace(item.textureId, Entry{item.pixels.size(), clock}).second)
        used += item.pixels.size();
    }
  }
};
} // namespace nexora::player
