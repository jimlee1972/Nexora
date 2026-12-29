#pragma once
#include <array>
#include <cstdint>
#include <limits>

namespace nexora::rhi::detail {
// Sparse binding does not require graphics/compute and does not access texels.
// Reuse queue zero from an active family before requesting an extra family.
constexpr std::uint32_t SparseBindingFamily(const auto &families,
                                            std::array<std::uint32_t, 3> active,
                                            std::uint32_t sparseBit) noexcept {
  const auto supported = [&](std::uint32_t i) {
    return i < families.size() && families[i].queueCount && (families[i].queueFlags & sparseBit);
  };
  for (auto i : active)
    if (supported(i))
      return i;
  for (std::uint32_t i = 0; i < families.size(); ++i)
    if (supported(i))
      return i;
  return (std::numeric_limits<std::uint32_t>::max)();
}

// Vulkan expresses minImageTransferGranularity in texel blocks. A zero grid
// admits whole subresources only. An aligned copy may end at a partial edge.
struct VulkanTransferGrid {
  std::uint32_t width{}, height{};
  [[nodiscard]] constexpr bool Allows(std::uint32_t levelWidth, std::uint32_t levelHeight,
                                      std::uint32_t x, std::uint32_t y, std::uint32_t w,
                                      std::uint32_t h, bool compressed) const noexcept {
    if (!w || !h || x > levelWidth || y > levelHeight || w > levelWidth - x || h > levelHeight - y)
      return false;
    if (w == levelWidth && h == levelHeight)
      return true;
    if (!width || !height)
      return false;
    const std::uint64_t block = compressed ? 4 : 1;
    const auto gx = block * width, gy = block * height;
    return x % gx == 0 && y % gy == 0 && (w % gx == 0 || w == levelWidth - x) &&
           (h % gy == 0 || h == levelHeight - y);
  }
};
} // namespace nexora::rhi::detail
