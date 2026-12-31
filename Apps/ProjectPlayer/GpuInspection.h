#pragma once

#include "../Common/PlayerGpuBudget.h"
#include "Nexora/Foundation/Types.h"
#include <algorithm>
#include <array>
#include <filesystem>
#include <iomanip>
#include <new>
#include <optional>
#include <ostream>
#include <span>
#include <string>
#include <tuple>
#include <vector>

namespace nexora::player {
#ifdef NEXORA_PLAYER_PIX
bool LoadPixCapturer();
bool BeginPixTrace(const wchar_t *path);
bool EndPixTrace();
#endif

// Keep pre-drain memory and post-drain fence results separate. Submission identifiers
// are local to the current device. Never mix timings across device replacement.
class GpuInspection final {
  using Timing = Nexora::Presentation::SurfaceGpuTiming;
  using Allocation = Nexora::Presentation::SurfaceAllocation;
  struct Baseline {
    std::uint64_t checkpoint, count, bytes, allocatedBytes;
  };
  std::optional<Baseline> baseline_;
  unsigned generation_{};
  struct Sprites {
    std::uint64_t residentBytes, evictions, uploadBytes;
    bool reduced;
  };
  std::optional<Sprites> sprites_;
  std::uint64_t inputVertices_{}, selectedVertices_{};

  static void WriteLargest(std::ostream &out, std::span<Allocation> rows) {
    const auto count = (std::min<std::size_t>)(16, rows.size());
    if (count)
      std::partial_sort(rows.begin(), rows.begin() + count, rows.end(),
                        [](const auto &a, const auto &b) {
                          return a.bytes == b.bytes ? a.id < b.id : a.bytes > b.bytes;
                        });
    out << R"(,"largest":[)";
    for (std::size_t i = 0; i < count; ++i) {
      const auto &row = rows[i];
      if (i)
        out << ',';
      out << R"({"id":")" << row.id << R"(","bytes":)" << row.bytes << R"(,"source":)";
      WriteString(out, row.source);
      out << R"(,"line":)" << row.line << R"(,"local":)" << (row.local ? "true" : "false") << '}';
    }
    out << ']';
  }

  static void WriteSites(std::ostream &out, std::span<Allocation> rows) {
    // Reuse the snapshot after both largest-lease lists have been emitted.
    const auto key = [](const Allocation &row) {
      return std::tie(row.source, row.line, row.local);
    };
    std::sort(rows.begin(), rows.end(),
              [&](const auto &a, const auto &b) { return key(a) < key(b); });
    struct Site {
      const Allocation *first;
      std::size_t count;
      std::uint64_t bytes;
    };
    std::array<Site, 16> top{};
    std::size_t sites{};
    while (!rows.empty()) {
      Site group{&rows.front(), 0, 0};
      do {
        ++group.count;
        group.bytes += rows.front().bytes;
        rows = rows.subspan(1);
      } while (!rows.empty() && key(rows.front()) == key(*group.first));
      ++sites;
      // Groups arrive in source order. Preserve that order for ties.
      const auto pos = std::find_if(top.begin(), top.end(), [&](const Site &entry) {
        return !entry.first || group.bytes > entry.bytes;
      });
      if (pos != top.end()) {
        std::move_backward(pos, top.end() - 1, top.end());
        *pos = group;
      }
    }
    out << R"(,"site_count":)" << sites << R"(,"largest_sites":[)";
    for (std::size_t i = 0; i < (std::min)(sites, top.size()); ++i) {
      if (i)
        out << ',';
      const auto &site = top[i];
      out << R"({"source":)";
      WriteString(out, site.first->source);
      out << R"(,"line":)" << site.first->line << R"(,"local":)"
          << (site.first->local ? "true" : "false") << R"(,"count":)" << site.count
          << R"(,"bytes":)" << site.bytes << '}';
    }
    out << ']';
  }

  void WriteAllocations(std::ostream &out, const std::string &action) {
    if (action == "clear" || action == "set")
      baseline_.reset();
    if (!memory_) {
      out << "null";
      return;
    }
    auto &rows = memory_->outstanding;
    if (action == "set")
      baseline_ = Baseline{memory_->checkpoint, rows.size(), memory_->outstandingBytes,
                           memory_->allocatedBytes};
    out << R"({"count":)" << rows.size() << R"(,"bytes":)" << memory_->outstandingBytes;
    WriteLargest(out, rows);
    out << R"(,"since_baseline":)";
    if (!baseline_) {
      out << "null}";
      return;
    }
    // Lease IDs increase within a device generation. No baseline rows persist.
    const auto split = std::partition(rows.begin(), rows.end(), [&](const Allocation &row) {
      return row.id <= baseline_->checkpoint;
    });
    std::uint64_t retainedBytes{};
    for (auto it = rows.begin(); it != split; ++it)
      retainedBytes += it->bytes;
    const std::span<Allocation> added(split, rows.end());
    out << R"({"checkpoint":")" << baseline_->checkpoint << R"(","new_count":)" << added.size()
        << R"(,"new_bytes":)" << memory_->outstandingBytes - retainedBytes
        << R"(,"released_count":)" << baseline_->count - (rows.size() - added.size())
        << R"(,"released_bytes":)" << baseline_->bytes - retainedBytes;
    const auto admitted = memory_->checkpoint - baseline_->checkpoint;
    const auto admittedBytes = memory_->allocatedBytes - baseline_->allocatedBytes;
    out << R"(,"transient_count":)" << admitted - added.size() << R"(,"transient_bytes":)"
        << admittedBytes - (memory_->outstandingBytes - retainedBytes);
    WriteLargest(out, added);
    WriteSites(out, added);
    out << "}}";
  }
  std::vector<Timing> samples_;
  std::optional<Nexora::Presentation::SurfaceMemoryProfile> memory_;
  std::vector<std::byte> pixels_;
  std::uint32_t width_{}, height_{};

  auto FindSubmission(std::uint64_t sequence) {
    return std::ranges::lower_bound(samples_, sequence, {}, &Timing::completedSubmission);
  }
  void Retain(const Timing &timing) {
    const auto sequence = timing.completedSubmission;
    if (!sequence || (samples_.size() == 600 && sequence < samples_.front().completedSubmission))
      return;
    const auto position = FindSubmission(sequence);
    if (position != samples_.end() && position->completedSubmission == sequence)
      return;
    auto &sample = *samples_.insert(position, timing);
    // Cached intervals and delayed queue metrics belong to their own IDs.
    if (sample.graphicsRange) {
      sample.graphicsRange.reset();
      sample.shaderOccupancyPercent.reset();
      sample.memoryBandwidthGBps.reset();
    }
    if (sample.deviceCounters && sample.deviceCounters->observedSubmission != sequence)
      sample.deviceCounters.reset();
    if (samples_.size() > 600)
      samples_.erase(samples_.begin());
  }
  void Observe(const PlayerGpuBudget &budget, const Timing &latest, std::span<const Timing> slots) {
    if (generation_ != budget.Rebuilds()) {
      generation_ = budget.Rebuilds();
      samples_.clear();
      baseline_.reset();
    }
    for (const auto &sample : slots)
      Retain(sample);
    Retain(latest);
    // Resolve only after inserting the entire batch. Slot order may wrap,
    // and the final decode may arrive without a new submission at drain.
    const auto attach = [&](const Timing &timing) {
      if (const auto &range = timing.graphicsRange) {
        const auto it = FindSubmission(range->submission);
        if (it != samples_.end() && it->completedSubmission == range->submission)
          it->graphicsRange = range;
      }
    };
    for (const auto &sample : slots)
      attach(sample);
    attach(latest);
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

  std::optional<unsigned> traceGeneration_;
  bool pixTrace_{};
#ifdef NEXORA_PLAYER_PIX
  bool pixActive_{};
#endif

public:
  GpuInspection() = default;
  GpuInspection(const GpuInspection &) = delete;
  GpuInspection &operator=(const GpuInspection &) = delete;
  ~GpuInspection() { (void)FinishPixTrace(); }
  bool FinishPixTrace() {
#ifdef NEXORA_PLAYER_PIX
    if (pixActive_) {
      pixActive_ = false;
      return EndPixTrace();
    }
#endif
    return true;
  }
  bool StartTrace(Nexora::Presentation::RenderSurface &surface, const PlayerGpuBudget &budget,
                  const std::filesystem::path &output) {
    if (output.empty() || traceGeneration_)
      return true;
    pixTrace_ = output.extension() == ".wpix";
    if (pixTrace_) {
#ifdef NEXORA_PLAYER_PIX
      pixActive_ = BeginPixTrace(output.c_str());
      if (!pixActive_)
        return false;
#else
      return false;
#endif
    } else if (surface.StartMetalTrace(output.string()) !=
               Nexora::Presentation::SurfaceStatus::Ready)
      return false;
    traceGeneration_ = budget.Rebuilds();
    return true;
  }
  bool TraceComplete(const std::filesystem::path &output, const PlayerGpuBudget &budget,
                     const Timing &timing, std::uint64_t expected) const {
    if (output.empty())
      return true;
    if (!traceGeneration_ || *traceGeneration_ != budget.Rebuilds() || !expected ||
        timing.completedSubmission != expected || timing.captureLabel[3] != (pixTrace_ ? 'P' : 'M'))
      return false;
    std::error_code error;
    const auto kind = std::filesystem::symlink_status(output, error).type();
    return !error &&
           ((!pixTrace_ && kind == std::filesystem::file_type::directory) ||
            kind == std::filesystem::file_type::regular) &&
           !std::filesystem::is_empty(output, error) && !error;
  }
  template <class Reset>
  Nexora::Presentation::SurfaceStatus Present(Nexora::Presentation::RenderSurface &surface,
                                              PlayerGpuBudget &budget, Reset reset, bool enabled,
                                              bool capture) {
    using namespace Nexora::Presentation;
    if (enabled) {
      const auto latest = surface.Diagnostics().gpuTiming;
      Observe(budget, latest, surface.CompletedGpuSlots());
    }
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
    } catch (const std::bad_alloc &) {
      memory_.reset();
    }
  }
  void Mesh(std::uint64_t input, std::uint64_t selected) {
    inputVertices_ = input;
    selectedVertices_ = selected;
  }
  void SpriteCache(std::uint64_t resident, std::uint64_t evictions, std::uint64_t uploads,
                   bool reduced) {
    sprites_ = Sprites{resident, evictions, uploads, reduced};
  }
  void Write(std::ostream &out, const PlayerGpuBudget &budget,
             const Nexora::Presentation::SurfaceDiagnostics &observed, Timing drained,
             std::span<const Timing> slots, const std::string &action = {}) {
    Observe(budget, drained, slots);
    const auto &m = observed.gpuMemory;
    out << R"(,"gpu":{"backend":")" << Nexora::Presentation::ToString(observed.backend)
        << R"(","timing_source":")" << Source(drained.source) << R"(","last_submission":)"
        << observed.lastSubmission << R"(,"device_generation":)" << generation_
        << R"(,"device_name":)";
    const auto &name = observed.device.name;
    const std::string device(name.begin(), std::find(name.begin(), name.end(), '\0'));
    WriteString(out, device);
    const auto number = [&](std::optional<double> value) {
      if (value)
        out << *value;
      else
        out << "null";
    };
    if (traceGeneration_)
      out << (pixTrace_ ? R"(,"pix_trace_submission":)" : R"(,"metal_trace_submission":)")
          << drained.completedSubmission;
    const auto writeCounters = [&](const Timing &record) {
      out << R"(,"device_counters":)";
      if (const auto &sample = record.deviceCounters) {
        const bool intel = sample->readGBps.has_value();
        out << std::setprecision(17) << R"({"source":")"
            << (intel ? "Intel_IGCL" : "NVIDIA_NVML_GPM")
            << R"(","scope":"device","observed_submission":)" << sample->observedSubmission
            << R"(,"interval_ms":)" << sample->intervalMilliseconds;
        if (intel) {
          out << R"(,"read_gbps":)";
          number(sample->readGBps);
          out << R"(,"write_gbps":)";
          number(sample->writeGBps);
        } else {
          out << R"(,"sm_occupancy_percent":)";
          number(sample->smOccupancyPercent);
          out << R"(,"dram_utilization_percent":)";
          number(sample->dramUtilizationPercent);
        }
        out << '}';
      } else
        out << "null";
      out << R"(,"hardware_counters":)";
      if (const auto &range = record.graphicsRange) {
        out << std::setprecision(17)
            << R"({"source":"NVIDIA_NvPerf_DX12","scope":"graphics_queue_range","submission":)"
            << range->submission << R"(,"shader_occupancy_percent":)";
        number(range->shaderOccupancyPercent);
        out << R"(,"memory_bandwidth_gbps":)";
        number(range->memoryBandwidthGBps);
        out << '}';
      } else if (const auto &raw = record.counterDeltas) {
        out << std::setprecision(17) << R"({"source":")"
            << (observed.backend == Nexora::Presentation::SurfaceBackend::Dx12
                    ? "Intel_DX12_provider"
                    : "Metal_provider")
            << R"(","scope":"graphics_command_buffer","submission":)" << raw->submission
            << R"(,"shader_occupancy_percent":)";
        number(record.shaderOccupancyPercent);
        out << R"(,"memory_bandwidth_gbps":)";
        number(record.memoryBandwidthGBps);
        if (raw->slots)
          out << R"(,"resident_slot_cycles":)" << raw->slots->resident
              << R"(,"available_slot_cycles":)" << raw->slots->available;
        if (raw->dram)
          out << R"(,"dram_read_bytes":)" << raw->dram->readBytes << R"(,"dram_write_bytes":)"
              << raw->dram->writeBytes << R"(,"duration_ns":)" << raw->dram->durationNs;
        out << '}';
      } else if (record.shaderOccupancyPercent || record.memoryBandwidthGBps ||
                 record.localVideoMemoryBytes) {
        const bool amd = observed.backend == Nexora::Presentation::SurfaceBackend::Dx12;
        out << std::setprecision(17) << R"({"source":")"
            << (amd ? "AMD_GPUPerfAPI_DX12" : "VK_KHR_performance_query")
            << R"(","scope":"graphics_command_buffer","submission":)" << record.completedSubmission
            << R"(,"shader_occupancy_percent":)";
        number(record.shaderOccupancyPercent);
        out << R"(,"memory_bandwidth_gbps":)";
        number(record.memoryBandwidthGBps);
        if (amd) {
          out << R"(,"local_video_memory_bytes":)";
          number(record.localVideoMemoryBytes);
          out << R"(,"local_video_memory_only":)"
              << (record.localVideoMemoryOnly ? "true" : "false");
        }
        out << '}';
      } else
        out << "null";
      out << R"(,"pipeline_statistics":)";
      if (const auto &stats = record.pipelineStatistics) {
        out << R"({"submission":)" << record.completedSubmission << R"(,"scope":")"
            << (stats->singleRenderPass ? "render_pass" : "frame") << R"(","vertex_invocations":)"
            << stats->vertexInvocations << R"(,"fragment_invocations":)"
            << stats->fragmentInvocations << R"(,"compute_invocations":)";
        const auto count = [&](std::optional<std::uint64_t> value) {
          if (value)
            out << *value;
          else
            out << "null";
        };
        count(stats->computeInvocations);
        out << R"(,"clipper_invocations":)";
        count(stats->clipperInvocations);
        out << R"(,"clipper_primitives_out":)";
        count(stats->clipperPrimitivesOut);
        out << R"(,"fragments_passed":)";
        count(stats->fragmentsPassed);
        out << '}';
      } else
        out << "null";
      out << R"(,"render_cycles":)";
      if (const auto &cycles = record.renderCycles)
        out << R"({"submission":)" << record.completedSubmission
            << R"(,"scope":"render_pass","vertex":)" << cycles->vertex << R"(,"fragment":)"
            << cycles->fragment << R"(,"render_target":)" << cycles->renderTarget << '}';
      else
        out << "null";
    };
    writeCounters(drained);
    const auto &completed = drained.completedFrames;
    out << R"(,"completed_frames":{"graphics":)" << completed.graphics << R"(,"graphics_timed":)"
        << completed.graphicsTimed << R"(,"compute":)" << completed.compute
        << R"(,"compute_timed":)" << completed.computeTimed << R"(,"copy":)" << completed.copy
        << R"(,"copy_timed":)" << completed.copyTimed << R"(,"skin":)" << completed.skin << '}';
    const auto writeCoverage = [&](const auto &window) {
      out << R"(,"window_ms":)" << window.windowMilliseconds << R"(,"uncovered_ms":)"
          << window.uncoveredMilliseconds << R"(,"graphics_coverage_percent":)"
          << window.graphicsCoveragePercent << R"(,"parallel_percent":)" << window.parallelPercent
          << '}';
    };
    out << R"(,"compute_overlap":)";
    if (const auto &window = drained.computeOverlap) {
      out << std::setprecision(17) << R"({"graphics_samples":)" << window->graphicsSamples
          << R"(,"compute_samples":)" << window->computeSamples << R"(,"graphics_ms":)"
          << window->graphicsMilliseconds << R"(,"compute_ms":)" << window->computeMilliseconds
          << R"(,"overlap_ms":)" << window->overlapMilliseconds
          << R"(,"concurrent_compute_percent":)" << window->concurrentComputePercent
          << R"(,"compute_coverage_percent":)" << window->computeCoveragePercent;
      writeCoverage(*window);
    } else {
      out << "null";
    }
    out << R"(,"copy_overlap":)";
    if (const auto &window = drained.copyOverlap) {
      out << std::setprecision(17) << R"({"graphics_samples":)" << window->graphicsSamples
          << R"(,"copy_samples":)" << window->copySamples << R"(,"graphics_ms":)"
          << window->graphicsMilliseconds << R"(,"copy_ms":)" << window->copyMilliseconds
          << R"(,"overlap_ms":)" << window->overlapMilliseconds << R"(,"concurrent_copy_percent":)"
          << window->concurrentCopyPercent << R"(,"copy_coverage_percent":)"
          << window->copyCoveragePercent;
      writeCoverage(*window);
    } else {
      out << "null";
    }
    out << R"(,"budget_bytes":)" << m.budgetBytes << R"(,"reserved_bytes":)" << m.reservedBytes
        << R"(,"peak_bytes":)" << m.peakBytes << R"(,"over_budget_bytes":)" << m.overBudgetBytes
        << R"(,"resource_bytes":)" << m.resourceBytes << R"(,"swapchain_bytes":)"
        << m.swapchainBytes << R"(,"driver_reserve_bytes":)" << m.driverReserveBytes
        << R"(,"pipeline_reserve_bytes":)" << m.pipelineReserveBytes << R"(,"driver_growth_bytes":)"
        << (m.driverGrowthBytes ? std::to_string(*m.driverGrowthBytes) : "null")
        << R"(,"pipeline_growth_bytes":)"
        << (m.pipelineGrowthBytes ? std::to_string(*m.pipelineGrowthBytes) : "null")
        << R"(,"adapter_budget_bytes":)" << m.adapterBudgetBytes << R"(,"adapter_reserved_bytes":)"
        << m.adapterReservedBytes << R"(,"reported_budget_bytes":)" << m.reportedBudgetBytes
        << R"(,"reported_usage_bytes":)"
        << (m.usageAvailable ? std::to_string(m.reportedUsageBytes) : "null") << R"(,"refusals":)"
        << m.refusals << R"(,"recovered_bytes":)" << m.recoveredBytes << R"(,"recovery_passes":)"
        << m.recoveryPasses << R"(,"adapter_refusals":)" << m.adapterRefusals;
    out << budget.ProfileJson(observed, true) << R"(,"mesh_input_vertices":)" << inputVertices_
        << R"(,"mesh_selected_vertices":)" << selectedVertices_ << R"(,"scene_texture_uploads":)"
        << observed.sceneTextureUploads << R"(,"geometry_residency":)";
    const auto &geometry = observed.sceneGeometryResidency;
    if (geometry.available)
      out << R"({"uploads":)" << geometry.uploads << R"(,"hits":)" << geometry.hits
          << R"(,"evictions":)" << geometry.evictions << R"(,"native_bytes":)"
          << geometry.nativeAllocationBytes << R"(,"cpu_bytes":)" << geometry.retainedCpuBytes
          << '}';
    else
      out << "null";
    out << R"(,"sprite_cache":)";
    if (sprites_)
      out << R"({"resident_bytes":)" << sprites_->residentBytes << R"(,"evictions":)"
          << sprites_->evictions << R"(,"upload_bytes":)" << sprites_->uploadBytes
          << R"(,"reduced":)" << (sprites_->reduced ? "true" : "false") << '}';
    else
      out << "null";
    auto writePages = [&](const auto &pages) {
      out << R"(,"pages":[)";
      bool first = true;
      for (const auto &page : pages) {
        if (!first)
          out << ',';
        first = false;
        out << R"({"id":")" << page.id << R"(","capacity":)" << page.capacity
            << R"(,"native_bytes":)" << page.nativeBytes << R"(,"free_bytes":)" << page.freeBytes
            << R"(,"largest_gap":)" << page.largestGap << R"(,"allocations":)" << page.allocations
            << '}';
      }
      out << "]}";
    };
    const auto &sparse = observed.sparseAtlases;
    out << R"(,"sparse_atlas":{"enabled":)" << (sparse.enabled ? "true" : "false")
        << R"(,"supported":)" << (sparse.supported ? "true" : "false") << R"(,"atlases":)"
        << sparse.atlases << R"(,"source_bytes":)" << sparse.sourceBytes << R"(,"backing_bytes":)"
        << sparse.backingBytes << R"(,"mapped_tiles":)" << sparse.mappedTiles
        << R"(,"capacity_tiles":)" << sparse.capacityTiles << R"(,"creations":)" << sparse.creations
        << R"(,"updates":)" << sparse.updates << R"(,"extensions":)" << sparse.extensions
        << R"(,"replacements":)" << sparse.replacements << R"(,"uploaded_tiles":)"
        << sparse.uploadedTiles << R"(,"recycled_tiles":)" << sparse.recycledTiles
        << R"(,"uploaded_bytes":)" << sparse.uploadedBytes << R"(,"dense_fallbacks":)"
        << sparse.denseFallbacks << R"(,"copy_queue_batches":)" << sparse.copyQueueBatches
        << R"(,"copy_queue_bytes":)" << sparse.copyQueueBytes << R"(,"reserve_reductions":)"
        << sparse.reserveReductions << R"(,"multi_level_atlases":)" << sparse.multiLevelAtlases
        << R"(,"secondary_tiles":)" << sparse.secondaryTiles << R"(,"device_copy_bytes":)"
        << sparse.deviceCopyBytes << R"(,"predicted_tiles":)" << sparse.predictedTiles
        << R"(,"feedback_samples":)" << sparse.feedbackSamples << R"(,"feedback_hot_tiles":)"
        << sparse.feedbackHotTiles << R"(,"visibility_samples":)" << sparse.visibilitySamples
        << R"(,"visible_draws":)" << sparse.visibleDraws << R"(,"tile_probes":)"
        << sparse.tileProbes << R"(,"tile_probe_hits":)" << sparse.tileProbeHits
        << R"(,"tile_maps":)" << sparse.tileMaps << R"(,"map_tiles":)" << sparse.mapTiles
        << R"(,"feedback_frames":)" << sparse.feedbackFrames << R"(,"complete_feedback_frames":)"
        << sparse.completeFeedbackFrames << R"(,"frame_maps":)" << sparse.frameMaps
        << R"(,"feedback_replays":)" << sparse.feedbackReplays << R"(,"feedback_skips":)"
        << sparse.feedbackSkips;
    const auto byMip = [&](const auto &values) {
      out << '[' << values[0] << ',' << values[1] << ',' << values[2] << ']';
    };
    out << R"(,"probes_by_mip":)";
    byMip(sparse.probesByMip);
    out << R"(,"hits_by_mip":)";
    byMip(sparse.hitsByMip);
    out << R"(,"probes_by_source":{"base":)" << sparse.probesBySource[0] << R"(,"emission":)"
        << sparse.probesBySource[1] << R"(,"mask":)" << sparse.probesBySource[2] << '}';
    out << '}';
    out << R"(,"mesh_heap":)";
    if (!memory_ || !geometry.available)
      out << "null";
    else {
      out << R"({"moves":)" << memory_->meshMoves << R"(,"moved_bytes":)" << memory_->meshMovedBytes
          << R"(,"busy_skips":)" << memory_->meshBusySkips << R"(,"budget_skips":)"
          << memory_->meshBudgetSkips;
      writePages(memory_->meshPages);
    }
    out << R"(,"texture_heap":)";
    if (!memory_)
      out << "null";
    else {
      out << R"({"moves":)" << memory_->textureMoves << R"(,"moved_bytes":)"
          << memory_->textureMovedBytes << R"(,"failed_moves":)" << memory_->textureMoveFailures
          << R"(,"budget_skips":)" << memory_->textureBudgetSkips;
      writePages(memory_->texturePages);
    }
    out << R"(,"allocations":)";
    WriteAllocations(out, action);
    memory_.reset();
    out << R"(,"samples":[)" << std::setprecision(12);
    bool comma = false;
    for (const auto &sample : samples_) {
      if (comma)
        out << ',';
      comma = true;
      out << R"({"submission":)" << sample.completedSubmission << R"(,"milliseconds":)";
      const auto &duration = number;
      duration(sample.milliseconds);
      if (sample.captureLabel[0])
        out << R"(,"capture_label":")" << sample.captureLabel.data() << '"';
      out << R"(,"tile_probe_recorded":)" << (sample.tileProbeRecorded ? "true" : "false");
      out << R"(,"tile_map_replays":)" << sample.tileMapReplays << R"(,"tile_map_skips":)"
          << sample.tileMapSkips;
      out << R"(,"skin_dispatched":)" << (sample.skinDispatched ? "true" : "false")
          << R"(,"skin_ms":)";
      duration(sample.skinMilliseconds);
      out << R"(,"compute_submitted":)" << (sample.computeSubmitted ? "true" : "false")
          << R"(,"compute_ms":)";
      duration(sample.computeMilliseconds);
      out << R"(,"copy_submitted":)" << (sample.copySubmitted ? "true" : "false")
          << R"(,"copy_ms":)";
      duration(sample.copyMilliseconds);
      out << R"(,"copy_overlap_ms":)";
      duration(sample.copyOverlapMilliseconds);
      writeCounters(sample);
      out << std::setprecision(12);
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
