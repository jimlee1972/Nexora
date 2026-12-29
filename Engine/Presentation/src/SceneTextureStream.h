#pragma once
#include "SceneTextureMipmaps.h"
#include <map>

namespace Nexora::Presentation::detail {
// One scene packet per acquired image. The caller retains complete CPU generations.
class SceneTextureStream {
  struct Entry {
    std::uint64_t frame;
    std::uint32_t width, height;
    bool ready;
  };
  std::map<std::uint64_t, Entry> entries_;
  std::uint64_t frame_{}, refusals_{}, shared_{};
  unsigned cooldown_{};
  unsigned level_{};

public:
  bool Reduced() const { return level_ != 0; }
  unsigned Level() const { return level_; }
  void Forget(std::span<const std::uint64_t> ids) {
    for (auto id : ids)
      entries_.erase(id);
  }
  template <class Release>
  SurfaceStatus Begin(const SurfaceMemoryUsage &usage, Release release, bool force = false) {
    const auto hot = [](auto used, auto cap) { return cap && used >= cap - cap / 10; };
    const auto warm = [](auto used, auto cap) { return cap && used > cap - cap / 4; };
    const auto critical = [](auto used, auto cap) { return cap && used >= cap - cap / 32; };
    auto next = level_;
    auto remaining = cooldown_;
    if (usage.overBudgetBytes || usage.HeadroomBytes() == 0 ||
        critical(usage.reservedBytes, usage.budgetBytes) ||
        critical(usage.adapterReservedBytes, usage.adapterBudgetBytes)) {
      next = 2;
      remaining = 120;
    } else if (force || usage.refusals != refusals_ || usage.adapterRefusals != shared_ ||
               hot(usage.reservedBytes, usage.budgetBytes) ||
               hot(usage.adapterReservedBytes, usage.adapterBudgetBytes)) {
      next = force ? (std::min)(2U, next + 1) : (std::max)(next, 1U);
      remaining = 120;
    } else if (remaining && !warm(usage.reservedBytes, usage.budgetBytes) &&
               !warm(usage.adapterReservedBytes, usage.adapterBudgetBytes) && !--remaining) {
      if (--next)
        remaining = 120;
    }
    std::vector<std::uint64_t> retire;
    for (const auto &[id, item] : entries_)
      if (force || next != level_ || !item.ready || frame_ - item.frame >= (next ? 1U : 30U))
        retire.push_back(id);
    // Leave at least one complete 16-upload packet plus backend defaults free.
    if (entries_.size() - retire.size() > 32) {
      for (const auto &[id, item] : entries_)
        if (item.frame != frame_ && std::ranges::find(retire, id) == retire.end())
          retire.push_back(id);
    }
    if (!retire.empty()) {
      const auto status = release(retire);
      if (status != SurfaceStatus::Ready)
        return status;
      Forget(retire);
    }
    level_ = next;
    cooldown_ = remaining;
    refusals_ = usage.refusals;
    shared_ = usage.adapterRefusals;
    ++frame_;
    return SurfaceStatus::Ready;
  }
  template <class Submit> SurfaceStatus Draw(const SceneDrawData &source, Submit submit) {
    if (source.textureUploads.size() > 16)
      return SurfaceStatus::InvalidDescriptor;
    std::vector<UiTextureUpload> uploads;
    std::vector<std::vector<std::byte>> owned;
    for (auto item : source.textureUploads) {
      if (!item.textureId || item.textureId >= UINT64_MAX - 1 || !item.width || !item.height ||
          item.width > 1024 || item.height > 1024 || item.rowPitch != item.width * 4 ||
          item.pixels.size() != std::size_t(item.rowPitch) * item.height)
        return SurfaceStatus::InvalidDescriptor;
      auto [it, added] =
          entries_.try_emplace(item.textureId, Entry{frame_, item.width, item.height, false});
      if (!added) {
        if (it->second.frame == frame_ || !it->second.ready || it->second.width != item.width ||
            it->second.height != item.height)
          return SurfaceStatus::InvalidDescriptor;
        it->second.frame = frame_;
        continue;
      }
      if (level_) {
        const auto semantic = ResolveSceneMipSemantic(source, item.textureId);
        if (semantic != SceneMipSemantic::None) {
          const auto chain = BuildSceneTextureMipmaps(item, semantic);
          if (chain.levels > 1) {
            std::size_t offset = 0;
            for (unsigned i = 0; i < level_ && i + 1 < chain.levels; ++i) {
              offset += std::size_t(item.rowPitch) * item.height;
              item.width = std::max(1U, item.width / 2);
              item.height = std::max(1U, item.height / 2);
              item.rowPitch = item.width * 4;
            }
            const auto mip = std::span<const std::byte>(chain.bytes)
                                 .subspan(offset, std::size_t(item.rowPitch) * item.height);
            item.pixels = owned.emplace_back(mip.begin(), mip.end());
          }
        }
      }
      uploads.push_back(item);
    }
    auto packet = source;
    packet.textureUploads = uploads;
    const auto status = submit(packet);
    if (status == SurfaceStatus::Ready)
      for (const auto &item : uploads)
        entries_.at(item.textureId).ready = true;
    return status;
  }
};
} // namespace Nexora::Presentation::detail
