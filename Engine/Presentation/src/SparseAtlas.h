#pragma once
#include "AtlasUpload.h"
#include "Nexora/RHI/SampledTiles.h"
#include <bitset>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <optional>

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
  static constexpr unsigned MaxTiledLevels = 3;
  unsigned tiledLevels{1};
  struct Tile {
    Region region{};
    unsigned level{};
    bool operator==(const Tile &) const = default;
  };
  struct Patch {
    unsigned page{};
    Region region{}, release{};
    unsigned level{}, releaseLevel{};
    bool onDevice{};
  };
  std::array<unsigned, 256> heat{};
  std::array<std::uint64_t, 256> boundFrame{}, visibilityFrame{}, mapFrame{};
  std::array<Region, MaxTiledLevels> prior{}, last{}, current{};
  unsigned predicted{};
  std::uint64_t generation{}, sampleFrame{};
  std::array<unsigned, 2 + kMaximumSpriteMaskLayers> nextProbe{};
  std::vector<Tile> live;
  std::vector<Patch> patches;

  // Filtering a BC chain can touch two adjacent levels. Bound the normalized
  // UVs independently on each actual (possibly odd) extent, including borders.
  struct Footprint {
    std::array<std::optional<Tiles>, MaxTiledLevels> levels{};
    std::array<Region, MaxTiledLevels> previous{};
    unsigned count{};
    explicit Footprint(const SparseAtlas &atlas) {
      for (unsigned i = 0; i < atlas.tiledLevels; ++i)
        levels[i].emplace((std::max)(1U, atlas.source.width >> i),
                          (std::max)(1U, atlas.source.height >> i), atlas.pages);
    }
    unsigned Count() const { return count; }
    void Add(unsigned level, Region box) {
      if (previous[level] == box)
        return;
      auto &tiles = *levels[level];
      count -= tiles.Count();
      tiles.Add(box);
      count += tiles.Count();
      previous[level] = box;
    }
    std::vector<Patch> Missing(std::span<const Tile> live, unsigned capacity,
                               std::span<const unsigned> heat = {}) const {
      std::vector<Patch> result;
      std::size_t next = live.size(), victim{};
      std::array<unsigned, 256> victims{};
      unsigned available{};
      if (count + next > capacity) {
        for (unsigned i = 0; i < live.size(); ++i)
          if (!levels[live[i].level]->Contains(live[i].region))
            victims[available++] = i;
        if (!heat.empty())
          std::sort(victims.begin(), victims.begin() + available, [&](unsigned a, unsigned b) {
            return heat[a] != heat[b] ? heat[a] < heat[b] : a < b;
          });
      }
      for (unsigned level = 0; level < levels.size() && levels[level]; ++level) {
        const auto &tiles = *levels[level];
        for (const auto &entry : tiles.Missing({}, tiles.Count(), 256, true)) {
          if (std::ranges::find(live, Tile{entry.region, level}) != live.end())
            continue;
          if (next < capacity) {
            result.push_back({static_cast<unsigned>(++next), entry.region, {}, level, 0});
            continue;
          }
          // Never reuse a page needed later in this batch, even across mips.
          if (victim == available)
            throw std::logic_error("sparse atlas capacity invariant");
          const auto index = victims[victim++];
          const auto old = live[index];
          result.push_back({index + 1, entry.region, old.region, level, old.level});
        }
      }
      return result;
    }
  };
  std::uint64_t backingBytes{}, lastUpdate{};
  // Backend-specific offset of the base pages within the backing allocation.
  std::uint64_t pageOffset{}, pageBytes{};

  // The rasterizer interpolates within each triangle. Unioning the entire
  // command's bounding box would also load every tile between distant quads.
  enum class Role { Base, Emission, Mask, All };
  bool Collect(const TwoDLinearDrawData &draw, Footprint &wanted, Role role = Role::All,
               unsigned layerIndex = 0) const {
    const auto key = source.textureId;
    if (draw.lighting && draw.lighting->styles.size() != draw.world.commands.size())
      return false;
    std::size_t work = 1000000;
    // All three samplers clamp to edge. SampledTiles adds the filtering
    // border after this step, then snaps outward to the native tile grid.
    const auto texel = [](float value, unsigned size) {
      return (std::min)(static_cast<unsigned>(std::clamp(value, 0.f, 1.f) * size), size - 1);
    };
    const auto add = [&](float u0, float v0, float u1, float v1, bool fixedMip = false) {
      for (unsigned i = 0; i < (fixedMip ? 1U : tiledLevels); ++i) {
        const auto w = (std::max)(1U, source.width >> i), h = (std::max)(1U, source.height >> i);
        const auto x = texel((std::min)(u0, u1), w), y = texel((std::min)(v0, v1), h);
        const auto right = texel((std::max)(u0, u1), w), bottom = texel((std::max)(v0, v1), h);
        wanted.Add(i, {x, y, right - x + 1, bottom - y + 1});
      }
      return wanted.Count() <= limit;
    };
    for (const auto *data : {&draw.world, &draw.overlay}) {
      for (std::size_t command = 0; command < data->commands.size(); ++command) {
        const auto &cmd = data->commands[command];
        if (!cmd.elementCount)
          continue;
        if (cmd.spriteMask && (role == Role::All || role == Role::Mask)) {
          // All mask shaders explicitly sample level zero. sprite_mask.slang
          // clamps every transformed screen coordinate
          // into this layer, even for fragments outside the visible mask.
          const auto &mask = *cmd.spriteMask;
          for (unsigned i = 0; i < mask.count; ++i) {
            if (mask.textures[i] != key || (role == Role::Mask && i != layerIndex))
              continue;
            const auto &layer = mask.layers[i];
            const auto &r = layer.rectangle;
            const auto du = (std::min)(layer.u[3], (r[2] - r[0]) * .5F);
            const auto dv = (std::min)(layer.v[3], (r[3] - r[1]) * .5F);
            if (!add(r[0] + du, r[1] + dv, r[2] - du, r[3] - dv, true))
              return false;
          }
        }
        const auto *style =
            data == &draw.world && draw.lighting ? &draw.lighting->styles[command] : nullptr;
        const bool base = (role == Role::Base || role == Role::All) && cmd.textureId == key;
        const bool emission =
            (role == Role::All || role == Role::Emission) && style && style->emissionTexture == key;
        if (!base && !emission)
          continue;
        const auto include = [&](float u0, float v0, float u1, float v1) {
          const auto &bounds = cmd.sampleBounds;
          u0 = std::clamp(u0, bounds[0], bounds[2]);
          u1 = std::clamp(u1, bounds[0], bounds[2]);
          v0 = std::clamp(v0, bounds[1], bounds[3]);
          v1 = std::clamp(v1, bounds[1], bounds[3]);
          if (base && !add(u0, v0, u1, v1))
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

  void Observe(const Footprint &wanted) {
    current = {};
    for (unsigned i = 0; i < tiledLevels; ++i)
      if (wanted.levels[i]->Count() == 1)
        current[i] = wanted.levels[i]->Bounds();
  }
  void Remember() {
    prior = last;
    last = current;
  }
  // Speculation may use spare pages, but never grow a heap or displace a hot tile.
  void Predict(Footprint &wanted) {
    unsigned spare = pages.capacity - static_cast<unsigned>(live.size());
    for (unsigned j = 0; j < live.size(); ++j)
      if (!heat[j] && !wanted.levels[live[j].level]->Contains(live[j].region))
        ++spare;
    for (unsigned i = 0; i < tiledLevels && wanted.count < pages.capacity; ++i) {
      auto a = prior[i], b = last[i], c = current[i];
      if (a.Full() || b.Full() || c.Full())
        continue;
      auto dx = int(c.x) - int(b.x), dy = int(c.y) - int(b.y);
      if ((!dx && !dy) || std::abs(dx) > int(pages.width) || std::abs(dy) > int(pages.height) ||
          dx != int(b.x) - int(a.x) || dy != int(b.y) - int(a.y))
        continue;
      unsigned x = c.x + dx, y = c.y + dy, w = source.width >> i, h = source.height >> i;
      if (x >= w || y >= h)
        continue;
      Region box{x, y, (std::min)(pages.width, w - x), (std::min)(pages.height, h - y)};
      if (std::ranges::find(live, Tile{box, i}) != live.end())
        continue;
      if (!predicted) {
        auto required = wanted.Missing(live, pages.capacity, heat).size();
        if (required >= spare)
          return;
        spare -= static_cast<unsigned>(required);
      }
      wanted.levels[i]->Keep({&box, 1});
      ++wanted.count;
      ++predicted;
      if (!--spare)
        return;
    }
  }
  bool Begin(const TwoDLinearDrawData &draw, unsigned tileWidth, unsigned tileHeight,
             unsigned tail = 1) {
    if (!tileWidth || !tileHeight || tileWidth > 65536 || tileHeight > 65536 ||
        (source.blockBytes && (tileWidth % 4 || tileHeight % 4)))
      return false;
    unsigned total{};
    tiledLevels = 0;
    const auto levels = (std::min)({MaxTiledLevels, tail, source.ValidLevels()});
    while (tiledLevels < levels) {
      auto w = (std::max)(1U, source.width >> tiledLevels),
           h = (std::max)(1U, source.height >> tiledLevels);
      const auto tiles = ((w + tileWidth - 1) / tileWidth) * ((h + tileHeight - 1) / tileHeight);
      if (tiles < 4)
        break;
      total += tiles;
      ++tiledLevels;
    }
    if (!tiledLevels)
      return false;
    limit = (std::min)(256U, total - total / 4);
    pages = {tileWidth, tileHeight, limit};
    Footprint wanted(*this);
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
    Observe(wanted);
    requiredCapacity = wanted.Count();
    plannedCapacity = pages.capacity =
        exactFirst ? requiredCapacity : (std::min)(limit, (std::max)(4U, 2 * requiredCapacity));
    pixels.assign(source.pixels.begin(), source.pixels.end());
    source.pixels = pixels;
    live.reserve(pages.capacity);
    patches = wanted.Missing(live, pages.capacity);
    return true;
  }
  bool Plan(const TwoDLinearDrawData &draw, bool exact = false) {
    Footprint wanted(*this);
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
    Observe(wanted);
    predicted = 0;
    if (!exact && plannedCapacity == pages.capacity)
      Predict(wanted);
    patches = wanted.Missing(live, plannedCapacity, heat);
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
    next.tiledLevels = tiledLevels;
    Footprint wanted(next);
    if (Collect(draw, wanted) && wanted.Count() <= plannedCapacity) {
      next.Observe(wanted);
      next.last = last;
      next.live.reserve(plannedCapacity);
      next.patches = wanted.Missing({}, plannedCapacity);
      for (auto &patch : next.patches)
        patch.onDevice = std::ranges::find(live, Tile{patch.region, patch.level}) != live.end();
    }
    return next;
  }

  struct Copy {
    Region box;
    unsigned level{}, rows{}, rowBytes{}, pitch{};
    std::size_t offset{}, sourceOffset{};
    unsigned sourcePitch{};
    bool onDevice{};
  };
  // Only transfer changed tiles. Every level outside the tiled prefix is permanently
  // mapped and copied once, even when the hardware stores it outside a tail.
  template <class Visit>
  std::size_t Copies(unsigned placement, unsigned alignment, Visit visit) const {
    std::size_t bytes{};
    const auto block = source.blockBytes ? 4U : 1U;
    const auto unit = source.blockBytes ? source.blockBytes : 4U;
    const auto align = [](std::size_t n, unsigned multiple) {
      return (n + multiple - 1) / multiple * multiple;
    };
    const auto append = [&](unsigned level, Region box, std::size_t start, unsigned srcPitch,
                            bool onDevice) {
      const auto rows = (box.height + block - 1) / block,
                 row = ((box.width + block - 1) / block) * unit;
      const auto pitch = static_cast<unsigned>(align(row, alignment));
      if (!onDevice)
        bytes = align(bytes, placement);
      visit(Copy{box, level, rows, row, pitch, bytes,
                 start + std::size_t(box.y / block) * srcPitch + box.x / block * unit, srcPitch,
                 onDevice});
      if (!onDevice)
        bytes += std::size_t(pitch) * rows;
    };
    auto w = source.width, h = source.height;
    std::size_t offset{};
    const unsigned end = live.empty() ? source.ValidLevels() : tiledLevels;
    for (unsigned level = 0; level < end; ++level) {
      const auto srcPitch = (w + block - 1) / block * unit;
      if (level < tiledLevels) {
        for (const auto &patch : patches)
          if (patch.level == level)
            append(level, patch.region, offset, srcPitch, patch.onDevice);
      } else
        append(level, {0, 0, w, h}, offset, srcPitch, replacement);
      offset += AtlasLevelBytes(w, h, source.blockBytes);
      w = (std::max)(1U, w / 2);
      h = (std::max)(1U, h / 2);
    }
    return bytes;
  }
  void Write(void *buffer, unsigned placement, unsigned alignment) const {
    Copies(placement, alignment, [&](const Copy &item) {
      if (item.onDevice)
        return;
      for (unsigned row = 0; row < item.rows; ++row)
        std::memcpy(static_cast<std::byte *>(buffer) + item.offset + row * item.pitch,
                    source.pixels.data() + item.sourceOffset + row * item.sourcePitch,
                    item.rowBytes);
    });
  }
  void Commit(SparseAtlasDiagnostics &stats, std::uint64_t frame) {
    std::uint64_t reused{};
    const auto staged = Copies(1, 1, [&](const Copy &item) {
      if (item.onDevice)
        reused += std::uint64_t(item.rowBytes) * item.rows;
    });
    const auto bytes = staged + reused;
    stats.deviceCopyBytes += reused;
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
    stats.uploadedBytes += bytes;
    if (independentCopy) {
      ++stats.copyQueueBatches;
      stats.copyQueueBytes += bytes;
      independentCopy = false;
    }
    if (live.empty())
      generation = stats.creations + stats.replacements;
    Remember();
    stats.predictedTiles += predicted;
    stats.uploadedTiles += patches.size();
    for (const auto &patch : patches) {
      heat[patch.page - 1] = 0;
      boundFrame[patch.page - 1] = frame;
      if (patch.release.Full())
        live.push_back({patch.region, patch.level});
      else {
        live[patch.page - 1] = {patch.region, patch.level};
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
  // One bit per physical page. Capture no borrowed geometry or atlas pointers.
  // A visible draw can conservatively warm several tiles, including filter borders.
  struct Visibility {
    static constexpr unsigned Limit = 17; // 16 ordinary queries plus one filtered replay
    unsigned probeIndex{Limit}, probePage{};
    // One 4096-bit plane per dynamic mip, row-major in native tile units.
    static constexpr unsigned PlaneBits = 4096;
    using TileMap = std::array<std::uint32_t, PlaneBits / 32 * SparseAtlas::MaxTiledLevels>;
    bool mapRecorded{};
    struct Constants {
      std::array<float, 4> bounds, rectangle, extent, mapping, row;
      std::array<std::uint32_t, 4> grid{};
      bool FitsMap() const {
        return grid[2] && grid[3] &&
               ((grid[0] + grid[2] - 1) / grid[2]) * ((grid[1] + grid[3] - 1) / grid[3]) <=
                   PlaneBits;
      }
    };
    static_assert(sizeof(Constants) == 96);
    struct Source {
      std::uint64_t id{};
      SparseAtlas::Role role{};
      unsigned layer{};
    };
    struct Draw {
      std::uint64_t id{}, generation{}, frame{};
      std::bitset<256> pages{};
      SparseAtlas::Role role{};
      unsigned layer{};
      std::array<float, 4> emissionUv{};
    };
    // The surface admits up to 64 atlases. Repeated draws share a bitmap
    // per atlas generation and role. Mask layers OR into the mask bitmap.
    static constexpr unsigned MapLimit = 64 * 3;
    std::array<Draw, MapLimit> maps{};
    unsigned mapCount{}, replays{}, skipped{};
    bool storageFailed{};
    static constexpr std::size_t Bytes(bool profile) {
      return sizeof(TileMap) * (profile ? MapLimit : 1);
    }
    std::array<Draw, Limit> draws{};
    unsigned count{};
    bool submitted{};
  };

private:
  unsigned Sources(const UiDrawCommand &command, const TwoDLightingStyle *style,
                   std::array<Visibility::Source, 2 + kMaximumSpriteMaskLayers> &sources) const {
    using Role = SparseAtlas::Role;
    unsigned count{};
    const auto add = [&](std::uint64_t id, Role role, unsigned layer = 0) {
      if (atlases_.contains(id))
        sources[count++] = {id, role, layer};
    };
    add(command.textureId, Role::Base);
    if (style && style->emission[3] > 0)
      add(style->emissionTexture, Role::Emission);
    if (auto *mask = command.spriteMask.get(); mask && mask->interaction) {
      if (mask->count > kMaximumSpriteMaskLayers)
        return 0;
      for (unsigned i = 0; i < mask->count; ++i)
        add(mask->textures[i], Role::Mask, i);
    }
    return count;
  }
  bool Capture(Visibility::Draw &draw, Visibility::Source source, std::uint64_t frame,
               UiDrawData data, const UiDrawCommand &command,
               const TwoDLightingStyle *style) const {
    auto &atlas = atlases_.at(source.id);
    SparseAtlas::Footprint wanted(atlas);
    data.commands = {&command, 1};
    TwoDLighting lighting{};
    if (style)
      lighting.styles = {style, 1};
    if (!atlas.Collect({data, {}, {}, style ? &lighting : nullptr}, wanted, source.role,
                       source.layer) ||
        !wanted.Count())
      return false;
    draw = {source.id, atlas.generation, frame, {}, source.role, source.layer};
    if (style)
      draw.emissionUv = style->emissionUv;
    for (unsigned i = 0; i < atlas.live.size(); ++i) {
      const auto &tile = atlas.live[i];
      if (wanted.levels[tile.level]->Contains(tile.region))
        draw.pages.set(i);
    }
    if (draw.pages.none())
      return false;
    return true;
  }
  static std::optional<Visibility::Constants> Parameters(const SparseAtlas &a,
                                                         const Visibility::Draw &draw,
                                                         const UiDrawCommand &command, bool dx12) {
    using Role = SparseAtlas::Role;
    Visibility::Constants constants{};
    constants.bounds = command.sampleBounds;
    constants.grid = {a.source.width, a.source.height, a.pages.width, a.pages.height};
    bool nearest = a.source.nearest;
    if (draw.role == Role::Mask) {
      if (!command.spriteMask || draw.layer >= command.spriteMask->count ||
          command.spriteMask->textures[draw.layer] != draw.id)
        return {};
      const auto &layer = command.spriteMask->layers[draw.layer];
      const auto &r = layer.rectangle;
      const auto du = (std::min)(layer.u[3], (r[2] - r[0]) * .5F);
      const auto dv = (std::min)(layer.v[3], (r[3] - r[1]) * .5F);
      constants.bounds = {r[0] + du, r[1] + dv, r[2] - du, r[3] - dv};
      constants.mapping = layer.u;
      constants.row = layer.v;
      if (dx12)
        nearest = (static_cast<unsigned>(layer.parameters[2]) & 4U) != 0;
    } else if (draw.role == Role::Emission) {
      constants.mapping = draw.emissionUv;
      if (dx12)
        nearest = false; // s1 is always linear on the D3D12 world path.
    } else if (command.textureId != draw.id)
      return {};
    constants.row[3] = static_cast<float>(draw.role);
    constants.extent[3] = float(nearest);
    return constants;
  }

public:
  template <class Record>
  void MapDraw(Visibility &batch, std::uint64_t frame, const UiDrawData &data,
               const UiDrawCommand &command, const TwoDLightingStyle *style, bool dx12,
               Record record) {
    if (atlases_.empty())
      return;
    std::array<Visibility::Source, 2 + kMaximumSpriteMaskLayers> sources{};
    const auto count = Sources(command, style, sources);
    for (unsigned k = 0; k < count; ++k) {
      Visibility::Draw draw{};
      if (batch.storageFailed || !Capture(draw, sources[k], frame, data, command, style)) {
        ++batch.skipped;
        continue;
      }
      auto constants = Parameters(atlases_.at(draw.id), draw, command, dx12);
      unsigned index{};
      while (index < batch.mapCount) {
        const auto &old = batch.maps[index];
        if (old.id == draw.id && old.generation == draw.generation && old.role == draw.role)
          break;
        ++index;
      }
      if (index == Visibility::MapLimit || !constants || !constants->FitsMap() ||
          !record(index, draw.id, *constants)) {
        ++batch.skipped;
        continue;
      }
      if (index == batch.mapCount)
        batch.maps[batch.mapCount++] = draw;
      else
        batch.maps[index].pages |= draw.pages;
      ++batch.replays;
    }
  }
  bool Track(Visibility &batch, std::uint64_t frame, UiDrawData data, const UiDrawCommand &command,
             const TwoDLightingStyle *style = nullptr) {
    if (batch.count >= Visibility::Limit - (batch.probeIndex == Visibility::Limit ? 1U : 0U) ||
        atlases_.empty())
      return false;
    std::array<Visibility::Source, 2 + kMaximumSpriteMaskLayers> sources{};
    const auto count = Sources(command, style, sources);
    if (!count)
      return false;
    // Change roles after a complete sweep, so two draws with two sources
    // each cannot permanently alias the same draw/role pairing.
    if (frame != probeFrame_) {
      if (++probeTarget_ >= probeDraws_) {
        probeTarget_ = 0;
        if (probeDraws_)
          ++probeRound_;
      }
      probeFrame_ = frame;
    }
    const auto source = sources[probeRound_ % count];
    if (!Capture(batch.draws[batch.count], source, frame, data, command, style))
      return false;
    ++batch.count;
    probeDraws_ = batch.count - (batch.probeIndex != Visibility::Limit);
    return true;
  }
  // Rotate through the prior frame's draws and each atlas's physical pages.
  // The extra query immediately follows its source. The submitted draw and
  // the probe share the same vertex data, bounds, sampler and scissor.
  std::optional<Visibility::Constants> Probe(Visibility &batch, const UiDrawCommand &command,
                                             bool dx12 = false) {
    if (!batch.count || batch.count >= Visibility::Limit || batch.probeIndex != Visibility::Limit)
      return {};
    const auto &draw = batch.draws[batch.count - 1];
    if (batch.count - 1 != probeTarget_)
      return {};
    auto it = atlases_.find(draw.id);
    if (it == atlases_.end() || it->second.generation != draw.generation)
      return {};
    auto &a = it->second;
    using Role = SparseAtlas::Role;
    auto &cursor =
        a.nextProbe[draw.role == Role::Mask ? 2 + draw.layer : static_cast<unsigned>(draw.role)];
    auto parameters = Parameters(a, draw, command, dx12);
    if (!parameters)
      return {};
    auto &constants = *parameters;
    for (unsigned k = 0; k < a.live.size(); ++k) {
      const auto i = static_cast<unsigned>((cursor + k) % a.live.size());
      if (!draw.pages[i])
        continue;
      auto [box, level] = a.live[i];
      batch.probePage = i;
      batch.probeIndex = batch.count++;
      cursor = i + 1;
      constants.rectangle = {float(box.x), float(box.y), float(box.x + box.width),
                             float(box.y + box.height)};
      constants.extent = {float(a.source.width >> level), float(a.source.height >> level),
                          float(level), constants.extent[3]};
      return constants;
    }
    return {};
  }
  void ApplyVisibility(const Visibility &batch, std::span<const std::uint64_t> values,
                       const Visibility::TileMap *map = nullptr) {
    if (!batch.submitted || values.size() != batch.count || batch.count > Visibility::Limit)
      return;
    for (unsigned j = 0; j < batch.count; ++j) {
      if (j == batch.probeIndex)
        continue;
      const auto &draw = batch.draws[j];
      const bool selected = j + 1 == batch.probeIndex && batch.probeIndex < batch.count;
      std::optional<bool> single;
      if (selected && !batch.mapRecorded)
        single = values[batch.probeIndex] != 0;
      ApplyDraw(draw, values[j] != 0, batch.probePage, single,
                selected && batch.mapRecorded ? map : nullptr, false);
    }
  }
  void ApplyFrameMaps(const Visibility &batch, const void *bytes, std::size_t size) {
    if (!batch.submitted || batch.mapCount > Visibility::MapLimit ||
        (!batch.skipped && !batch.replays))
      return;
    ++stats_.feedbackFrames;
    stats_.feedbackReplays += batch.replays;
    stats_.feedbackSkips += batch.skipped;
    bool complete = !batch.skipped && batch.mapCount && bytes &&
                    size >= batch.mapCount * sizeof(Visibility::TileMap);
    if (bytes && size >= batch.mapCount * sizeof(Visibility::TileMap)) {
      for (unsigned i = 0; i < batch.mapCount; ++i) {
        Visibility::TileMap bits{};
        std::memcpy(bits.data(), static_cast<const std::byte *>(bytes) + i * sizeof(bits),
                    sizeof(bits));
        if (!ApplyDraw(batch.maps[i], false, 0, {}, &bits, true, batch.skipped != 0))
          complete = false;
      }
    }
    stats_.completeFeedbackFrames += complete;
  }

private:
  bool ApplyDraw(const Visibility::Draw &draw, bool visible, unsigned page,
                 std::optional<bool> single, const Visibility::TileMap *map, bool full,
                 bool preserveVisibility = false) {
    const bool mapped = map != nullptr;
    auto it = atlases_.find(draw.id);
    if (it == atlases_.end() || it->second.generation != draw.generation)
      return false;
    auto &a = it->second;
    unsigned applied{};
    for (unsigned i = 0; i < a.live.size(); ++i) {
      if (!draw.pages[i] || draw.frame < a.boundFrame[i] || draw.frame < a.visibilityFrame[i])
        continue;
      if (draw.frame > a.visibilityFrame[i] ||
          (full && !preserveVisibility && draw.frame > a.mapFrame[i]))
        a.heat[i] = 0;
      a.visibilityFrame[i] = draw.frame;
      if (full)
        a.mapFrame[i] = draw.frame;
      if (mapped || (single && i == page)) {
        bool hit = single.value_or(false);
        if (mapped) {
          const auto &[region, level] = a.live[i];
          const unsigned columns = ((a.source.width >> level) + a.pages.width - 1) / a.pages.width;
          const auto bit = level * Visibility::PlaneBits + region.y / a.pages.height * columns +
                           region.x / a.pages.width;
          if (bit >= map->size() * 32)
            continue;
          hit = ((*map)[bit / 32] & (1U << (bit % 32))) != 0;
          ++stats_.mapTiles;
        }
        ++stats_.tileProbes;
        ++stats_.probesBySource[static_cast<unsigned>(draw.role)];
        stats_.tileProbeHits += hit;
        ++stats_.probesByMip[a.live[i].level];
        stats_.hitsByMip[a.live[i].level] += hit;
        a.heat[i] |= static_cast<unsigned>(hit);
      } else
        a.heat[i] |= static_cast<unsigned>(visible);
      ++applied;
    }
    if (applied) {
      if (!full) {
        ++stats_.visibilitySamples;
        stats_.visibleDraws += visible;
      }
      stats_.tileMaps += mapped;
      stats_.frameMaps += full;
    }

    return applied && applied == draw.pages.count();
  }

public:
  struct Feedback {
    std::uint64_t id{}, generation{}, frame{};
    unsigned level{}, columns{}, rows{};
  };

private:
  std::uint64_t cursor_{}, probeFrame_{};
  unsigned probeTarget_{}, probeDraws_{}, probeRound_{};
  unsigned mipCursor_{};

public:
  Feedback NextFeedback(std::uint64_t frame) {
    if (atlases_.empty())
      return {};
    auto it = atlases_.upper_bound(cursor_);
    if (it == atlases_.end()) {
      it = atlases_.begin();
      ++mipCursor_;
    }
    cursor_ = it->first;
    auto &a = it->second;
    unsigned i = mipCursor_ % a.tiledLevels;
    return {cursor_,
            a.generation,
            frame,
            i,
            ((a.source.width >> i) + a.pages.width - 1) / a.pages.width,
            ((a.source.height >> i) + a.pages.height - 1) / a.pages.height};
  }
  void ApplyFeedback(Feedback tag, std::span<const unsigned> counters) {
    auto it = atlases_.find(tag.id);
    if (it == atlases_.end())
      return;
    auto &a = it->second;
    if (tag.generation != a.generation || tag.frame <= a.sampleFrame ||
        tag.level >= a.tiledLevels ||
        tag.columns != ((a.source.width >> tag.level) + a.pages.width - 1) / a.pages.width ||
        tag.rows != ((a.source.height >> tag.level) + a.pages.height - 1) / a.pages.height ||
        counters.size() != std::size_t(tag.columns) * tag.rows)
      return;
    ++stats_.feedbackSamples;
    a.sampleFrame = tag.frame;
    for (unsigned i = 0; i < a.live.size(); ++i) {
      auto tile = a.live[i];
      if (tile.level != tag.level || tag.frame < a.boundFrame[i])
        continue;
      a.visibilityFrame[i] = tag.frame;
      a.heat[i] =
          counters[tile.region.y / a.pages.height * tag.columns + tile.region.x / a.pages.width];
      stats_.feedbackHotTiles += a.heat[i] != 0;
    }
  }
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
      if (atlas.tiledLevels > 1) {
        ++result.multiLevelAtlases;
        for (const auto &tile : atlas.live)
          result.secondaryTiles += tile.level != 0;
      }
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
      // A draw leaving the sampled set should not protect its pages indefinitely.
      for (unsigned i = 0; i < atlas.live.size(); ++i)
        if (frame > atlas.visibilityFrame[i] && frame - atlas.visibilityFrame[i] > 8)
          atlas.heat[i] = 0;
      if (atlas.Plan(draw)) {
        if (atlas.patches.empty()) {
          atlas.Remember();
          continue;
        }
        // Never submit overlapping sparse binds for a retried recording.
        if (atlas.lastUpdate != frame) {
          bool submitted = patch(atlas);
          if (!submitted && atlas.predicted && atlas.Plan(draw, true)) {
            if (atlas.patches.empty()) {
              atlas.Remember();
              continue;
            }
            submitted = patch(atlas);
          }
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
