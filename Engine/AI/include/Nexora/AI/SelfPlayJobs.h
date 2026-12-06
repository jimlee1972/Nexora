#pragma once

#include "Nexora/AI/AI.h"

namespace nexora::ai {
struct SelfPlayJobLimits final {
  std::size_t maximum_agents{128};
  std::size_t maximum_dimensions{256};
  // Logical IDs/observation values/rewards only; provider/native allocations are additional.
  std::size_t maximum_frame_bytes{1024U * 1024U};
  std::uint64_t maximum_steps{100000};
};
enum class SelfPlayJobOperation : std::uint8_t { Reset, Step };
enum class SelfPlayJobError : std::uint8_t {
  None,
  Environment,
  InvalidOutput,
  Capacity,
  Cancelled,
  WorkerFailed
};
struct SelfPlayJobResult final {
  SelfPlayJobOperation operation{SelfPlayJobOperation::Reset};
  std::uint64_t epoch{}, source_tick{};
  SelfPlayJobError error{SelfPlayJobError::WorkerFailed};
  // Owns observations/rewards only on success; remains valid through owner/environment teardown.
  std::optional<SelfPlayFrame> frame;
};

// Single-caller-thread, non-reentrant owner of one independent environment and one charged slot.
// Environment callbacks execute exclusively on Core workers; no caller/adapter borrow is captured.
// The pool outlives calls. Retire its work before unloading AI/environment code.
class NEXORA_AI_API SelfPlayEnvironmentJobs final {
public:
  SelfPlayEnvironmentJobs(core::JobSystem &jobs, std::unique_ptr<ISelfPlayEnvironment> environment,
                          SelfPlayJobLimits limits = {});
  ~SelfPlayEnvironmentJobs();
  SelfPlayEnvironmentJobs(const SelfPlayEnvironmentJobs &) = delete;
  SelfPlayEnvironmentJobs &operator=(const SelfPlayEnvironmentJobs &) = delete;
  // New nonzero epoch and strictly increasing accepted submission tick; seed is copied exactly.
  // Failed admission/submission preserves slot/fences. A ready result must be taken first.
  bool BeginReset(std::uint64_t seed, std::uint64_t epoch, std::uint64_t tick);
  // Exact current epoch, ordered action count from the last successful nonterminal frame.
  // Copies finite common actions; one active or unconsumed result slot, with no pending queue.
  bool BeginStep(std::span<const AIAction> actions, std::uint64_t epoch, std::uint64_t tick);
  // Nonblocking terminal collection. Cancellation wins over success/worker failure.
  bool Collect();
  [[nodiscard]] std::optional<SelfPlayJobResult> Take();
  // Cancels queued/running/completed-uncollected work or invalidates unconsumed ready data.
  // The active slot stays charged until terminal collection. No wait or environment rollback.
  bool Cancel();
  [[nodiscard]] bool HasPending() const noexcept;
  [[nodiscard]] bool HasReady() const noexcept;
  // No usable frame while initial/pending/failed/cancelled/done/step-limited.
  // A successful nonterminal collection clears this; other terminal outcomes need a new Reset.
  [[nodiscard]] bool NeedsReset() const noexcept;
  [[nodiscard]] std::uint64_t Epoch() const noexcept;
  [[nodiscard]] std::optional<std::uint64_t> LastTick() const noexcept;

private:
  struct Implementation;
  std::unique_ptr<Implementation> implementation_;
};
} // namespace nexora::ai
