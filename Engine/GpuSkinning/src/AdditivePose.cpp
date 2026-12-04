#include "Nexora/GpuSkinning/AdditivePose.h"
#include <algorithm>
#include <bit>
#include <cmath>
namespace nexora::gpu_skinning {
std::optional<PackedAdditivePose> PackAdditivePose(std::uint64_t skeleton,
                                                   std::span<const animation::JointPose> reference,
                                                   std::span<const float> mask, float factor) {
  auto weight = [](float v) { return std::isfinite(v) && v >= 0 && v <= 1; };
  if (!skeleton || reference.empty() || reference.size() > rhi::pose_sampling::MaximumJoints ||
      (!mask.empty() && mask.size() != reference.size()) || !weight(factor) ||
      !std::ranges::all_of(mask, weight))
    return std::nullopt;
  PackedAdditivePose result;
  result.words_.resize(NEXORA_POSE_ADDITIVE_INPUT_WORDS);
  result.skeleton_ = skeleton;
  result.joints_ = std::uint32_t(reference.size());
  result.factor_ = factor == 0 ? 0.F : factor;
  const std::array<std::uint32_t, 8> header{NEXORA_POSE_ADDITIVE_MAGIC,
                                            NEXORA_POSE_ADDITIVE_ABI_VERSION,
                                            result.joints_,
                                            NEXORA_POSE_ADDITIVE_INPUT_WORDS,
                                            rhi::pose_sampling::OutputWords,
                                            std::bit_cast<std::uint32_t>(result.factor_),
                                            0,
                                            0};
  std::ranges::copy(header, result.words_.begin());
  for (std::size_t j = 0; j < reference.size(); ++j) {
    const auto &p = reference[j];
    const auto q = p.rotation;
    const double norm =
        std::hypot(std::hypot(double(q.x), double(q.y)), std::hypot(double(q.z), double(q.w)));
    if (!std::isfinite(norm) || norm <= 1e-12)
      return std::nullopt;
    std::array<double, 4> rotation{q.x / norm, q.y / norm, q.z / norm, q.w / norm};
    for (unsigned c : {3U, 2U, 1U, 0U})
      if (rotation[c] != 0) {
        if (rotation[c] < 0)
          for (auto &v : rotation)
            v = -v;
        break;
      }
    const std::array<float, 11> values{mask.empty() ? 1.F : mask[j],
                                       p.translation.x,
                                       p.translation.y,
                                       p.translation.z,
                                       float(rotation[0]),
                                       float(rotation[1]),
                                       float(rotation[2]),
                                       float(rotation[3]),
                                       p.scale.x,
                                       p.scale.y,
                                       p.scale.z};
    for (unsigned c = 0; c < values.size(); ++c) {
      const float v = values[c];
      if (!std::isfinite(v) || (c >= 1 && c <= 3 && std::abs(v) > 1e6F) ||
          (c >= 8 && (v < 1e-6F || v > 1e6F)))
        return std::nullopt;
      result.words_[8 + j * 11 + c] = std::bit_cast<std::uint32_t>(v == 0 ? 0.F : v);
    }
  }
  return result;
}
} // namespace nexora::gpu_skinning
