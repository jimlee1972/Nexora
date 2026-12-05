#pragma once
#include "Nexora/GpuSkinning/Skinning.h"
#include <algorithm>
#include <bit>
#include <cmath>
namespace nexora::gpu_skinning::detail {
inline bool PackVertices(std::span<const SkinVertex> vertices, std::size_t count,
                         std::span<std::uint32_t> words, std::size_t offset) {
  if (vertices.empty() || vertices.size() > rhi::skinning::MaximumVertices || !count ||
      count > rhi::skinning::MaximumJoints || offset > words.size() ||
      vertices.size() > (words.size() - offset) / NEXORA_SKIN_VERTEX_WORDS)
    return false;
  auto scalar = [](float v) { return std::isfinite(v) && std::abs(v) <= 1e6F; };
  auto put = [&](std::size_t at, float value) {
    words[at] = std::bit_cast<std::uint32_t>(value == 0 ? 0.F : value);
  };
  for (std::size_t vertex = 0; vertex < vertices.size(); ++vertex) {
    const auto &v = vertices[vertex];
    if (!std::ranges::all_of(v.position, scalar) || !std::ranges::all_of(v.normal, scalar))
      return false;
    const double length = std::hypot(double(v.normal[0]), double(v.normal[1]), double(v.normal[2]));
    if (length <= 1e-10)
      return false;
    double sum = 0;
    for (unsigned n = 0; n < 4; ++n) {
      if (!std::isfinite(v.weights[n]) || v.weights[n] < 0 || v.weights[n] > 1 ||
          (v.weights[n] > 0 && v.joints[n] >= count))
        return false;
      sum += v.weights[n];
    }
    if (std::abs(sum - 1) > 1e-4)
      return false;
    const auto at = offset + vertex * NEXORA_SKIN_VERTEX_WORDS;
    for (unsigned n = 0; n < 3; ++n) {
      put(at + n, v.position[n]);
      put(at + 3 + n, float(v.normal[n] / length));
    }
    for (unsigned n = 0; n < 4; ++n) {
      words[at + 6 + n] = v.weights[n] == 0 ? 0 : v.joints[n];
      put(at + 10 + n, float(v.weights[n] / sum));
    }
  }
  return true;
}
} // namespace nexora::gpu_skinning::detail
