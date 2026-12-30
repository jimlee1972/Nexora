#pragma once
#include "Nexora/Presentation/Surface.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <string_view>
#include <vector>
#include <vulkan/vulkan.h>

namespace Nexora::Presentation::detail {
// Never replay a presentation submission for profiling. A missing counter or
// a busy profiling lock leaves ordinary pipeline statistics independently usable.
class VulkanPerformance {
  struct Metric {
    VkPerformanceCounterStorageKHR storage{};
    bool occupancy{};
  };
  std::array<Metric, 2> metrics_{};
  std::array<std::uint32_t, 2> indices_{};
  std::uint32_t count_{}, family_{};
  PFN_vkResetQueryPoolEXT reset_{};
  PFN_vkReleaseProfilingLockKHR release_{};
  VkQueryPoolPerformanceCreateInfoKHR Info() const noexcept {
    VkQueryPoolPerformanceCreateInfoKHR info{};
    info.sType = VK_STRUCTURE_TYPE_QUERY_POOL_PERFORMANCE_CREATE_INFO_KHR;
    info.queueFamilyIndex = family_;
    info.counterIndexCount = count_;
    info.pCounterIndices = indices_.data();
    return info;
  }

public:
  static std::optional<bool> Match(std::string_view name, VkPerformanceCounterUnitKHR unit) {
    if (unit == VK_PERFORMANCE_COUNTER_UNIT_PERCENTAGE_KHR &&
        (name == "Shader Occupancy" || name == "Wavefront Occupancy" ||
         name == "Achieved Occupancy" ||
         name == "sm__warps_active.avg.pct_of_peak_sustained_active"))
      return true;
    if (unit == VK_PERFORMANCE_COUNTER_UNIT_BYTES_PER_SECOND_KHR &&
        (name == "DRAM Bandwidth" || name == "External Memory Bandwidth" ||
         name == "Memory Bandwidth" || name == "dram__bytes.sum.per_second"))
      return false;
    return {};
  }
  bool Select(VkInstance instance, VkPhysicalDevice physical, std::uint32_t family) {
    auto enumerate =
        reinterpret_cast<PFN_vkEnumeratePhysicalDeviceQueueFamilyPerformanceQueryCountersKHR>(
            vkGetInstanceProcAddr(
                instance, "vkEnumeratePhysicalDeviceQueueFamilyPerformanceQueryCountersKHR"));
    auto passes = reinterpret_cast<PFN_vkGetPhysicalDeviceQueueFamilyPerformanceQueryPassesKHR>(
        vkGetInstanceProcAddr(instance, "vkGetPhysicalDeviceQueueFamilyPerformanceQueryPassesKHR"));
    if (!enumerate || !passes)
      return false;
    std::uint32_t n{};
    if (enumerate(physical, family, &n, nullptr, nullptr) != VK_SUCCESS || !n || n > 8192)
      return false;
    std::vector<VkPerformanceCounterKHR> counters(n);
    std::vector<VkPerformanceCounterDescriptionKHR> descriptions(n);
    for (auto &c : counters)
      c.sType = VK_STRUCTURE_TYPE_PERFORMANCE_COUNTER_KHR;
    for (auto &d : descriptions)
      d.sType = VK_STRUCTURE_TYPE_PERFORMANCE_COUNTER_DESCRIPTION_KHR;
    if (enumerate(physical, family, &n, counters.data(), descriptions.data()) != VK_SUCCESS)
      return false;
    family_ = family;
    count_ = 0;
    for (bool occupancy : {true, false}) {
      for (std::uint32_t i = 0; i < n; ++i) {
        auto &c = counters[i];
        if (c.scope == VK_PERFORMANCE_COUNTER_SCOPE_RENDER_PASS_KHR ||
            Match(descriptions[i].name, c.unit) != occupancy)
          continue;
        indices_[count_] = i;
        metrics_[count_++] = {c.storage, occupancy};
        auto info = Info();
        std::uint32_t needed{};
        passes(physical, &info, &needed);
        if (needed == 1)
          break;
        --count_;
      }
    }
    return count_ != 0;
  }
  void Acquire(VkDevice device) {
    auto acquire = reinterpret_cast<PFN_vkAcquireProfilingLockKHR>(
        vkGetDeviceProcAddr(device, "vkAcquireProfilingLockKHR"));
    auto release = reinterpret_cast<PFN_vkReleaseProfilingLockKHR>(
        vkGetDeviceProcAddr(device, "vkReleaseProfilingLockKHR"));
    reset_ = reinterpret_cast<PFN_vkResetQueryPoolEXT>(
        vkGetDeviceProcAddr(device, "vkResetQueryPoolEXT"));
    VkAcquireProfilingLockInfoKHR lock{};
    lock.sType = VK_STRUCTURE_TYPE_ACQUIRE_PROFILING_LOCK_INFO_KHR;
    if (acquire && release && reset_ && acquire(device, &lock) == VK_SUCCESS)
      release_ = release;
  }
  void Release(VkDevice device) {
    if (release_)
      release_(device);
    release_ = nullptr;
  }
  VkQueryPool Create(VkDevice device) const {
    if (!release_)
      return VK_NULL_HANDLE;
    auto info = Info();
    VkQueryPoolCreateInfo create{};
    create.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
    create.pNext = &info;
    create.queryType = VK_QUERY_TYPE_PERFORMANCE_QUERY_KHR;
    create.queryCount = 1;
    VkQueryPool pool{};
    if (vkCreateQueryPool(device, &create, nullptr, &pool) != VK_SUCCESS)
      return VK_NULL_HANDLE;
    return pool;
  }
  void Reset(VkDevice device, VkQueryPool pool) const { reset_(device, pool, 0, 1); }
  static double Value(VkPerformanceCounterStorageKHR type, VkPerformanceCounterResultKHR value) {
    switch (type) {
    case VK_PERFORMANCE_COUNTER_STORAGE_INT32_KHR:
      return value.int32;
    case VK_PERFORMANCE_COUNTER_STORAGE_UINT32_KHR:
      return value.uint32;
    case VK_PERFORMANCE_COUNTER_STORAGE_INT64_KHR:
      return static_cast<double>(value.int64);
    case VK_PERFORMANCE_COUNTER_STORAGE_UINT64_KHR:
      return static_cast<double>(value.uint64);
    case VK_PERFORMANCE_COUNTER_STORAGE_FLOAT32_KHR:
      return value.float32;
    case VK_PERFORMANCE_COUNTER_STORAGE_FLOAT64_KHR:
      return value.float64;
    default:
      return -1;
    }
  }
  void Read(VkDevice device, VkQueryPool pool, SurfaceGpuTiming &timing) const noexcept {
    std::array<VkPerformanceCounterResultKHR, 2> results{};
    if (vkGetQueryPoolResults(device, pool, 0, 1, sizeof(results), results.data(), sizeof(results),
                              0) != VK_SUCCESS)
      return;
    for (unsigned i = 0; i < count_; ++i) {
      const double value = Value(metrics_[i].storage, results[i]);
      if (!std::isfinite(value) || value < 0)
        continue;
      if (metrics_[i].occupancy) {
        if (value <= 100)
          timing.shaderOccupancyPercent = value;
      } else
        timing.memoryBandwidthGBps = value / 1e9;
    }
  }
};
} // namespace Nexora::Presentation::detail
