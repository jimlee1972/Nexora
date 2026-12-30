#pragma once

#include "Nexora/Presentation/Surface.h"
#include <array>
#include <bit>
#include <chrono>
#include <dxgi1_6.h>
#include <wrl/client.h>
#ifdef NEXORA_HAS_INTEL_IGCL
#include <igcl_api.h>
#endif
#ifdef NEXORA_HAS_NVIDIA_GPM
#include <nvml.h>
#endif

namespace Nexora::Presentation::detail {
class DeviceCounterLibrary {
protected:
  using Clock = std::chrono::steady_clock;
  Clock::time_point previous_{};
  std::optional<SurfaceDeviceCounters> latest_;
  HMODULE library_{};
  DeviceCounterLibrary() = default;
  DeviceCounterLibrary(const DeviceCounterLibrary &) = delete;
  DeviceCounterLibrary &operator=(const DeviceCounterLibrary &) = delete;
  template <class T> bool Load(T &target, const char *name) {
    target = std::bit_cast<T>(GetProcAddress(library_, name));
    return target != nullptr;
  }
  void Unload() {
    FreeLibrary(library_);
    library_ = nullptr;
  }
};

#ifdef NEXORA_HAS_INTEL_IGCL
class IntelDeviceCounters final : private DeviceCounterLibrary {
  ctl_api_handle_t api_{};
  ctl_mem_handle_t memory_{};
  ctl_pfnClose_t close_{};
  ctl_pfnMemoryGetBandwidth_t bandwidth_{};
  ctl_mem_bandwidth_t baseline_{};

  bool Snapshot(ctl_mem_bandwidth_t &sample) {
    sample.Size = sizeof(sample);
    sample.Version = 1;
    return bandwidth_(memory_, &sample) == CTL_RESULT_SUCCESS && sample.Version >= 1;
  }

  bool Initialize(LUID adapter) {
    ctl_pfnInit_t init{};
    ctl_pfnEnumerateDevices_t devices{};
    ctl_pfnGetDeviceProperties_t properties{};
    ctl_pfnEnumMemoryModules_t modules{};
    ctl_pfnMemoryGetProperties_t memoryProperties{};
    if (!Load(init, "ctlInit") || !Load(close_, "ctlClose") ||
        !Load(devices, "ctlEnumerateDevices") || !Load(properties, "ctlGetDeviceProperties") ||
        !Load(modules, "ctlEnumMemoryModules") ||
        !Load(memoryProperties, "ctlMemoryGetProperties") ||
        !Load(bandwidth_, "ctlMemoryGetBandwidth"))
      return false;
    ctl_init_args_t args{};
    args.Size = sizeof(args);
    args.AppVersion = CTL_IMPL_VERSION;
    args.flags = CTL_INIT_FLAG_USE_LEVEL_ZERO;
    if (init(&args, &api_) != CTL_RESULT_SUCCESS)
      return false;
    std::array<ctl_device_adapter_handle_t, 32> handles{};
    uint32_t count{};
    if (devices(api_, &count, nullptr) != CTL_RESULT_SUCCESS || !count || count > handles.size() ||
        devices(api_, &count, handles.data()) != CTL_RESULT_SUCCESS || count > handles.size())
      return false;
    for (unsigned i = 0; i < count; ++i) {
      LUID id{};
      ctl_device_adapter_properties_t props{};
      props.Size = sizeof(props);
      props.pDeviceID = &id;
      props.device_id_size = sizeof(id);
      if (properties(handles[i], &props) != CTL_RESULT_SUCCESS ||
          props.device_id_size != sizeof(id) || id.LowPart != adapter.LowPart ||
          id.HighPart != adapter.HighPart)
        continue;
      std::array<ctl_mem_handle_t, 32> parts{};
      uint32_t n{};
      if (modules(handles[i], &n, nullptr) != CTL_RESULT_SUCCESS || !n || n > parts.size() ||
          modules(handles[i], &n, parts.data()) != CTL_RESULT_SUCCESS || n > parts.size())
        return false;
      for (unsigned j = 0; j < n; ++j) {
        ctl_mem_properties_t mem{};
        mem.Size = sizeof(mem);
        if (memoryProperties(parts[j], &mem) != CTL_RESULT_SUCCESS)
          return false;
        if (mem.location != CTL_MEM_LOC_DEVICE)
          continue;
        // Independent module clocks cannot be treated as one total.
        if (memory_)
          return false;
        memory_ = parts[j];
      }
      return memory_ && Snapshot(baseline_);
    }
    return false;
  }

public:
  ~IntelDeviceCounters() { Close(); }
  void Open(LUID adapter) {
    library_ = LoadLibraryExW(L"ControlLib.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (library_ && !Initialize(adapter))
      Close();
    previous_ = Clock::now();
  }
  void Close() {
    if (!library_)
      return;
    if (api_)
      close_(api_);
    Unload();
  }
  void Collect(SurfaceGpuTiming &timing) {
    if (!library_)
      return;
    const auto now = Clock::now();
    if (now - previous_ >= std::chrono::milliseconds(10)) {
      previous_ = now;
      ctl_mem_bandwidth_t next{};
      if (!Snapshot(next)) {
        Close();
        return;
      }
      const auto &old = baseline_;
      if (next.timestamp > old.timestamp && next.readCounter >= old.readCounter &&
          next.writeCounter >= old.writeCounter) {
        const auto us = static_cast<double>(next.timestamp - old.timestamp);
        SurfaceDeviceCounters data{};
        data.observedSubmission = timing.completedSubmission;
        data.intervalMilliseconds = us / 1000.0;
        data.readGBps = static_cast<double>(next.readCounter - old.readCounter) / us / 1000.0;
        data.writeGBps = static_cast<double>(next.writeCounter - old.writeCounter) / us / 1000.0;
        latest_ = data;
        baseline_ = next;
      } else if (next.timestamp < old.timestamp || next.readCounter < old.readCounter ||
                 next.writeCounter < old.writeCounter) {
        latest_.reset();
        baseline_ = next;
      }
    }
    timing.deviceCounters = latest_;
  }
};
#endif

#ifdef NEXORA_HAS_NVIDIA_GPM
class NvidiaDeviceCounters final : private DeviceCounterLibrary {
  nvmlDevice_t device_{};
  nvmlGpmMetricsGet_t request_{};
  decltype(&nvmlShutdown) shutdown_{};
  decltype(&nvmlGpmSampleGet) sample_{};
  decltype(&nvmlGpmSampleFree) release_{};
  decltype(&nvmlGpmMetricsGet) metrics_{};
  unsigned allocated_{};
  bool initialized_{};

  bool Initialize(unsigned deviceId) {
    decltype(&nvmlInit_v2) init{};
    decltype(&nvmlDeviceGetCount_v2) countDevices{};
    decltype(&nvmlDeviceGetHandleByIndex_v2) handle{};
    decltype(&nvmlDeviceGetPciInfo_v3) pci{};
    decltype(&nvmlGpmQueryDeviceSupport) support{};
    decltype(&nvmlGpmSampleAlloc) allocate{};
    if (!Load(init, "nvmlInit_v2") || !Load(shutdown_, "nvmlShutdown") ||
        !Load(countDevices, "nvmlDeviceGetCount_v2") ||
        !Load(handle, "nvmlDeviceGetHandleByIndex_v2") || !Load(pci, "nvmlDeviceGetPciInfo_v3") ||
        !Load(support, "nvmlGpmQueryDeviceSupport") || !Load(allocate, "nvmlGpmSampleAlloc") ||
        !Load(release_, "nvmlGpmSampleFree") || !Load(sample_, "nvmlGpmSampleGet") ||
        !Load(metrics_, "nvmlGpmMetricsGet") || init() != NVML_SUCCESS)
      return false;
    initialized_ = true;
    unsigned count{};
    bool found = false;
    if (countDevices(&count) != NVML_SUCCESS)
      return false;
    for (unsigned i = 0; i < count; ++i) {
      nvmlDevice_t candidate{};
      nvmlPciInfo_t info{};
      if (handle(i, &candidate) != NVML_SUCCESS || pci(candidate, &info) != NVML_SUCCESS)
        return false;
      if (info.pciDeviceId != ((deviceId << 16) | 0x10deU))
        continue;
      if (found)
        return false;
      found = true;
      device_ = candidate;
    }
    nvmlGpmSupport_t capabilities{};
    capabilities.version = NVML_GPM_SUPPORT_VERSION;
    if (!found || support(device_, &capabilities) != NVML_SUCCESS ||
        !capabilities.isSupportedDevice)
      return false;
    for (auto *buffer : {&request_.sample1, &request_.sample2}) {
      if (allocate(buffer) != NVML_SUCCESS)
        return false;
      ++allocated_;
    }
    return sample_(device_, request_.sample1) == NVML_SUCCESS;
  }

public:
  ~NvidiaDeviceCounters() { Close(); }
  void Open(IDXGIFactory1 *factory, unsigned deviceId) {
    // NVML and DXGI enumeration order can differ. Reject identical adapters.
    unsigned matches{};
    for (unsigned i = 0;; ++i) {
      Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
      const auto hr = factory->EnumAdapters1(i, &adapter);
      if (hr == DXGI_ERROR_NOT_FOUND)
        break;
      DXGI_ADAPTER_DESC1 desc{};
      if (FAILED(hr) || FAILED(adapter->GetDesc1(&desc)))
        return;
      if (desc.VendorId == 0x10de && desc.DeviceId == deviceId)
        ++matches;
    }
    if (matches != 1)
      return;
    library_ = LoadLibraryExW(L"nvml.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (library_ && !Initialize(deviceId))
      Close();
    previous_ = Clock::now();
  }
  void Close() {
    if (!library_)
      return;
    if (allocated_ == 2)
      release_(request_.sample2);
    if (allocated_)
      release_(request_.sample1);
    if (initialized_)
      shutdown_();
    Unload();
  }
  void Collect(SurfaceGpuTiming &timing) {
    if (!library_)
      return;
    const auto now = Clock::now();
    if (now - previous_ > std::chrono::milliseconds(100)) {
      if (sample_(device_, request_.sample2) != NVML_SUCCESS) {
        Close();
        return;
      }
      const auto end = Clock::now();
      const auto elapsed = std::chrono::duration<double, std::milli>(end - previous_).count();
      previous_ = end;
      request_.version = NVML_GPM_METRICS_GET_VERSION;
      request_.numMetrics = 2;
      request_.metrics[0] = {};
      request_.metrics[1] = {};
      request_.metrics[0].nvmlReturn = NVML_ERROR_UNKNOWN;
      request_.metrics[1].nvmlReturn = NVML_ERROR_UNKNOWN;
      request_.metrics[0].metricId = NVML_GPM_METRIC_SM_OCCUPANCY;
      request_.metrics[1].metricId = NVML_GPM_METRIC_DRAM_BW_UTIL;
      latest_.reset();
      if (metrics_(&request_) == NVML_SUCCESS) {
        SurfaceDeviceCounters data{};
        data.observedSubmission = timing.completedSubmission;
        data.intervalMilliseconds = elapsed;
        for (unsigned i = 0; i < 2; ++i) {
          const auto &metric = request_.metrics[i];
          if (metric.nvmlReturn != NVML_SUCCESS || !std::isfinite(metric.value) ||
              metric.value < 0 || metric.value > 100)
            continue;
          if (metric.metricId == NVML_GPM_METRIC_SM_OCCUPANCY)
            data.smOccupancyPercent = metric.value;
          if (metric.metricId == NVML_GPM_METRIC_DRAM_BW_UTIL)
            data.dramUtilizationPercent = metric.value;
        }
        if (data.smOccupancyPercent || data.dramUtilizationPercent)
          latest_ = data;
      }
      std::swap(request_.sample1, request_.sample2);
    }
    timing.deviceCounters = latest_;
  }
};
#endif
} // namespace Nexora::Presentation::detail
