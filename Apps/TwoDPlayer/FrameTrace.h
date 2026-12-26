#pragma once
#include "Nexora/Presentation/Surface.h"
#include "nexora/gameplay_assets.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
// clang-format off
#include <windows.h>
#include <psapi.h>
// clang-format on
#elif defined(__linux__)
#include <unistd.h>
#endif

namespace nexora::player {
inline std::ofstream FreshOutput(const std::filesystem::path &path) {
  if (std::filesystem::symlink_status(path).type() != std::filesystem::file_type::not_found)
    throw std::runtime_error("Diagnostic output already exists");
  std::ofstream file;
  file.exceptions(std::ios::badbit | std::ios::failbit);
  file.open(path, std::ios::binary);
  file.imbue(std::locale::classic());
  return file;
}
class FrameTrace {
  using Time = std::chrono::steady_clock::time_point;
  std::ofstream out;
  std::optional<Time> previous;
  static double Ms(Time end, Time start) {
    return std::chrono::duration<double, std::milli>(end - start).count();
  }

public:
  void Open(const std::filesystem::path &path) {
    out = FreshOutput(path);
    out << "frame,tick,interval_ms,cpu_wall_ms,publish_ms,present_ms,read_ms,save_ms,instances,"
           "visible,active_bytes,retired_bytes,staging_bytes,texture_bytes,rss_bytes,local_video_"
           "bytes,submission,completed,gpu_ms\n";
  }
  void Close() {
    if (out.is_open())
      out.close();
  }
  void Record(unsigned frame, unsigned tick, Time start, Time publishStart, Time published,
              Time submitting, Time end, double read, double save, std::size_t instances,
              std::size_t visible, const NexoraAssetUsageV1 &a,
              const Nexora::Presentation::SurfaceDiagnostics &d) {
    out << frame << ',' << tick << ',';
    if (previous)
      out << Ms(end, *previous);
    previous = end;
    out << ',' << Ms(submitting, start) << ',' << Ms(published, publishStart) << ','
        << Ms(end, submitting) << ',' << read << ',' << save << ',' << instances << ',' << visible
        << ',' << a.active_bytes << ',' << a.retired_bytes << ',' << a.staging_bytes << ','
        << a.texture_bytes << ',';
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS info{};
    if (K32GetProcessMemoryInfo(GetCurrentProcess(), &info, sizeof(info)))
      out << info.WorkingSetSize;
#elif defined(__linux__)
    std::uint64_t pages{}, resident{};
    const long pageSize = sysconf(_SC_PAGESIZE);
    if (pageSize > 0 && (std::ifstream("/proc/self/statm") >> pages >> resident))
      out << resident * pageSize;
#endif
    out << ',';
    if (d.localVideoBytes)
      out << *d.localVideoBytes;
    out << ',' << d.lastSubmission << ',' << d.gpuTiming.completedSubmission << ',';
    if (d.gpuTiming.milliseconds)
      out << *d.gpuTiming.milliseconds;
    out << '\n';
  }
};
} // namespace nexora::player
