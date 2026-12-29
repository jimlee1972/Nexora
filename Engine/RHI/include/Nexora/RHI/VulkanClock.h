#pragma once
#include <cstring>

namespace nexora::rhi::detail {
// Vulkan guarantees that device timestamp queries from different submissions
// share a time domain only when a calibrated timestamps extension is enabled.
// Match the strings as well on SDKs predating the KHR spelling.
inline const char *VulkanClockExtension(const auto &extensions) noexcept {
  constexpr const char *khr = "VK_KHR_calibrated_timestamps";
  constexpr const char *ext = "VK_EXT_calibrated_timestamps";
  bool available = false;
  for (const auto &extension : extensions) {
    if (std::strcmp(extension.extensionName, khr) == 0)
      return khr;
    available |= std::strcmp(extension.extensionName, ext) == 0;
  }
  return available ? ext : nullptr;
}
} // namespace nexora::rhi::detail
