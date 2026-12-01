#pragma once

#include "Nexora/Editor/BuildProcess.h"
#include "Nexora/Runtime/EditorSdk.h"
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <utility>

namespace nexora::editor::preview {
// Serialized private consumer. Context contains the captured project generation and the
// process producer's actual scope/operation. Only escaped owning records reach the Console.
class GameRunConsoleIngress final {
public:
  struct Context final {
    std::uint64_t project{}, scope{}, operation{};
    bool operator==(const Context &) const = default;
    bool Valid() const noexcept { return project && scope && operation; }
  };
  static constexpr std::size_t kMaximumRawPerPoll = 16 * 1024;

  explicit GameRunConsoleIngress(runtime::RuntimeConsole &console) noexcept : console_(console) {}
  GameRunConsoleIngress(const GameRunConsoleIngress &) = delete;
  GameRunConsoleIngress &operator=(const GameRunConsoleIngress &) = delete;

  bool Poll(const BuildProcessSnapshot &snapshot, Context observed, Context current) {
    return Consume(snapshot, observed, current, false);
  }

  // The owner captures before and its current context immediately before serialized Shutdown.
  // Shutdown may invalidate this same completed process with Poll(0). Only this closing path
  // admits that retained tail; no producer phase or process/publication outcome is rewritten.
  bool DrainShutdown(const BuildProcessSnapshot &before, const BuildProcessSnapshot &after,
                     Context observed, Context current) {
    if (!current.Valid() || observed != current || before.scope != observed.scope ||
        before.operation != observed.operation || before.phase == BuildProcessPhase::Stale)
      return true;
    if (!ValidShape(before) || before.phase == BuildProcessPhase::Idle)
      return false;
    return DrainRetained(after, observed, current, true);
  }

  // At most 256 KiB retained raw bytes are drained; no process, UI action or outcome changes.
  bool Drain(const BuildProcessSnapshot &snapshot, Context observed, Context current) {
    return DrainRetained(snapshot, observed, current, false);
  }
  [[nodiscard]] std::uint64_t ForwardedRecords() const noexcept { return forwarded_; }
  [[nodiscard]] std::uint64_t ConsumedRawBytes() const noexcept { return consumed_bytes_; }
  [[nodiscard]] std::uint64_t MissingRawBytes() const noexcept { return missing_bytes_; }

private:
  static bool ValidShape(const BuildProcessSnapshot &snapshot) noexcept {
    return snapshot.output.size() <= BuildProcess::kMaximumOutputBytes &&
           snapshot.dropped_output_bytes <=
               std::numeric_limits<std::uint64_t>::max() - snapshot.output.size() &&
           static_cast<unsigned>(snapshot.phase) <=
               static_cast<unsigned>(BuildProcessPhase::Unsupported);
  }
  bool DrainRetained(const BuildProcessSnapshot &snapshot, Context observed, Context current,
                     bool closing) {
    for (std::size_t i = 0; i < BuildProcess::kMaximumOutputBytes / kMaximumRawPerPoll; ++i)
      if (!Consume(snapshot, observed, current, closing))
        return false;
    return true;
  }
  bool Consume(const BuildProcessSnapshot &snapshot, Context observed, Context current,
               bool closing) {
    if (!current.Valid() || observed != current || snapshot.scope != observed.scope ||
        snapshot.operation != observed.operation ||
        (snapshot.phase == BuildProcessPhase::Stale && !closing))
      return true;
    if (!ValidShape(snapshot) ||
        (context_.project == observed.project &&
         (observed.scope < context_.scope || observed.operation < context_.operation)))
      return false;
    const auto total = snapshot.dropped_output_bytes + snapshot.output.size();
    const bool changed = context_ != observed;
    if (!changed && (total < observed_total_ || snapshot.dropped_output_bytes < observed_drop_))
      return false;
    if (changed) {
      context_ = observed;
      consumed_ = observed_drop_ = observed_total_ = 0;
    }
    observed_drop_ = snapshot.dropped_output_bytes;
    observed_total_ = total;
    if (snapshot.dropped_output_bytes > consumed_) {
      const auto missed = snapshot.dropped_output_bytes - consumed_;
      Push(runtime::RuntimeLogSeverity::Warning, "GameRunStatus",
           "Game output lost " + std::to_string(missed) + " raw bytes before Console ingestion.");
      Add(missing_bytes_, missed);
      consumed_ = snapshot.dropped_output_bytes;
    }
    std::size_t budget = kMaximumRawPerPoll;
    while (consumed_ < total && budget) {
      const auto begin = static_cast<std::size_t>(consumed_ - snapshot.dropped_output_bytes);
      const auto count = std::min({std::size_t{4096}, budget, snapshot.output.size() - begin});
      Push(runtime::RuntimeLogSeverity::Info, "GameRunOutput",
           Escape(std::string_view(snapshot.output).substr(begin, count)));
      consumed_ += count;
      Add(consumed_bytes_, count);
      budget -= count;
    }
    return true;
  }

  static void Add(std::uint64_t &value, std::uint64_t count) noexcept {
    value += std::min(count, std::numeric_limits<std::uint64_t>::max() - value);
  }
  static std::string Escape(std::string_view bytes) {
    constexpr char hex[] = "0123456789abcdef";
    std::string result;
    result.reserve(bytes.size() * 4);
    for (const unsigned char byte : bytes) {
      if (byte >= 32 && byte < 127 && byte != '\\' && byte != '"')
        result.push_back(static_cast<char>(byte));
      else {
        result += "\\x";
        result.push_back(hex[byte >> 4]);
        result.push_back(hex[byte & 15]);
      }
    }
    return result;
  }
  void Push(runtime::RuntimeLogSeverity severity, std::string category, std::string message) {
    const auto timestamp = std::chrono::duration_cast<std::chrono::nanoseconds>(
                               std::chrono::system_clock::now().time_since_epoch())
                               .count();
    if (console_.Push({0, severity, std::move(category),
                       timestamp > 0 ? static_cast<std::uint64_t>(timestamp) : 0,
                       "GameRun project=" + std::to_string(context_.project) +
                           " scope=" + std::to_string(context_.scope) +
                           " operation=" + std::to_string(context_.operation),
                       std::move(message)}))
      Add(forwarded_, 1);
  }
  runtime::RuntimeConsole &console_;
  Context context_;
  std::uint64_t consumed_{}, observed_drop_{}, observed_total_{}, forwarded_{}, consumed_bytes_{},
      missing_bytes_{};
};
} // namespace nexora::editor::preview
