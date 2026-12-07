#include "Nexora/AI/SelfPlayOrchestration.h"
#include "Nexora/AI/PolicyJobs.h"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace nexora::ai {
namespace {
bool Terminal(SelfPlayJobWorldPhase phase) {
  return phase == SelfPlayJobWorldPhase::Completed || phase == SelfPlayJobWorldPhase::Truncated ||
         phase == SelfPlayJobWorldPhase::Failed || phase == SelfPlayJobWorldPhase::Cancelled;
}
std::uint64_t Mix(std::uint64_t value) noexcept {
  value += 0x9e3779b97f4a7c15ULL;
  value = (value ^ (value >> 30U)) * 0xbf58476d1ce4e5b9ULL;
  value = (value ^ (value >> 27U)) * 0x94d049bb133111ebULL;
  return value ^ (value >> 31U);
}
bool Valid(SelfPlayOrchestrationConfig c) {
  const auto &e = c.environment;
  return c.maximum_worlds && c.maximum_worlds <= 64 && c.worlds_per_tick &&
         c.worlds_per_tick <= c.maximum_worlds && c.maximum_inflight_jobs &&
         c.maximum_inflight_jobs <= c.maximum_worlds && e.maximum_agents &&
         e.maximum_agents <= 1024 && e.maximum_dimensions && e.maximum_dimensions <= 256 &&
         e.maximum_frame_bytes && e.maximum_frame_bytes <= 4U * 1024U * 1024U && e.maximum_steps &&
         e.maximum_steps <= 1000000 &&
         (!c.recording.enabled ||
          (c.recording.maximum_experience_bytes &&
           c.recording.maximum_experience_bytes <= SelfPlayExperienceMaximumBytes));
}
PolicyJobConfig PolicyConfig(SelfPlayJobLimits limits) {
  return {limits.maximum_agents, limits.maximum_dimensions, 1, 0};
}
} // namespace

struct SelfPlayJobOrchestrator::Implementation final {
  struct Slot final {
    SelfPlayJobWorldSnapshot snapshot;
    SelfPlayEnvironmentJobs environment;
    JobPolicyRuntime policy;
    std::vector<AIAction> actions;
    std::optional<std::uint64_t> decision_tick;
    std::optional<SelfPlayJobResult> collected;
    std::optional<SelfPlayExperience> experience;
    Slot(core::JobSystem &jobs, SelfPlayWorldId id, std::uint64_t seed,
         std::unique_ptr<ISelfPlayEnvironment> env, SelfPlayJobLimits limits)
        : environment(jobs, std::move(env), limits), policy(jobs, PolicyConfig(limits)) {
      snapshot.id = id;
      snapshot.seed = seed;
    }
    std::size_t Charged() const noexcept {
      return std::size_t(environment.HasPending()) + policy.ActiveCount() + policy.RetiredCount();
    }
    void ClearOutput() noexcept {
      actions.clear();
      decision_tick.reset();
      snapshot.frame.reset();
      snapshot.frame_source_tick.reset();
      snapshot.policy_source_tick.reset();
      collected.reset();
      experience.reset();
    }
    void Fail(SelfPlayJobWorldError error,
              SelfPlayJobError environment_error = SelfPlayJobError::None) {
      // Only called after collection or failed dispatch: no active policy or environment work.
      policy.Reset(snapshot.epoch + 1);
      ClearOutput();
      snapshot.error = error;
      snapshot.environment_error = environment_error;
      snapshot.phase = SelfPlayJobWorldPhase::Failed;
    }
  };
  static_assert(std::is_nothrow_move_assignable_v<std::optional<SelfPlayFrame>>);
  static_assert(std::is_nothrow_move_assignable_v<std::optional<SelfPlayJobResult>>);
  static_assert(std::is_nothrow_move_constructible_v<SelfPlayExperience>);
  core::JobSystem &jobs;
  const SelfPlayOrchestrationConfig config;
  std::vector<std::unique_ptr<Slot>> slots;
  SelfPlayWorldId next_id{1};
  std::size_t next_slot{};
  SelfPlayOrchestrationStats stats;
  Implementation(core::JobSystem &pool, SelfPlayOrchestrationConfig c) : jobs(pool), config(c) {
    if (jobs.IsWorkerThread() || !Valid(config))
      throw std::invalid_argument("invalid self-play orchestration bounds or caller");
    slots.reserve(config.maximum_worlds);
  }
  auto Find(SelfPlayWorldId id) const {
    return std::find_if(slots.begin(), slots.end(),
                        [id](const auto &s) { return s->snapshot.id == id; });
  }
  std::size_t Charged() const noexcept {
    std::size_t count = 0;
    for (const auto &slot : slots)
      count += slot->Charged();
    return count;
  }
  void PublishRecorded(Slot &slot) {
    auto &s = slot.snapshot;
    const auto &result = slot.collected;
    if (!result || result->error != SelfPlayJobError::None || !result->frame) {
      slot.Fail(SelfPlayJobWorldError::Environment,
                result ? result->error : SelfPlayJobError::WorkerFailed);
      return;
    }
    // All fallible copying/validation precedes event and snapshot publication. The actual
    // collected result and applied actions remain owned by the slot through exceptions.
    SelfPlayExperience experience;
    experience.operation = result->operation;
    experience.world = s.id;
    experience.epoch = result->epoch;
    experience.seed = s.seed;
    experience.policy_id = slot.policy.PolicyId();
    experience.policy_version = slot.policy.PolicyVersion();
    experience.environment_source_tick = result->source_tick;
    experience.after = *result->frame;
    experience.truncated = !experience.after.done && slot.environment.NeedsReset();
    if (result->operation == SelfPlayJobOperation::Step) {
      experience.observation_source_tick = s.frame_source_tick;
      experience.policy_source_tick = s.policy_source_tick;
      experience.before = s.frame->observations;
      experience.actions = slot.actions;
    }
    const auto bytes = SelfPlayExperienceEncodedSize(experience);
    if (!bytes || *bytes > config.recording.maximum_experience_bytes) {
      slot.Fail(SelfPlayJobWorldError::RecordingCapacity);
      return;
    }
    slot.experience.emplace(std::move(experience));
    s.frame = std::move(slot.collected->frame);
    s.frame_source_tick = result->source_tick;
    slot.collected.reset();
    slot.decision_tick.reset();
    slot.actions.clear();
    if (s.frame->done || slot.environment.NeedsReset()) {
      s.phase = s.frame->done ? SelfPlayJobWorldPhase::Completed : SelfPlayJobWorldPhase::Truncated;
      slot.policy.Reset(s.epoch + 1);
    } else
      s.phase = SelfPlayJobWorldPhase::AwaitingPolicy;
  }
  void Service(Slot &slot, std::uint64_t now) {
    if (config.recording.enabled && slot.experience)
      return;
    auto &s = slot.snapshot;
    switch (s.phase) {
    case SelfPlayJobWorldPhase::PendingReset:
      if (Charged() < config.maximum_inflight_jobs &&
          slot.environment.BeginReset(s.seed, s.epoch, now)) {
        s.phase = SelfPlayJobWorldPhase::Resetting;
        ++stats.submitted_last_tick;
      }
      return;
    case SelfPlayJobWorldPhase::Resetting:
    case SelfPlayJobWorldPhase::Stepping: {
      if (config.recording.enabled) {
        if (!slot.collected) {
          if (!slot.environment.Collect())
            return;
          ++stats.collected_last_tick;
          slot.collected = slot.environment.Take();
        }
        PublishRecorded(slot);
        return;
      }
      if (!slot.environment.Collect())
        return;
      ++stats.collected_last_tick;
      auto result = slot.environment.Take();
      if (!result || result->error != SelfPlayJobError::None || !result->frame) {
        slot.Fail(SelfPlayJobWorldError::Environment,
                  result ? result->error : SelfPlayJobError::WorkerFailed);
        return;
      }
      s.frame = std::move(result->frame);
      s.frame_source_tick = result->source_tick;
      slot.decision_tick.reset();
      slot.actions.clear();
      if (s.frame->done || slot.environment.NeedsReset()) {
        s.phase =
            s.frame->done ? SelfPlayJobWorldPhase::Completed : SelfPlayJobWorldPhase::Truncated;
        slot.policy.Reset(s.epoch + 1);
      } else
        s.phase = SelfPlayJobWorldPhase::AwaitingPolicy;
      return;
    }
    case SelfPlayJobWorldPhase::AwaitingPolicy:
    case SelfPlayJobWorldPhase::Inferring: {
      if (s.phase == SelfPlayJobWorldPhase::AwaitingPolicy &&
          Charged() >= config.maximum_inflight_jobs)
        return;
      if (!slot.decision_tick)
        slot.decision_tick = now;
      const auto active = slot.policy.ActiveCount();
      const auto submitted = slot.policy.Stats().submitted;
      const auto unavailable = slot.policy.Stats().unavailable_submissions;
      std::vector<AIAction> actions;
      const auto result =
          slot.policy.EvaluateAt(s.frame->observations, *slot.decision_tick, actions);
      stats.submitted_last_tick += std::size_t(slot.policy.Stats().submitted - submitted);
      stats.collected_last_tick += active && !slot.policy.ActiveCount() ? 1U : 0U;
      if (result.status == PolicyEvaluationStatus::Deferred && slot.policy.ActiveCount()) {
        s.phase = SelfPlayJobWorldPhase::Inferring;
      } else if (result.status == PolicyEvaluationStatus::Unavailable &&
                 slot.policy.Stats().unavailable_submissions != unavailable) {
        // The pool was unavailable. Keep the original observation/capture clock for retry.
        s.phase = SelfPlayJobWorldPhase::AwaitingPolicy;
      } else if (result.status == PolicyEvaluationStatus::Ready && result.epoch == s.epoch &&
                 result.source_tick == slot.decision_tick &&
                 actions.size() == s.frame->observations.size()) {
        slot.actions = std::move(actions);
        s.policy_source_tick = result.source_tick;
        s.phase = SelfPlayJobWorldPhase::ReadyStep;
      } else
        slot.Fail(result.status == PolicyEvaluationStatus::Unavailable
                      ? SelfPlayJobWorldError::PolicyUnavailable
                      : SelfPlayJobWorldError::PolicyInvalid);
      return;
    }
    case SelfPlayJobWorldPhase::ReadyStep:
      if (Charged() < config.maximum_inflight_jobs &&
          slot.environment.BeginStep(slot.actions, s.epoch, now)) {
        s.phase = SelfPlayJobWorldPhase::Stepping;
        ++stats.submitted_last_tick;
        if (!config.recording.enabled)
          slot.actions.clear();
      }
      return;
    case SelfPlayJobWorldPhase::Cancelling:
      if (slot.environment.Collect()) {
        (void)slot.environment.Take();
        ++stats.collected_last_tick;
      }
      stats.collected_last_tick += slot.policy.ReapRetired();
      if (!slot.Charged())
        s.phase = SelfPlayJobWorldPhase::Cancelled;
      return;
    default:
      return;
    }
  }
};

SelfPlayJobOrchestrator::SelfPlayJobOrchestrator(core::JobSystem &jobs,
                                                 SelfPlayOrchestrationConfig config)
    : implementation_(std::make_unique<Implementation>(jobs, config)) {}
SelfPlayJobOrchestrator::~SelfPlayJobOrchestrator() = default;
std::optional<SelfPlayWorldId>
SelfPlayJobOrchestrator::AddWorld(std::unique_ptr<ISelfPlayEnvironment> environment,
                                  std::unique_ptr<IPolicyRuntime> policy) {
  auto &s = *implementation_;
  if (s.jobs.IsWorkerThread() || !environment || !policy ||
      s.slots.size() == s.config.maximum_worlds || !s.next_id)
    return {};
  auto candidate = std::make_unique<Implementation::Slot>(
      s.jobs, s.next_id, Mix(Mix(s.config.base_seed) + s.next_id), std::move(environment),
      s.config.environment);
  if (!candidate->policy.Bind(std::move(policy), 1))
    return {};
  const auto id = s.next_id;
  s.slots.push_back(std::move(candidate));
  ++s.next_id;
  return id;
}
bool SelfPlayJobOrchestrator::BeginEpisode(SelfPlayWorldId id, std::uint64_t seed,
                                           std::uint64_t epoch) {
  auto &s = *implementation_;
  if (s.jobs.IsWorkerThread() || !epoch || epoch == std::numeric_limits<std::uint64_t>::max() ||
      s.stats.last_tick == std::numeric_limits<std::uint64_t>::max())
    return false;
  const auto found = s.Find(id);
  if (found == s.slots.end())
    return false;
  auto &slot = **found;
  if (!Terminal(slot.snapshot.phase) || slot.Charged() || slot.experience || slot.collected ||
      epoch <= slot.snapshot.epoch || epoch <= slot.policy.Epoch())
    return false;
  // Quiescence makes policy reset nonallocating and callback-free. Publish only after admission;
  // environment reset runs later under the existing strict host/submission clock and job budgets.
  if (!slot.policy.Reset(epoch))
    return false;
  slot.ClearOutput();
  slot.snapshot.seed = seed;
  slot.snapshot.epoch = epoch;
  slot.snapshot.error = SelfPlayJobWorldError::None;
  slot.snapshot.environment_error = SelfPlayJobError::None;
  slot.snapshot.phase = SelfPlayJobWorldPhase::PendingReset;
  return true;
}
bool SelfPlayJobOrchestrator::BeginEpisode(SelfPlayWorldId id, std::uint64_t seed,
                                           std::uint64_t epoch,
                                           std::unique_ptr<IPolicyRuntime> policy) {
  auto &s = *implementation_;
  if (s.jobs.IsWorkerThread() || !policy || !epoch ||
      epoch == std::numeric_limits<std::uint64_t>::max() ||
      s.stats.last_tick == std::numeric_limits<std::uint64_t>::max())
    return false;
  const auto found = s.Find(id);
  if (found == s.slots.end())
    return false;
  auto &slot = **found;
  if (!Terminal(slot.snapshot.phase) || slot.Charged() || slot.experience || slot.collected ||
      epoch <= slot.snapshot.epoch || epoch <= slot.policy.Epoch())
    return false;
  // Bind stages identity and ownership before changing the live model. The quiescent old model
  // and complete world snapshot survive failure; all subsequent publication is nonthrowing.
  if (!slot.policy.Bind(std::move(policy), epoch))
    return false;
  slot.ClearOutput();
  slot.snapshot.seed = seed;
  slot.snapshot.epoch = epoch;
  slot.snapshot.error = SelfPlayJobWorldError::None;
  slot.snapshot.environment_error = SelfPlayJobError::None;
  slot.snapshot.phase = SelfPlayJobWorldPhase::PendingReset;
  return true;
}
bool SelfPlayJobOrchestrator::Tick(std::uint64_t tick) {
  auto &s = *implementation_;
  if (s.jobs.IsWorkerThread() || (s.stats.last_tick && tick <= *s.stats.last_tick))
    return false;
  s.stats.last_tick = tick;
  s.stats.serviced_last_tick = s.stats.submitted_last_tick = s.stats.collected_last_tick = 0;
  std::size_t scanned = 0;
  while (scanned < s.slots.size() && s.stats.serviced_last_tick < s.config.worlds_per_tick) {
    auto &slot = *s.slots[s.next_slot];
    s.next_slot = (s.next_slot + 1) % s.slots.size();
    ++scanned;
    if (Terminal(slot.snapshot.phase))
      continue;
    ++s.stats.serviced_last_tick;
    s.Service(slot, tick);
  }
  return true;
}
bool SelfPlayJobOrchestrator::Cancel(SelfPlayWorldId id) {
  auto &s = *implementation_;
  if (s.jobs.IsWorkerThread())
    return false;
  const auto found = s.Find(id);
  if (found == s.slots.end() || Terminal((*found)->snapshot.phase))
    return false;
  auto &slot = **found;
  if (slot.snapshot.phase == SelfPlayJobWorldPhase::Cancelling)
    return true;
  if (!slot.policy.Reset(slot.snapshot.epoch + 1))
    return false;
  slot.environment.Cancel();
  slot.ClearOutput();
  slot.snapshot.error = SelfPlayJobWorldError::Cancelled;
  slot.snapshot.environment_error = SelfPlayJobError::Cancelled;
  slot.snapshot.phase = SelfPlayJobWorldPhase::Cancelling;
  return true;
}
bool SelfPlayJobOrchestrator::Retire(SelfPlayWorldId id) {
  auto &s = *implementation_;
  if (s.jobs.IsWorkerThread())
    return false;
  const auto found = s.Find(id);
  if (found == s.slots.end() || !Terminal((*found)->snapshot.phase) || (*found)->Charged() ||
      (*found)->experience || (*found)->collected)
    return false;
  const auto index = std::size_t(std::distance(s.slots.cbegin(), found));
  s.slots.erase(found);
  if (s.slots.empty())
    s.next_slot = 0;
  else {
    if (index < s.next_slot)
      --s.next_slot;
    s.next_slot %= s.slots.size();
  }
  return true;
}
std::optional<SelfPlayJobWorldSnapshot>
SelfPlayJobOrchestrator::Snapshot(SelfPlayWorldId id) const {
  const auto &s = *implementation_;
  if (s.jobs.IsWorkerThread())
    return {};
  const auto found = s.Find(id);
  return found == s.slots.end() ? std::nullopt
                                : std::optional<SelfPlayJobWorldSnapshot>{(*found)->snapshot};
}
SelfPlayOrchestrationStats SelfPlayJobOrchestrator::Stats() const noexcept {
  const auto &s = *implementation_;
  auto result = s.stats;
  result.registered_worlds = s.slots.size();
  result.inflight_jobs = s.Charged();
  for (const auto &slot : s.slots)
    result.terminal_worlds += Terminal(slot->snapshot.phase) ? 1U : 0U;
  return result;
}
std::optional<SelfPlayExperience> SelfPlayJobOrchestrator::TakeExperience(SelfPlayWorldId id) {
  auto &s = *implementation_;
  if (s.jobs.IsWorkerThread())
    return {};
  const auto found = s.Find(id);
  if (found == s.slots.end() || !(*found)->experience)
    return {};
  auto output = std::move((*found)->experience);
  (*found)->experience.reset();
  return output;
}
} // namespace nexora::ai
