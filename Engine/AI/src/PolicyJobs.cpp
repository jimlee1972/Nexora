#include "Nexora/AI/PolicyJobs.h"
#include "PolicyInternal.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <unordered_set>

namespace nexora::ai {
namespace {
bool Terminal(core::JobStatus status) {
  return status != core::JobStatus::Queued && status != core::JobStatus::Running;
}
bool SameAgents(std::span<const PolicyObservation> a, std::span<const PolicyObservation> b) {
  if (a.size() != b.size())
    return false;
  for (std::size_t i = 0; i < a.size(); ++i)
    if (a[i].agent != b[i].agent)
      return false;
  return true;
}
bool SameInput(std::span<const PolicyObservation> a, std::span<const PolicyObservation> b) {
  if (!SameAgents(a, b))
    return false;
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (a[i].values.size() != b[i].values.size())
      return false;
    for (std::size_t j = 0; j < a[i].values.size(); ++j)
      if (std::bit_cast<std::uint32_t>(a[i].values[j]) !=
          std::bit_cast<std::uint32_t>(b[i].values[j]))
        return false;
  }
  return true;
}
} // namespace

struct JobPolicyRuntime::Implementation final {
  struct Model final {
    std::unique_ptr<IPolicyRuntime> provider;
    std::string id;
    std::uint64_t version{};
  };
  struct Snapshot final {
    std::vector<PolicyObservation> observations;
    std::uint64_t tick{}, epoch{}, serial{};
  };
  struct Ticket final {
    std::shared_ptr<const Snapshot> input;
    std::vector<AIAction> actions;
    PolicyEvaluationStatus status{PolicyEvaluationStatus::Unavailable};
    bool identity_matches{};
  };
  struct Work final {
    std::shared_ptr<Ticket> ticket;
    core::CancellationSource cancellation;
    core::JobHandle job;
    bool cancel_requested{};
  };
  core::JobSystem &jobs;
  const PolicyJobConfig config;
  std::shared_ptr<Model> model;
  std::optional<Work> active;
  std::vector<Work> retired;
  std::shared_ptr<const Snapshot> pending;
  std::uint64_t epoch{}, serial{};
  std::optional<std::uint64_t> tick, dispatch_tick;
  PolicyJobStats stats;

  Implementation(core::JobSystem &pool, PolicyJobConfig options) : jobs(pool), config(options) {
    if (config.max_batch == 0 || config.max_batch > 1024 || config.max_dimensions == 0 ||
        config.max_dimensions > 256 || config.max_retired == 0 || config.max_retired > 8)
      throw std::invalid_argument("invalid policy job bounds");
    retired.reserve(config.max_retired);
  }
  ~Implementation() {
    if (active)
      active->cancellation.Cancel();
    for (auto &work : retired)
      work.cancellation.Cancel();
  }
  void Cancel(Work &work) {
    if (!work.cancel_requested) {
      work.cancellation.Cancel();
      work.cancel_requested = true;
      ++stats.cancellation_requests;
    }
  }
  void Reap() {
    std::erase_if(retired, [](const auto &work) { return Terminal(work.job.Status()); });
  }
  bool CanReset() {
    Reap();
    return !active || Terminal(active->job.Status()) || retired.size() < config.max_retired;
  }
  void Clear() {
    if (active) {
      if (!Terminal(active->job.Status())) {
        Cancel(*active);
        retired.push_back(std::move(*active));
        stats.max_retired = std::max(stats.max_retired, retired.size());
      }
      active.reset();
    }
    pending.reset();
  }
  bool Valid(std::span<const PolicyObservation> observations) const {
    if (observations.size() > config.max_batch)
      return false;
    std::unordered_set<AgentId> agents;
    for (const auto &observation : observations) {
      if (!observation.agent || !agents.insert(observation.agent).second ||
          observation.values.empty() || observation.values.size() > config.max_dimensions)
        return false;
      for (float value : observation.values)
        if (!std::isfinite(value))
          return false;
    }
    return true;
  }
  bool Submit(std::uint64_t now) {
    if (!pending || active || dispatch_tick == now)
      return true;
    for (const auto &work : retired)
      if (work.ticket->input->serial == serial)
        return true;
    Work work;
    work.ticket = std::make_shared<Ticket>();
    work.ticket->input = pending;
    core::JobDescriptor descriptor;
    descriptor.debug_name = "AI.PolicyInference";
    descriptor.cancellation = work.cancellation.Token();
    descriptor.function = [owned = model,
                           result = work.ticket](const core::CancellationToken &token) {
      if (token.IsCancellationRequested())
        return;
      result->status = owned->provider->Evaluate(result->input->observations, result->actions);
      const auto *id = owned->provider->PolicyId();
      result->identity_matches =
          id && owned->id == id && owned->version == owned->provider->PolicyVersion();
    };
    try {
      work.job = jobs.Submit(std::move(descriptor));
    } catch (const std::logic_error &) {
      ++stats.unavailable_submissions;
      return false;
    }
    active = std::move(work);
    pending.reset();
    dispatch_tick = now;
    ++stats.submitted;
    return true;
  }
};

JobPolicyRuntime::JobPolicyRuntime(core::JobSystem &jobs, PolicyJobConfig config)
    : implementation_(std::make_unique<Implementation>(jobs, config)) {}
JobPolicyRuntime::~JobPolicyRuntime() = default;
bool JobPolicyRuntime::Bind(std::unique_ptr<IPolicyRuntime> provider, std::uint64_t epoch) {
  auto &s = *implementation_;
  if (s.jobs.IsWorkerThread() || !provider || epoch == 0 || epoch <= s.epoch ||
      s.serial == std::numeric_limits<std::uint64_t>::max())
    return false;
  const auto *id = provider->PolicyId();
  const auto version = provider->PolicyVersion();
  if (!id || !*id || !version)
    return false;
  std::string identity(id);
  if (identity.size() > 128)
    return false;
  auto model = std::make_shared<Implementation::Model>();
  model->id = std::move(identity);
  model->version = version;
  model->provider = std::move(provider);
  if (!s.CanReset())
    return false;
  s.Clear();
  s.model = std::move(model);
  s.epoch = epoch;
  ++s.serial;
  return true;
}
bool JobPolicyRuntime::Reset(std::uint64_t epoch) {
  auto &s = *implementation_;
  if (s.jobs.IsWorkerThread() || !s.model || epoch == 0 || epoch <= s.epoch || !s.CanReset())
    return false;
  s.Clear();
  s.epoch = epoch;
  return true;
}
const char *JobPolicyRuntime::PolicyId() const noexcept {
  return implementation_->model ? implementation_->model->id.c_str() : "";
}
std::size_t JobPolicyRuntime::ReapRetired() {
  auto &s = *implementation_;
  if (s.jobs.IsWorkerThread())
    return 0;
  const auto before = s.retired.size();
  s.Reap();
  return before - s.retired.size();
}
std::uint64_t JobPolicyRuntime::PolicyVersion() const noexcept {
  return implementation_->model ? implementation_->model->version : 0;
}
PolicyEvaluationStatus JobPolicyRuntime::Evaluate(std::span<const PolicyObservation>,
                                                  std::vector<AIAction> &) {
  return PolicyEvaluationStatus::Invalid;
}
PolicyEvaluation JobPolicyRuntime::EvaluateAt(std::span<const PolicyObservation> observations,
                                              std::uint64_t now, std::vector<AIAction> &actions) {
  auto &s = *implementation_;
  if (s.jobs.IsWorkerThread())
    return {PolicyEvaluationStatus::Invalid};
  if (!s.model)
    return {PolicyEvaluationStatus::Unavailable};
  if ((s.tick && now < *s.tick) || !s.Valid(observations))
    return {PolicyEvaluationStatus::Invalid, std::nullopt, s.epoch};
  auto snapshot = std::make_shared<Implementation::Snapshot>();
  snapshot->observations.assign(observations.begin(), observations.end());
  snapshot->tick = now;
  snapshot->epoch = s.epoch;
  snapshot->serial = s.serial;
  s.tick = now;
  s.Reap();
  if (s.pending)
    ++s.stats.coalesced;
  s.pending = snapshot;
  PolicyEvaluation result{PolicyEvaluationStatus::Deferred, std::nullopt, s.epoch};
  if (s.active) {
    auto status = s.active->job.Status();
    const auto &input = *s.active->ticket->input;
    if (!Terminal(status)) {
      if (!SameAgents(input.observations, observations) ||
          now - input.tick > s.config.max_result_lag_ticks ||
          (status == core::JobStatus::Queued &&
           (now != input.tick || !SameInput(input.observations, observations))))
        s.Cancel(*s.active);
    } else {
      auto work = std::move(*s.active);
      s.active.reset();
      if (work.cancel_requested || status == core::JobStatus::Cancelled || input.epoch != s.epoch ||
          input.serial != s.serial || !SameAgents(input.observations, observations) ||
          now - input.tick > s.config.max_result_lag_ticks)
        ++s.stats.discarded;
      else if (status == core::JobStatus::Failed) {
        ++s.stats.failures;
        result.status = PolicyEvaluationStatus::Unavailable;
      } else {
        result.status = work.ticket->status;
        if (result.status == PolicyEvaluationStatus::Ready && work.ticket->identity_matches &&
            work.ticket->actions.size() == observations.size() &&
            detail::ValidPolicyActions(work.ticket->actions)) {
          actions.swap(work.ticket->actions);
          ++s.stats.published;
          return {PolicyEvaluationStatus::Ready, input.tick, s.epoch};
        }
        if (result.status == PolicyEvaluationStatus::Ready || !work.ticket->identity_matches ||
            result.status > PolicyEvaluationStatus::Invalid)
          result.status = PolicyEvaluationStatus::Invalid;
        if (result.status == PolicyEvaluationStatus::Unavailable ||
            result.status == PolicyEvaluationStatus::Invalid)
          ++s.stats.failures;
      }
    }
  }
  if (observations.empty()) {
    s.pending.reset();
    std::vector<AIAction>{}.swap(actions);
    ++s.stats.published;
    return {PolicyEvaluationStatus::Ready, now, s.epoch};
  }
  if (!s.Submit(now))
    result.status = PolicyEvaluationStatus::Unavailable;
  return result;
}
std::size_t JobPolicyRuntime::ActiveCount() const noexcept {
  return implementation_->active ? 1 : 0;
}
std::size_t JobPolicyRuntime::PendingCount() const noexcept {
  return implementation_->pending ? 1 : 0;
}
std::size_t JobPolicyRuntime::RetiredCount() const noexcept {
  return implementation_->retired.size();
}
std::uint64_t JobPolicyRuntime::Epoch() const noexcept { return implementation_->epoch; }
std::optional<std::uint64_t> JobPolicyRuntime::LastTick() const noexcept {
  return implementation_->tick;
}
const PolicyJobStats &JobPolicyRuntime::Stats() const noexcept { return implementation_->stats; }
} // namespace nexora::ai
