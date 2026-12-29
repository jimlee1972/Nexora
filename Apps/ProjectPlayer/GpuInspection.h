#pragma once

#include "../Common/PlayerGpuBudget.h"
#include "Nexora/Foundation/Types.h"
#include <algorithm>
#include <iomanip>
#include <new>
#include <optional>
#include <ostream>
#include <string>
#include <vector>

namespace nexora::player {

// Keep pre-drain memory and post-drain fence results separate. Submission identifiers
// are local to the current device. Never mix timings across device replacement.
class GpuInspection final {
  using Timing = Nexora::Presentation::SurfaceGpuTiming;
  unsigned generation_{};
  std::vector<Timing> samples_;
  std::optional<Nexora::Presentation::SurfaceMemoryProfile> memory_;
  std::vector<std::byte> pixels_;
  std::uint32_t width_{}, height_{};

  void Observe(const PlayerGpuBudget &budget, Timing timing) {
    if (generation_ != budget.Rebuilds()) {
      generation_ = budget.Rebuilds();
      samples_.clear();
    }
    if (timing.completedSubmission &&
        (samples_.empty() || timing.completedSubmission > samples_.back().completedSubmission))
      samples_.push_back(timing);
    if (samples_.size() > 600)
      samples_.erase(samples_.begin());
  }
  static const char *Source(Nexora::Presentation::GpuTimingSource source) {
    using TimingSource = Nexora::Presentation::GpuTimingSource;
    switch (source) {
    case TimingSource::Dx12Timestamps:
      return "dx12-timestamps";
    case TimingSource::VulkanTimestamps:
      return "vulkan-timestamps";
    case TimingSource::MetalCommandBuffer:
      return "metal-command-buffer";
    default:
      return "unavailable";
    }
  }

  static void WriteString(std::ostream &out, const std::string &text) {
    if (text.empty() || !foundation::IsValidUtf8(text))
      out << "null";
    else {
      out << '"';
      for (unsigned char c : text) {
        if (c == '"' || c == '\\')
          out << '\\';
        out << (c < 32 ? ' ' : char(c));
      }
      out << '"';
    }
  }

public:
  template <class Reset>
  Nexora::Presentation::SurfaceStatus Present(Nexora::Presentation::RenderSurface &surface,
                                              PlayerGpuBudget &budget, Reset reset, bool enabled,
                                              bool capture) {
    using namespace Nexora::Presentation;
    if (enabled)
      Observe(budget, surface.Diagnostics().gpuTiming);
    if (!capture)
      return budget.Present(surface, reset);
    const auto extent = surface.FrameInfo();
    width_ = extent.width;
    height_ = extent.height;
    if (!width_ || !height_ || width_ > 4096 || height_ > 4096 ||
        std::uint64_t(width_) * height_ > 4096 * 2160)
      return SurfaceStatus::InvalidDescriptor;
    // Readback consumes this acquisition even when the platform cannot report success.
    pixels_ = surface.PresentRgba8();
    return pixels_.size() == std::size_t(width_) * height_ * 4 ? SurfaceStatus::Ready
                                                               : SurfaceStatus::Unsupported;
  }

  void Snapshot(const Nexora::Presentation::RenderSurface &surface) {
    try {
      memory_ = surface.ProfileGpuMemory();
      auto &rows = memory_->outstanding;
      std::partial_sort(rows.begin(), rows.begin() + (std::min<std::size_t>)(16, rows.size()),
                        rows.end(), [](const auto &a, const auto &b) {
                          return a.bytes == b.bytes ? a.id < b.id : a.bytes > b.bytes;
                        });
    } catch (const std::bad_alloc &) {
      memory_.reset();
    }
  }
  void Write(std::ostream &out, const PlayerGpuBudget &budget,
             const Nexora::Presentation::SurfaceDiagnostics &observed, Timing drained) {
    Observe(budget, drained);
    const auto &m = observed.gpuMemory;
    out << R"(,"gpu":{"backend":")" << Nexora::Presentation::ToString(observed.backend)
        << R"(","timing_source":")" << Source(drained.source) << R"(","last_submission":)"
        << observed.lastSubmission << R"(,"device_generation":)" << generation_
        << R"(,"device_name":)";
    const auto &name = observed.device.name;
    const std::string device(name.begin(), std::find(name.begin(), name.end(), '\0'));
    WriteString(out, device);
    out << R"(,"budget_bytes":)" << m.budgetBytes << R"(,"reserved_bytes":)" << m.reservedBytes
        << R"(,"peak_bytes":)" << m.peakBytes << R"(,"over_budget_bytes":)" << m.overBudgetBytes
        << R"(,"resource_bytes":)" << m.resourceBytes << R"(,"swapchain_bytes":)"
        << m.swapchainBytes << R"(,"driver_reserve_bytes":)" << m.driverReserveBytes
        << R"(,"pipeline_reserve_bytes":)" << m.pipelineReserveBytes
        << R"(,"adapter_budget_bytes":)" << m.adapterBudgetBytes << R"(,"adapter_reserved_bytes":)"
        << m.adapterReservedBytes << R"(,"reported_budget_bytes":)" << m.reportedBudgetBytes
        << R"(,"reported_usage_bytes":)"
        << (m.usageAvailable ? std::to_string(m.reportedUsageBytes) : "null") << R"(,"refusals":)"
        << m.refusals << R"(,"recovered_bytes":)" << m.recoveredBytes << R"(,"recovery_passes":)"
        << m.recoveryPasses << R"(,"allocations":)";
    if (!memory_)
      out << "null";
    else {
      const auto &rows = memory_->outstanding;
      out << R"({"count":)" << rows.size() << R"(,"bytes":)" << memory_->outstandingBytes
          << R"(,"largest":[)";
      for (std::size_t i = 0; i < rows.size() && i < 16; ++i) {
        const auto &row = rows[i];
        if (i)
          out << ',';
        out << R"({"bytes":)" << row.bytes << R"(,"source":)";
        WriteString(out, row.source);
        out << R"(,"line":)" << row.line << R"(,"local":)" << (row.local ? "true" : "false") << '}';
      }
      out << "]}";
    }
    out << R"(,"samples":[)" << std::setprecision(12);
    bool comma = false;
    for (const auto &sample : samples_) {
      if (comma)
        out << ',';
      comma = true;
      out << R"({"submission":)" << sample.completedSubmission << R"(,"milliseconds":)";
      if (sample.milliseconds)
        out << *sample.milliseconds;
      else
        out << "null";
      out << '}';
    }
    out << "]}";
    if (pixels_.empty())
      return;
    out << R"(,"capture":{"width":)" << width_ << R"(,"height":)" << height_ << R"(,"submission":)"
        << observed.lastSubmission << R"(,"rgba8":")";
    // Text framing is portable across redirected Windows and POSIX standard streams.
    constexpr char hex[] = "0123456789abcdef";
    char block[8192];
    std::size_t used{};
    for (const auto pixel : pixels_) {
      const auto value = std::to_integer<unsigned>(pixel);
      block[used++] = hex[value >> 4];
      block[used++] = hex[value & 15];
      if (used == sizeof(block)) {
        out.write(block, sizeof(block));
        used = 0;
      }
    }
    out.write(block, static_cast<std::streamsize>(used));
    pixels_.clear();
    out << R"("})";
  }
};
} // namespace nexora::player
