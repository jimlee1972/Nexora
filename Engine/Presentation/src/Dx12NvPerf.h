#pragma once

#include "Nexora/Presentation/Surface.h"
#include <NvPerfCounterData.h>
#include <NvPerfRangeProfilerD3D12.h>
#include <atomic>
#include <cwchar>
#include <string>
#include <utility>

namespace Nexora::Presentation::detail {

// Queue ranges cover exactly one ExecuteCommandLists. Keep only one pending
// decode, so a delayed result can never displace another pass in the SDK.
class Dx12NvPerf final {
  inline static std::atomic_flag owner_{};
  bool owned_{}, disabled_{}, recording_{};
  nv::perf::MetricsEvaluator evaluator_;
  nv::perf::CounterConfiguration config_;
  nv::perf::profiler::RangeProfilerD3D12 profiler_;
  std::array<NVPW_MetricEvalRequest, 2> requests_{};
  unsigned first_{}, count_{};
  std::string name_;
  std::uint64_t pending_{};
  std::optional<SurfaceGraphicsRange> latest_;

  static bool Initialize() {
    wchar_t path[MAX_PATH]{};
    const auto length = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (!length || length >= MAX_PATH)
      return false;
    auto *separator = std::wcsrchr(path, L'\\');
    if (!separator)
      return false;
    *separator = 0;
    const wchar_t *folder = path;
    NVPW_SetLibraryLoadPathsW_Params paths{};
    paths.structSize = NVPW_SetLibraryLoadPathsW_Params_STRUCT_SIZE;
    paths.numPaths = 1;
    paths.ppwPaths = &folder;
    return NVPW_SetLibraryLoadPathsW(&paths) == NVPA_STATUS_SUCCESS &&
           nv::perf::InitializeNvPerf() && nv::perf::D3D12LoadDriver();
  }

  bool Configure(const char *chip, unsigned first, unsigned count) {
    constexpr const char *names[] = {"sm__warps_active.avg.pct_of_peak_sustained_active",
                                     "dram__bytes.sum.per_second"};
    for (unsigned i = 0; i < count; ++i)
      if (!nv::perf::ToMetricEvalRequest(evaluator_, names[first + i], requests_[i]))
        return false;
    nv::perf::MetricsConfigBuilder builder;
    auto *raw = nv::perf::profiler::D3D12CreateRawCounterConfig(chip);
    if (!raw)
      return false;
    if (!builder.Initialize(evaluator_, raw, chip)) {
      // Initialization can fail before the builder takes ownership.
      if (!builder.GetRawCounterConfigBuilder().Get()) {
        NVPW_RawCounterConfig_Destroy_Params release{};
        release.structSize = NVPW_RawCounterConfig_Destroy_Params_STRUCT_SIZE;
        release.pRawCounterConfig = raw;
        NVPW_RawCounterConfig_Destroy(&release);
      }
      return false;
    }
    nv::perf::CounterConfiguration config{};
    if (!nv::perf::CreateConfiguration(builder, count, names + first, config) ||
        config.numPasses != 1)
      return false;
    config_ = std::move(config);
    first_ = first;
    count_ = count;
    return true;
  }

  bool Start(ID3D12Device *device, ID3D12CommandQueue *queue) {
    static const bool ready = Initialize();
    if (!ready || !nv::perf::profiler::D3D12IsGpuSupported(device))
      return false;
    const auto chip = nv::perf::D3D12GetDeviceIdentifiers(device).pChipName;
    if (!chip)
      return false;
    std::vector<uint8_t> scratch(nv::perf::D3D12CalculateMetricsEvaluatorScratchBufferSize(chip));
    if (scratch.empty())
      return false;
    auto *raw = nv::perf::D3D12CreateMetricsEvaluator(scratch.data(), scratch.size(), chip);
    if (!raw)
      return false;
    evaluator_ = nv::perf::MetricsEvaluator(raw, std::move(scratch));
    if (!Configure(chip, 0, 2) && !Configure(chip, 0, 1) && !Configure(chip, 1, 1))
      return false;
    nv::perf::profiler::SessionOptions options{};
    options.maxNumRanges = 1;
    options.avgRangeNameLength = 64;
    return profiler_.BeginSession(queue, options);
  }

  void Decode() {
    nv::perf::profiler::DecodeResult decoded{};
    if (!profiler_.DecodeCounters(decoded)) {
      disabled_ = true;
      return;
    }
    if (!decoded.allPassesDecoded)
      return;
    const auto submission = std::exchange(pending_, 0);
    const auto &image = decoded.counterDataImage;
    if (!decoded.allStatisticalSamplesCollected || image.empty())
      return;
    NVPW_CounterData_GetNumRanges_Params ranges{};
    ranges.structSize = NVPW_CounterData_GetNumRanges_Params_STRUCT_SIZE;
    ranges.pCounterDataImage = image.data();
    if (NVPW_CounterData_GetNumRanges(&ranges) != NVPA_STATUS_SUCCESS || ranges.numRanges != 1 ||
        nv::perf::profiler::CounterDataGetRangeName(image.data(), 0, '/') != name_ ||
        !nv::perf::MetricsEvaluatorSetDeviceAttributes(evaluator_, image.data(), image.size()))
      return;
    std::array<double, 2> values{};
    if (!nv::perf::EvaluateToGpuValues(evaluator_, image.data(), image.size(), 0, count_,
                                       requests_.data(), values.data()))
      return;
    SurfaceGraphicsRange result{};
    result.submission = submission;
    for (unsigned i = 0; i < count_; ++i) {
      const double value = values[i];
      if (!std::isfinite(value) || value < 0)
        continue;
      if (first_ + i == 0) {
        if (value <= 100)
          result.shaderOccupancyPercent = value;
      } else
        result.memoryBandwidthGBps = value / 1e9;
    }
    if (result.shaderOccupancyPercent || result.memoryBandwidthGBps)
      latest_ = result;
  }

public:
  ~Dx12NvPerf() { Close(); }
  void Open(ID3D12Device *device, ID3D12CommandQueue *queue) noexcept {
    if (owner_.test_and_set())
      return;
    owned_ = true;
    try {
      if (Start(device, queue))
        return;
    } catch (...) {
    }
    Close();
  }
  bool Active() const { return owned_ && !disabled_; }
  void Begin(std::uint64_t sequence) noexcept {
    if (!Active() || pending_ || !sequence)
      return;
    try {
      name_ = "Nexora-" + std::to_string(sequence);
      if (profiler_.EnqueueCounterCollection(config_) && profiler_.BeginPass() &&
          profiler_.PushRange(name_.c_str())) {
        recording_ = true;
        pending_ = sequence;
        return;
      }
    } catch (...) {
    }
    disabled_ = true;
  }
  void End() {
    if (!recording_)
      return;
    recording_ = false;
    const bool popped = profiler_.PopRange();
    if (!profiler_.EndPass() || !popped)
      disabled_ = true;
  }
  void Collect(SurfaceGpuTiming &timing) noexcept {
    if (Active() && pending_ && pending_ <= timing.completedSubmission) {
      try {
        Decode();
      } catch (...) {
        disabled_ = true;
      }
    }
    timing.graphicsRange = latest_;
    if (latest_ && latest_->submission == timing.completedSubmission) {
      timing.shaderOccupancyPercent = latest_->shaderOccupancyPercent;
      timing.memoryBandwidthGBps = latest_->memoryBandwidthGBps;
    }
  }
  void Close() {
    if (!owned_)
      return;
    if (profiler_.IsInSession()) {
      if (profiler_.IsInPass())
        profiler_.EndPass();
      profiler_.EndSession();
    }
    evaluator_.Reset();
    owned_ = false;
    owner_.clear();
  }
};
} // namespace Nexora::Presentation::detail
