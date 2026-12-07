#pragma once

#include "Nexora/AI/SelfPlayExperience.h"

namespace nexora::ai {
struct SelfPlayOrchestrationConfig final {
  std::size_t maximum_worlds{32};
  std::size_t worlds_per_tick{4};
  std::size_t maximum_inflight_jobs{4};
  std::uint64_t base_seed{};
  SelfPlayJobLimits environment{};
  SelfPlayRecordingConfig recording{};
};
enum class SelfPlayJobWorldPhase : std::uint8_t {
  PendingReset,
  Resetting,
  AwaitingPolicy,
  Inferring,
  ReadyStep,
  Stepping,
  Completed,
  Truncated,
  Failed,
  Cancelling,
  Cancelled
};
enum class SelfPlayJobWorldError : std::uint8_t {
  None,
  Environment,
  PolicyInvalid,
  PolicyUnavailable,
  Cancelled,
  RecordingCapacity
};
struct SelfPlayJobWorldSnapshot final {
  SelfPlayWorldId id{};
  std::uint64_t seed{}, epoch{1};
  SelfPlayJobWorldPhase phase{SelfPlayJobWorldPhase::PendingReset};
  SelfPlayJobWorldError error{SelfPlayJobWorldError::None};
  SelfPlayJobError environment_error{SelfPlayJobError::None};
  std::optional<std::uint64_t> frame_source_tick, policy_source_tick;
  std::optional<SelfPlayFrame> frame;
};
struct SelfPlayOrchestrationStats final {
  std::size_t registered_worlds{}, inflight_jobs{}, terminal_worlds{};
  std::size_t serviced_last_tick{}, submitted_last_tick{}, collected_last_tick{};
  std::optional<std::uint64_t> last_tick;
};

// Caller-thread-only, externally serialized, non-reentrant; owns independent worlds.
// Each world has its own owned synchronous policy provider and environment job adapter.
// The pool outlives calls; the host drains all work before unloading provider/environment/AI code.
class NEXORA_AI_API SelfPlayJobOrchestrator final {
public:
  explicit SelfPlayJobOrchestrator(core::JobSystem &jobs, SelfPlayOrchestrationConfig config = {});
  ~SelfPlayJobOrchestrator();
  SelfPlayJobOrchestrator(const SelfPlayJobOrchestrator &) = delete;
  SelfPlayJobOrchestrator &operator=(const SelfPlayJobOrchestrator &) = delete;
  // Candidates are consumed on rejection/exception; failed admission preserves IDs and
  // registrations. Provider identity getters retain JobPolicyRuntime's caller/worker contract;
  // Evaluate is worker-only.
  [[nodiscard]] std::optional<SelfPlayWorldId>
  AddWorld(std::unique_ptr<ISelfPlayEnvironment> environment,
           std::unique_ptr<IPolicyRuntime> policy);
  // Explicit reuse of a terminal, quiescent world after all experiences have been consumed.
  // Epoch must exceed the world's episode and policy invalidation fence; UINT64_MAX is reserved
  // for invalidation. Retains world/provider/environment and all accepted clocks. No allocation,
  // callbacks, submission, automatic reset or policy-private state reset occurs here.
  bool BeginEpisode(SelfPlayWorldId world, std::uint64_t seed, std::uint64_t epoch);
  // Same admission fences, with an explicitly owned replacement policy. The supplied candidate is
  // consumed on every outcome. Binding may allocate; rejection/exception preserves the old binding
  // and snapshot. Candidate identity getters/destruction retain the provider contract; admission
  // never evaluates a policy, resets the environment or submits work. Candidate/session creation
  // and synchronous provider destruction costs remain the host's responsibility.
  bool BeginEpisode(SelfPlayWorldId world, std::uint64_t seed, std::uint64_t epoch,
                    std::unique_ptr<IPolicyRuntime> policy);
  // Consume a strictly newer host tick before service. No wait, fallback, automatic reset or
  // replay. Exceptions can leave prior phase/job publications; inspect snapshots and use a later
  // tick.
  bool Tick(std::uint64_t tick);
  // Suppress outputs immediately; retain registration and actual work charges through retirement.
  bool Cancel(SelfPlayWorldId world);
  bool Retire(SelfPlayWorldId world);
  [[nodiscard]] std::optional<SelfPlayJobWorldSnapshot> Snapshot(SelfPlayWorldId world) const;
  // Opt-in, one owning reset/step record per world. Unconsumed data pauses new work and terminal
  // retirement; cancellation discards it. Taking data does not advance the simulation clock.
  [[nodiscard]] std::optional<SelfPlayExperience> TakeExperience(SelfPlayWorldId world);
  [[nodiscard]] SelfPlayOrchestrationStats Stats() const noexcept;

private:
  struct Implementation;
  std::unique_ptr<Implementation> implementation_;
};
} // namespace nexora::ai
