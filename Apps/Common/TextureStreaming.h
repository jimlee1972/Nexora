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
  // A rejected scene candidate can leave an unknown prefix of native uploads.
  std::set<std::uint64_t> unconfirmed;
  std::uint64_t clock{}, used{};
  unsigned level_{};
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
  void Rejected(const Plan &plan) {
    for (const auto &item : plan.uploads)
      unconfirmed.insert(item.textureId);
  }
  // A game packet must publish all visible Sprites together. Keep room for both
  // a new candidate and a retained redraw (up to 64 Atlases each).
  template <class Release> bool BeginGameFrame(unsigned level, Release release) {
    level = (std::min)(level, 2U);
    std::vector<std::uint64_t> ids(unconfirmed.begin(), unconfirmed.end());
    const std::size_t keep = level != level_ ? 0 : (level ? 64 : 128);
    if (resident.size() > keep) {
      auto cold = PressureBatch(resident.size() - keep);
      ids.insert(ids.end(), cold.begin(), cold.end());
    }
    if (!ids.empty() && !release(ids))
      return false;
    Forget(ids);
    level_ = level;
    return true;
  }
  std::uint64_t ResidentCount(std::span<const std::uint64_t> ids) const {
    std::uint64_t count{};
    for (auto id : ids)
      count += resident.contains(id);
    return count;
  }
  bool Reduced() const { return level_ != 0; }
  template <class Release> bool SetReduced(unsigned level, Release release) {
    level = (std::min)(level, 2U);
    std::vector<std::uint64_t> ids(unconfirmed.begin(), unconfirmed.end());
    if (level != level_)
      for (const auto &item : resident)
        ids.push_back(item.first);
    if (!ids.empty() && !release(ids))
      return false;
    Forget(ids);
    level_ = level;
    return true;
  }
  std::uint64_t ResidentBytes() const { return used; }
  // Called between frames after a refused acquire. No draw packet is pinned.
  std::vector<std::uint64_t> PressureBatch(std::size_t limit = 8) const {
    std::vector<Candidate> order;
    for (const auto &[id, entry] : resident)
      order.push_back(Priority(id, entry));
    std::sort(order.begin(), order.end());
    std::vector<std::uint64_t> ids;
    for (const auto &item : order) {
      if (ids.size() == limit)
        break;
      ids.push_back(std::get<2>(item));
    }
    return ids;
  }
  void Forget(std::span<const std::uint64_t> ids) {
    for (auto id : ids) {
      unconfirmed.erase(id);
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
      const bool half = level_ && item.width >= 4 && item.height >= 4 && item.width <= 4096 &&
                        item.height <= 4096 && !(item.width % 2) && !(item.height % 2) &&
                        item.rowPitch == item.width * 4 &&
                        item.pixels.size() == std::size_t(item.rowPitch) * item.height;
      const bool quarter = half && level_ == 2 && item.width >= 8 && item.height >= 8 &&
                           item.width % 4 == 0 && item.height % 4 == 0;
      const auto bytes = item.pixels.size() / (quarter ? 16 : half ? 4 : 1);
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
      if (half) {
        std::vector<std::byte> intermediate;
        if (quarter)
          Half(item, intermediate);
        Half(item, plan.mipStorage.emplace_back());
      }
      plan.bytes += bytes;
      plan.uploads.push_back(item);
    }
    // The surface can only release resources between frames. Never exceed the cap even
    // transiently by admitting replacements before the old generations have drained.
    if (level_)
      cacheLimit = (std::max)(required, cacheLimit >> level_);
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
          std::uint64_t cacheLimit, std::uint64_t &evictions, unsigned level = 1) {
    using Nexora::Presentation::SurfaceStatus;
    std::set<std::uint64_t> pinned;
    level = std::clamp(level, 1U, 2U);
    if (level == level_)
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
    for (auto id : unconfirmed)
      if (std::find(ids.begin(), ids.end(), id) == ids.end())
        ids.push_back(id);
    const auto status = surface.RestartBudgetFrame(ids);
    if (status != SurfaceStatus::Ready) {
      if (status == SurfaceStatus::BudgetExceeded || status == SurfaceStatus::OutOfDate ||
          status == SurfaceStatus::Occluded || status == SurfaceStatus::ZeroExtent) {
        // Retirement may have succeeded before reacquisition failed. Reconcile between frames.
        Forget(ids);
        unconfirmed.insert(ids.begin(), ids.end());
      }
      return status;
    }
    Forget(ids);
    evictions += known;
    level_ = level;
    plan = Prepare(visible, uploadLimit, cacheLimit);
    return SurfaceStatus::Ready;
  }
  void Recorded(const Plan &plan) {
    for (const auto &item : plan.uploads) {
      unconfirmed.erase(item.textureId);
      if (resident.emplace(item.textureId, Entry{item.pixels.size(), clock}).second)
        used += item.pixels.size();
    }
  }
};
} // namespace nexora::player
