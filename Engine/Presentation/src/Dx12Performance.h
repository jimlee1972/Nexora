#pragma once

#include "Nexora/Presentation/Surface.h"
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <d3d12.h>
#include <gpu_performance_api/gpu_perf_api.h>
#include <string_view>

namespace Nexora::Presentation::detail {
// GPA initialization and the active profiling session are process-wide. A
// second surface can still use all ordinary D3D12 timestamp/statistics queries.
template <unsigned Frames> class Dx12Performance {
  inline static std::atomic_flag owned_{};
  GpaFunctionTable api_{};
  HMODULE library_{};
  GpaContextId context_{};
  bool initialized_{}, active_{}, failed_{};
  GpaCommandListId list_{};
  struct Slot {
    GpaSessionId session{};
    GpaUInt32 occupancy{}, bytes{}, count{};
    bool hasOccupancy{}, hasBytes{}, pending{};
  };
  std::array<Slot, Frames> slots_{};

  bool Enable(Slot &slot, const char *name, GpaUsageType units, GpaUInt32 &index) {
    GpaDataType type{};
    GpaUsageType usage{};
    auto id = slot.session;
    if (api_.GpaGetCounterIndex(id, name, &index) != kGpaStatusOk ||
        api_.GpaGetCounterDataType(id, index, &type) != kGpaStatusOk ||
        type != kGpaDataTypeFloat64 ||
        api_.GpaGetCounterUsageType(id, index, &usage) != kGpaStatusOk || usage != units ||
        api_.GpaEnableCounter(id, index) != kGpaStatusOk)
      return false;
    GpaUInt32 passes{};
    if (api_.GpaGetPassCount(id, &passes) == kGpaStatusOk && passes == 1) {
      ++slot.count;
      return true;
    }
    if (api_.GpaDisableCounter(id, index) != kGpaStatusOk)
      failed_ = true;
    return false;
  }

public:
  Dx12Performance() = default;
  Dx12Performance(const Dx12Performance &) = delete;
  Dx12Performance &operator=(const Dx12Performance &) = delete;
  ~Dx12Performance() { Close(); }

  void Open(ID3D12Device *device) {
    if (owned_.test_and_set())
      return;
    library_ = LoadLibraryExW(L"GPUPerfAPIDX12-x64.dll", nullptr,
                              LOAD_LIBRARY_SEARCH_APPLICATION_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!library_) {
      owned_.clear();
      return;
    }
    const auto get =
        std::bit_cast<GpaGetFuncTablePtrType>(GetProcAddress(library_, "GpaGetFuncTable"));
    if (!get || get(&api_) != kGpaStatusOk || api_.minor_version < sizeof(api_) ||
        api_.GpaInitialize(kGpaInitializeDefaultBit) != kGpaStatusOk) {
      Close();
      return;
    }
    initialized_ = true;
    if (api_.GpaOpenContext(device, kGpaOpenContextClockModeNoneBit, &context_) != kGpaStatusOk) {
      context_ = nullptr;
      Close();
    }
  }
  void Close() {
    if (!library_)
      return;
    if (active_)
      api_.GpaAbortSession(activeSession_);
    for (auto &slot : slots_)
      if (slot.session)
        api_.GpaDeleteSession(slot.session);
    if (context_)
      api_.GpaCloseContext(context_);
    if (initialized_)
      api_.GpaDestroy();
    FreeLibrary(library_);
    library_ = nullptr;
    context_ = nullptr;
    owned_.clear();
  }
  void Begin(unsigned frame, ID3D12GraphicsCommandList *commands) {
    if (!context_ || failed_)
      return;
    auto &slot = slots_[frame];
    if (slot.pending || active_) {
      failed_ = true;
      return;
    }
    if (!slot.session) {
      if (api_.GpaCreateSession(context_, kGpaSessionSampleTypeDiscreteCounter, &slot.session) !=
          kGpaStatusOk) {
        failed_ = true;
        return;
      }
    } else if (api_.GpaResetSession(slot.session) != kGpaStatusOk) {
      failed_ = true;
      return;
    }
    slot.count = 0;
    slot.hasOccupancy = Enable(slot, "WaveOccupancyPct", kGpaUsageTypePercentage, slot.occupancy);
    slot.hasBytes = Enable(slot, "LocalVidMemBytes", kGpaUsageTypeBytes, slot.bytes);
    if (failed_ || !slot.count || api_.GpaBeginSession(slot.session) != kGpaStatusOk) {
      failed_ = true;
      return;
    }
    active_ = true;
    activeSession_ = slot.session;
    if (api_.GpaBeginCommandList(slot.session, 0, commands, kGpaCommandListPrimary, &list_) !=
            kGpaStatusOk ||
        api_.GpaBeginSample(0, list_) != kGpaStatusOk)
      Abort();
  }
  void EndList() {
    if (active_ &&
        (api_.GpaEndSample(list_) != kGpaStatusOk || api_.GpaEndCommandList(list_) != kGpaStatusOk))
      Abort();
  }
  void Submitted(unsigned frame) {
    if (!active_)
      return;
    if (api_.GpaEndSession(activeSession_) != kGpaStatusOk) {
      Abort();
      return;
    }
    active_ = false;
    slots_[frame].pending = true;
  }
  void Read(unsigned frame, SurfaceGpuTiming &result) {
    auto &slot = slots_[frame];
    if (!slot.pending)
      return;
    slot.pending = false;
    std::array<double, 2> values{};
    size_t bytes{};
    if (api_.GpaIsSessionComplete(slot.session) != kGpaStatusOk ||
        api_.GpaGetSampleResultSize(slot.session, 0, &bytes) != kGpaStatusOk ||
        bytes != slot.count * sizeof(double) ||
        api_.GpaGetSampleResult(slot.session, 0, bytes, values.data()) != kGpaStatusOk) {
      failed_ = true;
      return;
    }
    for (GpaUInt32 i = 0; i < slot.count; ++i) {
      GpaUInt32 index{};
      if (api_.GpaGetEnabledIndex(slot.session, i, &index) != kGpaStatusOk ||
          !std::isfinite(values[i]) || values[i] < 0)
        continue;
      if (slot.hasOccupancy && index == slot.occupancy && values[i] <= 100)
        result.shaderOccupancyPercent = values[i];
      // This can include Infinity Cache traffic. Never label it as DRAM.
      if (slot.hasBytes && index == slot.bytes && values[i] < 0x1p64) {
        result.localVideoMemoryBytes = values[i];
        const char *description{};
        result.localVideoMemoryOnly =
            api_.GpaGetCounterDescription(slot.session, index, &description) == kGpaStatusOk &&
            description &&
            std::string_view(description) ==
                "Number of bytes read from or written to local video memory";
      }
    }
  }

private:
  GpaSessionId activeSession_{};
  void Abort() {
    api_.GpaAbortSession(activeSession_);
    active_ = false;
    failed_ = true;
  }
};
} // namespace Nexora::Presentation::detail
