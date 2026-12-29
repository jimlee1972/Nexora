#pragma once
#include "Nexora/Presentation/Surface.h"
#include <algorithm>
#include <map>
#include <set>
#include <stdexcept>
#include <tuple>
#include <vector>

namespace nexora::player {
// One cache per surface. Only immutable world Atlas generations participate.
// The upload views borrow the current extracted frame until its draw has been recorded.
class TextureStreaming final {
  using Upload = Nexora::Presentation::UiTextureUpload;
  struct Entry {
    std::uint64_t bytes{}, lastUse{};
    unsigned hits{};
  };
  std::map<std::uint64_t, Entry> resident;
  std::uint64_t clock{}, used{};
  bool reduced_{};
  using Candidate = std::tuple<unsigned, std::uint64_t, std::uint64_t>;
  Candidate Priority(std::uint64_t id, const Entry &entry) const {
    // Repeatedly visible Atlases keep priority for 30 frames. Cold generations age out.
    return {clock - entry.lastUse <= 30 ? entry.hits : 0U, entry.lastUse, id};
  }
  static void Half(Upload &item, std::vector<std::byte> &pixels) {
    const auto pitch = item.rowPitch;
    item.width /= 2;
    item.height /= 2;
    item.rowPitch = item.width * 4;
    pixels.resize(std::size_t(item.rowPitch) * item.height);
    for (unsigned y = 0; y < item.height; ++y)
      for (unsigned x = 0; x < item.width; ++x) {
        auto *dst = pixels.data() + y * item.rowPitch + x * 4;
        const auto *src = item.pixels.data() + 2 * y * pitch + 8 * x;
        if (item.nearest) {
          std::copy_n(src, 4, dst);
          continue;
        }
        unsigned alpha{}, rgb[3]{};
        for (auto offset : {0U, 4U, pitch, pitch + 4}) {
          const auto a = std::to_integer<unsigned>(src[offset + 3]);
          alpha += a;
          for (unsigned channel = 0; channel < 3; ++channel)
            rgb[channel] += std::to_integer<unsigned>(src[offset + channel]) * a;
        }
        for (unsigned channel = 0; channel < 3; ++channel)
          dst[channel] = std::byte(alpha ? (rgb[channel] + alpha / 2) / alpha : 0);
        dst[3] = std::byte((alpha + 2) / 4);
      }
    item.pixels = pixels;
  }

public:
  struct Plan {
    std::vector<Upload> uploads;
    std::vector<std::vector<std::byte>> mipStorage;
    Plan() = default;
    Plan(Plan &&) = default;
    Plan &operator=(Plan &&) = default;
    std::vector<std::uint64_t> evict;
    std::uint64_t bytes{};
    bool ready{true};
  };
  bool Reduced() const { return reduced_; }
  template <class Release> bool SetReduced(bool enabled, Release release) {
    if (enabled == reduced_)
      return true;
    std::vector<std::uint64_t> ids;
    for (const auto &item : resident)
      ids.push_back(item.first);
    if (!ids.empty() && !release(ids))
      return false;
    Forget(ids);
    reduced_ = enabled;
    return true;
  }
  std::uint64_t ResidentBytes() const { return used; }
  // Called between frames after a refused acquire. No draw packet is pinned.
  std::vector<std::uint64_t> PressureBatch() const {
    std::vector<Candidate> order;
    for (const auto &[id, entry] : resident)
      order.push_back(Priority(id, entry));
    std::sort(order.begin(), order.end());
    std::vector<std::uint64_t> ids;
    for (const auto &item : order) {
      ids.push_back(std::get<2>(item));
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
    for (auto item : visible) {
      if (!item.immutable || !item.textureId || item.pixels.empty() ||
          item.pixels.size() > uploadLimit)
        throw std::runtime_error("Atlas exceeds streaming upload limit or is not immutable");
      if (!pinned.insert(item.textureId).second)
        continue;
      const bool half = reduced_ && item.width >= 4 && item.height >= 4 && item.width <= 4096 &&
                        item.height <= 4096 && !(item.width % 2) && !(item.height % 2) &&
                        item.rowPitch == item.width * 4 &&
                        item.pixels.size() == std::size_t(item.rowPitch) * item.height;
      const auto bytes = half ? item.pixels.size() / 4 : item.pixels.size();
      required += bytes;
      if (required > cacheLimit || pinned.size() > 128)
        throw std::runtime_error("Visible Atlases exceed streaming cache or packet capacity");
      if (auto found = resident.find(item.textureId); found != resident.end()) {
        auto &entry = found->second;
        entry.hits = clock - entry.lastUse > 30 ? 0 : (std::min)(entry.hits + 1, 3U);
        entry.lastUse = clock;
        continue;
      }
      if (bytes > uploadLimit - plan.bytes) {
        plan.ready = false;
        continue;
      }
      if (half)
        Half(item, plan.mipStorage.emplace_back());
      plan.bytes += bytes;
      plan.uploads.push_back(item);
    }
    // The surface can only release resources between frames. Never exceed the cap even
    // transiently by admitting replacements before the old generations have drained.
    if (reduced_)
      cacheLimit = (std::max)(required, cacheLimit / 2);
    if (used + plan.bytes > cacheLimit || resident.size() + plan.uploads.size() > 256) {
      std::vector<Candidate> cold;
      for (const auto &[id, entry] : resident)
        if (!pinned.contains(id))
          cold.push_back(Priority(id, entry));
      std::sort(cold.begin(), cold.end());
      auto projected = used + plan.bytes;
      for (const auto &candidate : cold) {
        const auto id = std::get<2>(candidate);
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
  // A refused draw can have installed any prefix of the immutable uploads.
  // End the image and retire those IDs before reusing them at a different size.
  template <class Surface>
  Nexora::Presentation::SurfaceStatus
  Restart(Surface &surface, Plan &plan, std::span<const Upload> visible, std::uint64_t uploadLimit,
          std::uint64_t cacheLimit, std::uint64_t &evictions) {
    using Nexora::Presentation::SurfaceStatus;
    std::set<std::uint64_t> pinned;
    if (reduced_)
      for (const auto &item : visible)
        pinned.insert(item.textureId);
    std::vector<std::uint64_t> ids;
    for (const auto &[id, entry] : resident)
      if (!pinned.contains(id))
        ids.push_back(id);
    const auto known = ids.size();
    // Prepare only schedules unique, nonresident IDs.
    for (const auto &item : plan.uploads)
      ids.push_back(item.textureId);
    const auto status = surface.RestartBudgetFrame(ids);
    if (status != SurfaceStatus::Ready)
      return status; // Terminal for this Player session, including failed reacquisition.
    Forget(ids);
    evictions += known;
    reduced_ = true;
    plan = Prepare(visible, uploadLimit, cacheLimit);
    return SurfaceStatus::Ready;
  }
  void Recorded(const Plan &plan) {
    for (const auto &item : plan.uploads) {
      if (resident.emplace(item.textureId, Entry{item.pixels.size(), clock}).second)
        used += item.pixels.size();
    }
  }
};
} // namespace nexora::player
