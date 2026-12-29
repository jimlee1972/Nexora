#pragma once
#include "Nexora/Core/Memory.h"
#include "Nexora/Presentation/Surface.h"
#include <unordered_map>

namespace nexora::player {
// StaticView uses disjoint meshes, with repeated instance batches referring to
// the same index range. Preserve each batch and never weld across mesh boundaries.
class PlayerMeshLod final {
  using Vertex = Nexora::Presentation::SceneVertex;
  using Batch = Nexora::Presentation::SceneMeshBatch;
  using Draw = Nexora::Presentation::SceneDrawData;
  std::vector<Vertex> source_, vertices_;
  std::vector<std::uint16_t> original_, indices_;
  std::vector<Batch> batches_;
  std::map<std::pair<unsigned, unsigned>, std::pair<unsigned, unsigned>> ranges_;

  unsigned level_{};
  bool Build(const Draw &draw, unsigned level) {
    const unsigned cellsPerAxis = level == 2 ? 12 : 24;
    vertices_.clear();
    indices_.clear();
    ranges_.clear();
    std::pmr::vector<int> remap(draw.vertices.size(), -1, core::ThreadScratch());
    for (const auto &batch : draw.batches) {
      const auto key = std::pair{batch.firstIndex, batch.indexCount};
      if (ranges_.contains(key))
        continue;
      const auto input = draw.indices.subspan(batch.firstIndex, batch.indexCount);
      auto [lo, hi] = std::minmax_element(input.begin(), input.end());
      if (*hi >= draw.vertices.size())
        return false;
      auto src = draw.vertices.subspan(*lo, *hi - *lo + 1);
      if (vertices_.size() + src.size() > 65535 || indices_.size() + input.size() > 1048576)
        return false;
      const auto base = vertices_.size(), first = indices_.size();
      if (src.size() >= 128) {
        std::array<float, 3> lower{}, upper{};
        std::copy_n(src.front().position, 3, lower.begin());
        upper = lower;
        for (auto &v : src)
          for (int axis = 0; axis < 3; ++axis) {
            if (!std::isfinite(v.position[axis]))
              return false;
            lower[axis] = (std::min)(lower[axis], v.position[axis]);
            upper[axis] = (std::max)(upper[axis], v.position[axis]);
          }
        std::pmr::unordered_map<unsigned, unsigned> cells{core::ThreadScratch()};
        for (std::size_t i = 0; i < src.size(); ++i) {
          const auto &v = src[i];
          unsigned cell = 0;
          for (int axis = 0; axis < 3; ++axis) {
            const double span = double(upper[axis]) - lower[axis];
            const auto grid =
                span
                    ? unsigned((cellsPerAxis - 1) * (double(v.position[axis]) - lower[axis]) / span)
                    : 0U;
            cell = cell * cellsPerAxis + grid;
          }
          auto [entry, added] = cells.try_emplace(cell, vertices_.size());
          const auto compatible = [&] {
            const auto &other = vertices_[entry->second];
            double dot{}, a{}, b{};
            for (int k = 0; k < 3; ++k) {
              dot += double(v.normal[k]) * other.normal[k];
              a += double(v.normal[k]) * v.normal[k];
              b += double(other.normal[k]) * other.normal[k];
            }
            return dot > 0.95 * std::sqrt(a * b) && v.tangent[3] == other.tangent[3] &&
                   std::abs(v.uv[0] - other.uv[0]) < 0.1F && std::abs(v.uv[1] - other.uv[1]) < 0.1F;
          };
          if (added || !compatible()) {
            remap[*lo + i] = static_cast<int>(vertices_.size());
            vertices_.push_back(v);
          } else
            remap[*lo + i] = static_cast<int>(entry->second);
        }
        for (std::size_t i = 0; i < input.size(); i += 3) {
          const auto a = remap[input[i]], b = remap[input[i + 1]], c = remap[input[i + 2]];
          if (a != b && a != c && b != c) {
            indices_.push_back(static_cast<std::uint16_t>(a));
            indices_.push_back(static_cast<std::uint16_t>(b));
            indices_.push_back(static_cast<std::uint16_t>(c));
          }
        }
      }
      // Thin or sparse meshes may collapse. Keep their original topology.
      if (indices_.size() - first < input.size() / 8 || indices_.size() == first) {
        vertices_.resize(base);
        indices_.resize(first);
        vertices_.insert(vertices_.end(), src.begin(), src.end());
        for (auto index : input)
          indices_.push_back(static_cast<std::uint16_t>(base + index - *lo));
      }
      ranges_[key] = {static_cast<unsigned>(first), static_cast<unsigned>(indices_.size() - first)};
    }
    return vertices_.size() < draw.vertices.size() && indices_.size() <= draw.indices.size();
  }

public:
  Draw Select(const Draw &draw, unsigned level) {
    if (!level || draw.batches.empty() || draw.vertices.size() > 65535 ||
        draw.indices.size() > 1048576 ||
        !Nexora::Presentation::ValidateSceneMeshBatches(draw.batches, draw.indices.size(),
                                                        draw.instances.size()))
      return draw;
    const bool same =
        level_ == level && source_.size() == draw.vertices.size() && !source_.empty() &&
        std::memcmp(source_.data(), draw.vertices.data(), draw.vertices.size_bytes()) == 0 &&
        std::ranges::equal(original_, draw.indices) &&
        std::ranges::all_of(draw.batches, [&](const Batch &batch) {
          return ranges_.contains({batch.firstIndex, batch.indexCount});
        });
    if (!same) {
      source_.clear();
      if (!Build(draw, level))
        return draw;
      level_ = level;
      original_.assign(draw.indices.begin(), draw.indices.end());
      source_.assign(draw.vertices.begin(), draw.vertices.end());
    }
    batches_.assign(draw.batches.begin(), draw.batches.end());
    for (auto &batch : batches_) {
      const auto range = ranges_.at({batch.firstIndex, batch.indexCount});
      batch.firstIndex = range.first;
      batch.indexCount = range.second;
    }
    auto result = draw;
    result.vertices = vertices_;
    result.indices = indices_;
    result.batches = batches_;
    return result;
  }
};
} // namespace nexora::player
