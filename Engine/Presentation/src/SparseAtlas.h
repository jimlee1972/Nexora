#pragma once
#include "AtlasUpload.h"
#include "Nexora/RHI/SampledTiles.h"
#include <cmath>
#include <cstring>
#include <limits>
#include <map>

namespace Nexora::Presentation::detail {
// The source pixels can disappear as soon as the upload returns. Own one
// immutable copy while the atlas is sparse, including its complete mip tail.
struct SparseAtlas {
  using Region = nexora::rhi::SampledRegion;
  using Upload = nexora::rhi::SampledUpload;
  using Tiles = nexora::rhi::detail::SampledTiles;
  UiTextureUpload source{};
  std::vector<std::byte> pixels;
  Upload::Pages pages{};
  unsigned limit{}, plannedCapacity{}, requiredCapacity{};
  bool exactFirst{};
  bool replacement{}, independentCopy{};
  std::uint64_t GrowthBytes() const { return (plannedCapacity - pages.capacity) * pageBytes; }
  std::vector<Region> live;
  std::vector<Upload::TilePatch> patches;
  std::uint64_t backingBytes{}, lastUpdate{};
  // Backend-specific offset of the base pages within the backing allocation.
  std::uint64_t pageOffset{}, pageBytes{};

  // The rasterizer interpolates within each triangle. Unioning the entire
  // command's bounding box would also load every tile between distant quads.
  bool Collect(const TwoDLinearDrawData &draw, Tiles &wanted) const {
    const auto key = source.textureId;
    if (draw.lighting && draw.lighting->styles.size() != draw.world.commands.size())
      return false;
    std::size_t work = 1000000;
    Region previous{};
    // All three samplers clamp to edge. SampledTiles adds the filtering
    // border after this step, then snaps outward to the native tile grid.
    const auto texel = [](float value, unsigned size) {
      return (std::min)(static_cast<unsigned>(std::clamp(value, 0.f, 1.f) * size), size - 1);
    };
    const auto add = [&](float u0, float v0, float u1, float v1) {
      const auto x = texel((std::min)(u0, u1), source.width);
      const auto y = texel((std::min)(v0, v1), source.height);
      const auto right = texel((std::max)(u0, u1), source.width);
      const auto bottom = texel((std::max)(v0, v1), source.height);
      Region box{x, y, right - x + 1, bottom - y + 1};
      if (previous != box) {
        wanted.Add(box);
        previous = box;
      }
      return wanted.Count() <= limit;
    };
    for (const auto *data : {&draw.world, &draw.overlay}) {
      for (std::size_t command = 0; command < data->commands.size(); ++command) {
        const auto &cmd = data->commands[command];
        if (!cmd.elementCount)
          continue;
        if (cmd.spriteMask) {
          // sprite_mask.slang clamps every transformed screen coordinate
          // into this layer, even for fragments outside the visible mask.
          const auto &mask = *cmd.spriteMask;
          for (unsigned i = 0; i < mask.count; ++i) {
            if (mask.textures[i] != key)
              continue;
            const auto &layer = mask.layers[i];
            const auto &r = layer.rectangle;
            const auto du = (std::min)(layer.u[3], (r[2] - r[0]) * .5F);
            const auto dv = (std::min)(layer.v[3], (r[3] - r[1]) * .5F);
            if (!add(r[0] + du, r[1] + dv, r[2] - du, r[3] - dv))
              return false;
          }
        }
        const auto *style =
            data == &draw.world && draw.lighting ? &draw.lighting->styles[command] : nullptr;
        const bool emission = style && style->emissionTexture == key;
        if (cmd.textureId != key && !emission)
          continue;
        const auto include = [&](float u0, float v0, float u1, float v1) {
          const auto &bounds = cmd.sampleBounds;
          u0 = std::clamp(u0, bounds[0], bounds[2]);
          u1 = std::clamp(u1, bounds[0], bounds[2]);
          v0 = std::clamp(v0, bounds[1], bounds[3]);
          v1 = std::clamp(v1, bounds[1], bounds[3]);
          if (cmd.textureId == key && !add(u0, v0, u1, v1))
            return false;
          if (!emission)
            return true;
          // twod_linear.slang applies the emission transform after the
          // base clamp. Cover both signs and fused or split multiply-add.
          const auto &uv = style->emissionUv;
          const auto mapped = [&](float a, float b, unsigned axis) {
            const float scale = uv[axis], bias = uv[axis + 2];
            const auto padding =
                8 * std::numeric_limits<float>::epsilon() * (1 + std::abs(scale) + std::abs(bias));
            const auto x = a * scale + bias, y = b * scale + bias;
            return std::array{(std::min)(x, y) - padding, (std::max)(x, y) + padding};
          };
          const auto u = mapped(u0, u1, 0);
          const auto v = mapped(v0, v1, 1);
          return add(u[0], v[0], u[1], v[1]);
        };
        if (cmd.instanceCount) {
          if (cmd.instanceCount > work)
            return false;
          work -= cmd.instanceCount;
          for (const auto &quad :
               data->spriteInstances.subspan(cmd.firstInstance, cmd.instanceCount))
            if (!include(quad.uv[0], quad.uv[1], quad.uv[2], quad.uv[3]))
              return false;
          continue;
        }
        const std::size_t stride = data->indices32Bit ? 4 : 2;
        const auto count = data->indices.size() / stride;
        if (cmd.elementCount % 3 || cmd.indexOffset > count ||
            cmd.elementCount > count - cmd.indexOffset || cmd.elementCount > work)
          return false;
        work -= cmd.elementCount;
        auto indices = data->indices.data() + cmd.indexOffset * stride;
        for (unsigned i = 0; i < cmd.elementCount; i += 3) {
          float u0{}, v0{}, u1{}, v1{};
          for (unsigned corner = 0; corner < 3; ++corner) {
            std::uint32_t index{};
            if (data->indices32Bit)
              std::memcpy(&index, indices, 4);
            else {
              std::uint16_t small{};
              std::memcpy(&small, indices, 2);
              index = small;
            }
            indices += stride;
            const auto offset = std::int64_t(index) + cmd.vertexOffset;
            if (offset < 0 || std::size_t(offset) >= data->vertices.size())
              return false;
            const auto &uv = data->vertices[offset].uv;
            if (!std::isfinite(uv[0]) || !std::isfinite(uv[1]))
              return false;
            u0 = corner ? (std::min)(u0, uv[0]) : uv[0];
            v0 = corner ? (std::min)(v0, uv[1]) : uv[1];
            u1 = corner ? (std::max)(u1, uv[0]) : uv[0];
            v1 = corner ? (std::max)(v1, uv[1]) : uv[1];
          }
          if (!include(u0, v0, u1, v1))
            return false;
        }
      }
    }
    return true;
  }

  bool Begin(const TwoDLinearDrawData &draw, unsigned tileWidth, unsigned tileHeight) {
    if (!tileWidth || !tileHeight || tileWidth > 65536 || tileHeight > 65536 ||
        (source.blockBytes && (tileWidth % 4 || tileHeight % 4)))
      return false;
    const auto total = ((source.width + tileWidth - 1) / tileWidth) *
                       ((source.height + tileHeight - 1) / tileHeight);
    limit = (std::min)(256U, total - total / 4);
    pages = {tileWidth, tileHeight, limit};
    Tiles wanted(source.width, source.height, pages);
    if (total < 4 || !Collect(draw, wanted))
      return false;
    if (!wanted.Count()) {
      const auto *prefetch = draw.world.atlasPrefetch;
      if (!prefetch || !ValidateSpriteInstances(*prefetch))
        return false;
      TwoDLighting hidden{};
      hidden.styles = prefetch->prefetchStyles;
      const auto *lighting = hidden.styles.empty() ? nullptr : &hidden;
      if (!ValidateTwoDLighting(lighting, prefetch->commands.size()) ||
          !Collect({*prefetch, {}, {}, lighting}, wanted) || !wanted.Count())
        return false;
    }
    requiredCapacity = wanted.Count();
    plannedCapacity = pages.capacity =
        exactFirst ? requiredCapacity : (std::min)(limit, (std::max)(4U, 2 * requiredCapacity));
    pixels.assign(source.pixels.begin(), source.pixels.end());
    source.pixels = pixels;
    live.reserve(pages.capacity);
    patches = wanted.Missing(live, pages.capacity, 256, true);
    return true;
  }
  bool Plan(const TwoDLinearDrawData &draw, bool exact = false) {
    Tiles wanted(source.width, source.height, pages);
    if (!Collect(draw, wanted))
      return false;
    requiredCapacity = wanted.Count();
    plannedCapacity = pages.capacity;
    if (requiredCapacity > pages.capacity) {
      if (!pageBytes || backingBytes >= source.pixels.size())
        return false;
      const auto available = (source.pixels.size() - backingBytes - 1) / pageBytes;
      const auto maximum =
          pages.capacity +
          static_cast<unsigned>((std::min)(available, std::uint64_t(limit - pages.capacity)));
      if (wanted.Count() > maximum)
        return false;
      plannedCapacity = exact
                            ? requiredCapacity
                            : (std::min)(maximum, (std::max)(requiredCapacity, 2 * pages.capacity));
      live.reserve(plannedCapacity);
    }
    patches = wanted.Missing(live, plannedCapacity, 256, true);
    return true;
  }

  // Fixed-size sparse heaps need a new parent. Borrow the current source
  // while recording the replacement, transfer CPU ownership only on success.
  SparseAtlas Replacement(const TwoDLinearDrawData &draw) const {
    SparseAtlas next;
    next.source = source;
    next.pages = {pages.width, pages.height, plannedCapacity};
    next.limit = limit;
    next.plannedCapacity = plannedCapacity;
    next.replacement = true;
    Tiles wanted(source.width, source.height, next.pages);
    if (Collect(draw, wanted) && wanted.Count() <= plannedCapacity) {
      next.live.reserve(plannedCapacity);
      next.patches = wanted.Missing({}, plannedCapacity, 256, true);
    }
    return next;
  }

  struct Copy {
    Region box;
    unsigned level{}, rows{}, rowBytes{}, pitch{};
    std::size_t offset{}, sourceOffset{};
    unsigned sourcePitch{};
  };
  // Only transfer changed base tiles. Every coarser level is permanently
  // mapped and copied once, even when the hardware stores it outside a tail.
  template <class Visit>
  std::size_t Copies(unsigned placement, unsigned alignment, Visit visit) const {
    std::size_t bytes{};
    const auto block = source.blockBytes ? 4U : 1U;
    const auto unit = source.blockBytes ? source.blockBytes : 4U;
    const auto align = [](std::size_t n, unsigned multiple) {
      return (n + multiple - 1) / multiple * multiple;
    };
    const auto append = [&](unsigned level, Region box, std::size_t start, unsigned srcPitch) {
      const auto rows = (box.height + block - 1) / block,
                 row = ((box.width + block - 1) / block) * unit;
      const auto pitch = static_cast<unsigned>(align(row, alignment));
      bytes = align(bytes, placement);
      visit(Copy{box, level, rows, row, pitch, bytes,
                 start + std::size_t(box.y / block) * srcPitch + box.x / block * unit, srcPitch});
      bytes += std::size_t(pitch) * rows;
    };
    for (const auto &patch : patches)
      append(0, patch.region, 0, source.rowPitch);
    if (live.empty()) {
      auto w = source.width, h = source.height;
      std::size_t offset{};
      for (unsigned level = 1, levels = source.ValidLevels(); level < levels; ++level) {
        offset += AtlasLevelBytes(w, h, source.blockBytes);
        w = (std::max)(1U, w / 2);
        h = (std::max)(1U, h / 2);
        append(level, {0, 0, w, h}, offset, (w + block - 1) / block * unit);
      }
    }
    return bytes;
  }
  void Write(void *buffer, unsigned placement, unsigned alignment) const {
    Copies(placement, alignment, [&](const Copy &item) {
      for (unsigned row = 0; row < item.rows; ++row)
        std::memcpy(static_cast<std::byte *>(buffer) + item.offset + row * item.pitch,
                    source.pixels.data() + item.sourceOffset + row * item.sourcePitch,
                    item.rowBytes);
    });
  }
  void Commit(SparseAtlasDiagnostics &stats, std::uint64_t frame) {
    if (replacement) {
      ++stats.replacements;
      replacement = false;
    } else if (live.empty())
      ++stats.creations;
    else
      ++stats.updates;
    if (plannedCapacity > pages.capacity) {
      ++stats.extensions;
      backingBytes += GrowthBytes();
      pages.capacity = plannedCapacity;
    }
    const auto bytes = Copies(1, 1, [](const Copy &) {});
    stats.uploadedBytes += bytes;
    if (independentCopy) {
      ++stats.copyQueueBatches;
      stats.copyQueueBytes += bytes;
      independentCopy = false;
    }
    stats.uploadedTiles += patches.size();
    for (const auto &patch : patches) {
      if (patch.release.Full())
        live.push_back(patch.region);
      else {
        live[patch.page - 1] = patch.region;
        ++stats.recycledTiles;
      }
    }
    patches.clear();
    lastUpdate = frame;
  }
};

class SparseAtlasCache {
  static constexpr std::size_t CpuLimit = 64U << 20;
  std::map<std::uint64_t, SparseAtlas> atlases_;
  SparseAtlasDiagnostics stats_{};

public:
  void Configure(bool enabled, bool supported) {
    stats_.enabled = enabled;
    stats_.supported = enabled && supported;
  }
  bool Supported() const { return stats_.supported; }
  bool Active() const { return !atlases_.empty(); }
  SparseAtlasDiagnostics Diagnostics() const {
    auto result = stats_;
    result.atlases = atlases_.size();
    for (const auto &entry : atlases_) {
      auto &atlas = entry.second;
      result.backingBytes += atlas.backingBytes;
      result.mappedTiles += atlas.live.size();
      result.capacityTiles += atlas.pages.capacity;
    }
    return result;
  }
  void Remove(std::uint64_t id) {
    const auto it = atlases_.find(id);
    if (it != atlases_.end()) {
      stats_.sourceBytes -= it->second.pixels.size();
      atlases_.erase(it);
    }
  }
  void Clear() {
    atlases_.clear();
    stats_.sourceBytes = 0;
  }

  // Called once before recording UI (or the union of world + overlay).
  // Callbacks publish native ownership only after all fallible preparation.
  template <class Textures, class Create, class Patch, class Dense>
  bool Prepare(const TwoDLinearDrawData &draw, std::uint64_t frame, const Textures &textures,
               Create create, Patch patch, Dense dense) {
    if (!stats_.enabled)
      return true;
    for (auto it = atlases_.begin(); it != atlases_.end();) {
      auto &atlas = it->second;
      ++it;
      if (atlas.Plan(draw)) {
        if (atlas.patches.empty())
          continue;
        // Never submit overlapping sparse binds for a retried recording.
        if (atlas.lastUpdate != frame) {
          bool submitted = patch(atlas);
          // A failed callback has submitted no mapping. Re-plan from the
          // published tiles so the smaller heap can recycle different pages.
          if (!submitted && atlas.requiredCapacity > atlas.pages.capacity &&
              atlas.plannedCapacity > atlas.requiredCapacity && atlas.Plan(draw, true)) {
            submitted = patch(atlas);
            if (submitted)
              ++stats_.reserveReductions;
          }
          if (submitted) {
            atlas.Commit(stats_, frame);
            continue;
          }
        }
      }
      if (!dense(atlas.source))
        return false;
      ++stats_.denseFallbacks;
      Remove(atlas.source.textureId);
    }
    for (const auto *packet : {&draw.world, &draw.overlay})
      for (const auto &item : packet->textureUploads) {
        if (!item.immutable || !item.textureId || !(item.atlasHigh || item.atlasLow) ||
            item.pixels.size() < (512U << 10) || item.width > 4096 || item.height > 4096 ||
            !item.ValidLevels() || textures.contains(item.textureId))
          continue;
        if (!stats_.supported || atlases_.size() >= 64 ||
            item.pixels.size() > CpuLimit - stats_.sourceBytes) {
          ++stats_.denseFallbacks;
          continue;
        }
        auto [it, inserted] = atlases_.try_emplace(item.textureId);
        if (!inserted)
          continue;
        auto &atlas = it->second;
        atlas.source = item;
        try {
          if (!create(atlas)) {
            // Only retry after a valid plan that included spare pages. An
            // unsupported layout or excessive coverage goes directly dense.
            const bool trim =
                atlas.requiredCapacity && atlas.plannedCapacity > atlas.requiredCapacity;
            if (trim) {
              atlas = {};
              atlas.source = item;
              atlas.exactFirst = true;
            }
            if (!trim || !create(atlas)) {
              atlases_.erase(it);
              ++stats_.denseFallbacks;
              continue;
            }
            ++stats_.reserveReductions;
          }
        } catch (...) {
          atlases_.erase(it);
          throw;
        }
        stats_.sourceBytes += atlas.pixels.size();
        atlas.Commit(stats_, frame);
      }
    return true;
  }
};
} // namespace Nexora::Presentation::detail
