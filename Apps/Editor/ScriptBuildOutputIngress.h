#pragma once

#include "Nexora/Core/Log.h"
#include "ScriptBuildConsoleIngress.h"

namespace nexora::editor::preview {
// Owner-thread projection of the compiler's latest sanitized output snapshot. The Core
// producer outlives this adapter; its existing admission and loss accounting stay authoritative.
class ScriptBuildOutputIngress final {
public:
  using Context = ScriptBuildConsoleIngress::Context;
  explicit ScriptBuildOutputIngress(core::AsyncLogService &producer) noexcept
      : producer_(producer) {}
  ScriptBuildOutputIngress(const ScriptBuildOutputIngress &) = delete;
  ScriptBuildOutputIngress &operator=(const ScriptBuildOutputIngress &) = delete;

  bool Poll(const GameBuildProgress &progress, Context observed, Context current) {
    if (!current.Valid() || observed != current)
      return true;
    const auto &output = progress.output;
    if (observed.RegressedFrom(context_) || progress.stage > GameBuildStage::Cancelled ||
        output.size() > GameBuildProgress::kMaximumOutputBytes ||
        output.find('\0') != output.npos || !foundation::IsValidUtf8(output))
      return false;
    if (output.empty() || (observed == context_ && output == previous_))
      return true;
    // Own only actual bytes, not a worker's reserved capacity. Finish all allocation before
    // publication; commit identity without throwing after Core has consumed the attempt.
    std::string next(output.data(), output.size());
    producer_.Write(core::LogLevel::Info, "Script Build", next);
    previous_.swap(next);
    context_ = observed;
    return true;
  }

  [[nodiscard]] std::size_t RememberedOutputBytes() const noexcept { return previous_.size(); }

private:
  core::AsyncLogService &producer_;
  Context context_;
  std::string previous_;
};
} // namespace nexora::editor::preview
