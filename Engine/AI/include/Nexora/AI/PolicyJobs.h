#pragma once

#include "Nexora/AI/AI.h"

namespace nexora::ai {

struct PolicyJobConfig final {
  std::size_t max_batch{128};
  std::size_t max_dimensions{256};
  std::size_t max_retired{2};
  std::uint64_t max_result_lag_ticks{2};
};
struct PolicyJobStats final {
  std::uint64_t submitted{}, coalesced{}, published{}, cancellation_requests{};
  std::uint64_t discarded{}, failures{}, unavailable_submissions{};
  std::size_t max_retired{};
};

// Caller-owned nonblocking adapter over an exclusively owned synchronous policy provider.
// The pool must outlive all adapter calls. Workers capture model/snapshot/result ownership,
// never this object. No Wait in evaluation, reset, model replacement or destruction.
class NEXORA_AI_API JobPolicyRuntime final : public IPolicyRuntime {
public:
  explicit JobPolicyRuntime(core::JobSystem &jobs, PolicyJobConfig config = {});
  ~JobPolicyRuntime() override;
  JobPolicyRuntime(const JobPolicyRuntime &) = delete;
  JobPolicyRuntime &operator=(const JobPolicyRuntime &) = delete;
  // Failed admission preserves the live binding but consumes/destroys the supplied candidate.
  bool Bind(std::unique_ptr<IPolicyRuntime> provider, std::uint64_t epoch);
  // Cancel/drop this epoch's work and invalidate common caches without rewinding accepted ticks.
  bool Reset(std::uint64_t epoch);
  // Nonblocking release of terminal cancelled/replaced work; never evaluates or changes epochs.
  // Returns the released count; same-pool workers refuse with zero and preserve all work.
  std::size_t ReapRetired();
  [[nodiscard]] const char *PolicyId() const noexcept override;
  [[nodiscard]] std::uint64_t PolicyVersion() const noexcept override;
  // A clock is mandatory for this adapter: legacy unstamped Evaluate returns Invalid.
  PolicyEvaluationStatus Evaluate(std::span<const PolicyObservation> observations,
                                  std::vector<AIAction> &actions) override;
  PolicyEvaluation EvaluateAt(std::span<const PolicyObservation> observations, std::uint64_t tick,
                              std::vector<AIAction> &actions) override;
  [[nodiscard]] std::size_t ActiveCount() const noexcept;
  [[nodiscard]] std::size_t PendingCount() const noexcept;
  [[nodiscard]] std::size_t RetiredCount() const noexcept;
  [[nodiscard]] std::uint64_t Epoch() const noexcept;
  [[nodiscard]] std::optional<std::uint64_t> LastTick() const noexcept;
  [[nodiscard]] const PolicyJobStats &Stats() const noexcept;

private:
  struct Implementation;
  std::unique_ptr<Implementation> implementation_;
};
} // namespace nexora::ai
