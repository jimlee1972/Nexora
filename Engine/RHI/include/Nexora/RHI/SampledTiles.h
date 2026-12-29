#pragma once
#include "Nexora/RHI/SampledUpload.h"
#include <algorithm>
#include <array>
#include <vector>

namespace nexora::rhi::detail {
// A bounded, allocation-free union shared by the residency owner and native
// presentation adapters. Tile coordinates fit in 16 bits for sampled images.
// Keep one excess entry to signal fallback, but retain the full bounding box.
class SampledTiles {
  static constexpr unsigned MaxTiles = 256;
  using Key = std::uint32_t;
  std::array<Key, MaxTiles + 1> tiles_{};
  unsigned size_{};
  unsigned width_, height_, w_, h_;
  SampledRegion fixed_, bounds_;
  static Key Pack(unsigned x, unsigned y) { return (y << 16) | x; }
  void Insert(unsigned x, unsigned y) {
    if (size_ > MaxTiles)
      return;
    auto end = tiles_.begin() + size_;
    const auto key = Pack(x, y);
    auto pos = std::lower_bound(tiles_.begin(), end, key);
    if (pos != end && *pos == key)
      return;
    std::move_backward(pos, end, end + 1);
    *pos = key;
    ++size_;
  }
  void Include(SampledRegion box) {
    if (bounds_.Full()) {
      bounds_ = box;
      return;
    }
    auto x = (std::min)(bounds_.x, box.x), y = (std::min)(bounds_.y, box.y);
    bounds_ = {x, y, (std::max)(bounds_.x + bounds_.width, box.x + box.width) - x,
               (std::max)(bounds_.y + bounds_.height, box.y + box.height) - y};
  }

public:
  // An empty fixed rectangle means that no permanently mapped portion of
  // the finest mip is excluded. A non-empty one is already tile aligned.
  SampledTiles(unsigned width, unsigned height, SampledUpload::Pages pages,
               SampledRegion fixed = {})
      : width_(width), height_(height), w_(pages.width), h_(pages.height), fixed_(fixed),
        bounds_(fixed) {
    if (!width || !height || width > 16384 || height > 16384 || !w_ || !h_ || w_ > 65536 ||
        h_ > 65536 || pages.capacity > MaxTiles)
      throw std::invalid_argument("invalid sparse layout");
    fixed.Validate(width, height);
    if (!fixed.Full() &&
        (fixed.x % w_ || fixed.y % h_ || (fixed.width % w_ && fixed.x + fixed.width != width) ||
         (fixed.height % h_ && fixed.y + fixed.height != height)))
      throw std::invalid_argument("unaligned permanent sparse bounds");
  }
  void Keep(std::span<const SampledRegion> additions) {
    for (auto old : additions) {
      Include(old);
      Insert(old.x, old.y);
    }
  }
  void Add(SampledRegion requested) {
    auto box = requested.Coverage(width_, height_, w_, h_);
    Include(box);
    for (unsigned y = box.y; y < box.y + box.height && size_ <= MaxTiles; y += h_)
      for (unsigned x = box.x; x < box.x + box.width && size_ <= MaxTiles; x += w_) {
        if (x >= fixed_.x && x < fixed_.x + fixed_.width && y >= fixed_.y &&
            y < fixed_.y + fixed_.height) {
          x = fixed_.x + ((fixed_.width - 1) / w_) * w_;
          continue;
        }
        Insert(x, y);
      }
  }
  unsigned Count() const { return size_; }
  SampledRegion Bounds() const { return bounds_; }
  bool Contains(SampledRegion tile) const {
    return std::binary_search(tiles_.begin(), tiles_.begin() + size_, Pack(tile.x, tile.y));
  }
  // Free pages first. A retained tile cannot be displaced by a preceding
  // rectangle, including the border needed for bilinear filtering.
  std::vector<SampledUpload::TilePatch> Missing(std::span<const SampledRegion> live,
                                                unsigned capacity, unsigned limit,
                                                bool recycle) const {
    if (!limit || capacity > MaxTiles || live.size() > capacity || size_ > capacity)
      throw std::invalid_argument("sparse transfer outside page capacity");
    std::vector<SampledUpload::TilePatch> pending;
    std::size_t nextFree = live.size(), victim{};
    for (unsigned i = 0; i < size_; ++i) {
      const unsigned x = tiles_[i] & 65535U, y = tiles_[i] >> 16;
      SampledRegion tile{x, y, (std::min)(width_ - x, w_), (std::min)(height_ - y, h_)};
      if (std::ranges::find(live, tile) != live.end())
        continue;
      if (nextFree < capacity)
        pending.push_back({static_cast<unsigned>(++nextFree), tile, {}});
      else {
        while (victim < live.size() && Contains(live[victim]))
          ++victim;
        if (!recycle || victim >= live.size())
          throw std::logic_error("missing sparse replacement page");
        pending.push_back({static_cast<unsigned>(victim + 1), tile, live[victim]});
        ++victim;
      }
      if (pending.size() == limit)
        break;
    }
    return pending;
  }
};
} // namespace nexora::rhi::detail
