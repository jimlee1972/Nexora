#include "Nexora/AI/SelfPlayJobs.h"
#include "PolicyInternal.h"

#include <cmath>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace nexora::ai {
namespace {
bool ValidLimits(SelfPlayJobLimits limits) {
  return limits.maximum_agents && limits.maximum_agents <= 1024 && limits.maximum_dimensions &&
         limits.maximum_dimensions <= 256 && limits.maximum_frame_bytes &&
         limits.maximum_frame_bytes <= 4U * 1024U * 1024U && limits.maximum_steps &&
         limits.maximum_steps <= 1000000;
}
SelfPlayJobError Validate(const SelfPlayFrame &frame, std::uint64_t expected_step,
                          SelfPlayJobLimits limits) {
  if (frame.step != expected_step || (!frame.done && frame.observations.empty()) ||
      frame.rewards.size() != frame.observations.size())
    return SelfPlayJobError::InvalidOutput;
  if (frame.observations.size() > limits.maximum_agents)
    return SelfPlayJobError::Capacity;
  std::size_t bytes = frame.rewards.size() * sizeof(double);
  for (std::size_t i = 0; i < frame.observations.size(); ++i) {
    const auto &row = frame.observations[i];
    if (!row.agent || row.values.empty() || !std::isfinite(frame.rewards[i]))
      return SelfPlayJobError::InvalidOutput;
    if (row.values.size() > limits.maximum_dimensions)
      return SelfPlayJobError::Capacity;
    for (std::size_t j = 0; j < i; ++j)
      if (row.agent == frame.observations[j].agent)
        return SelfPlayJobError::InvalidOutput;
    for (float value : row.values)
      if (!std::isfinite(value))
        return SelfPlayJobError::InvalidOutput;
    bytes += sizeof(AgentId) + row.values.size() * sizeof(float);
  }
  return bytes <= limits.maximum_frame_bytes ? SelfPlayJobError::None : SelfPlayJobError::Capacity;
}
bool Terminal(core::JobStatus status) {
  return status != core::JobStatus::Queued && status != core::JobStatus::Running;
}
} // namespace

struct SelfPlayEnvironmentJobs::Implementation final {
  struct World final {
    std::unique_ptr<ISelfPlayEnvironment> environment;
    SelfPlayBridge bridge;
    explicit World(std::unique_ptr<ISelfPlayEnvironment> value)
        : environment(std::move(value)), bridge(*environment) {}
  };
  struct Ticket final {
    SelfPlayJobOperation operation{};
    std::uint64_t epoch{}, tick{}, seed{}, expected_step{};
    std::vector<AIAction> actions;
    SelfPlayJobError error{SelfPlayJobError::WorkerFailed};
    std::optional<SelfPlayFrame> frame;
  };
  struct Work final {
    std::shared_ptr<Ticket> ticket;
    core::CancellationSource cancellation;
    core::JobHandle job;
    bool cancelled{};
  };
  static_assert(std::is_nothrow_move_constructible_v<Work>);
  static_assert(std::is_nothrow_move_constructible_v<std::optional<SelfPlayJobResult>>);
  static_assert(std::is_nothrow_move_assignable_v<std::optional<SelfPlayJobResult>>);
  core::JobSystem &jobs;
  const SelfPlayJobLimits limits;
  std::shared_ptr<World> world;
  std::optional<Work> active;
  std::optional<SelfPlayJobResult> ready;
  std::uint64_t epoch{}, step{};
  std::optional<std::uint64_t> tick;
  std::size_t rows{};
  bool needs_reset{true};

  Implementation(core::JobSystem &pool, std::unique_ptr<ISelfPlayEnvironment> environment,
                 SelfPlayJobLimits config)
      : jobs(pool), limits(config) {
    if (!environment || !ValidLimits(limits) || jobs.IsWorkerThread())
      throw std::invalid_argument("invalid self-play job environment, bounds or caller");
    world = std::make_shared<World>(std::move(environment));
  }
  ~Implementation() {
    if (active)
      active->cancellation.Cancel();
  }
  bool Submit(SelfPlayJobOperation operation, std::uint64_t seed, std::uint64_t next_epoch,
              std::uint64_t now, std::span<const AIAction> actions) {
    if (jobs.IsWorkerThread() || active || ready || (tick && now <= *tick))
      return false;
    if (operation == SelfPlayJobOperation::Reset) {
      if (!next_epoch || next_epoch <= epoch)
        return false;
    } else if (needs_reset || next_epoch != epoch || actions.size() != rows ||
               !detail::ValidPolicyActions(actions))
      return false;
    Work work;
    work.ticket = std::make_shared<Ticket>();
    auto &input = *work.ticket;
    input.operation = operation;
    input.epoch = next_epoch;
    input.tick = now;
    input.seed = seed;
    input.expected_step = operation == SelfPlayJobOperation::Reset ? 0 : step + 1;
    input.actions.assign(actions.begin(), actions.end());
    core::JobDescriptor descriptor;
    descriptor.debug_name = "AI.SelfPlayEnvironment";
    descriptor.cancellation = work.cancellation.Token();
    descriptor.function = [owned = world, ticket = work.ticket,
                           config = limits](const core::CancellationToken &token) {
      if (token.IsCancellationRequested())
        return;
      auto frame = ticket->operation == SelfPlayJobOperation::Reset
                       ? owned->bridge.Reset(ticket->seed)
                       : owned->bridge.Step(ticket->actions);
      if (token.IsCancellationRequested()) {
        ticket->error = SelfPlayJobError::Cancelled;
        return;
      }
      if (!frame) {
        ticket->error = SelfPlayJobError::Environment;
        return;
      }
      ticket->error = Validate(*frame, ticket->expected_step, config);
      if (ticket->error == SelfPlayJobError::None)
        ticket->frame = std::move(frame);
    };
    try {
      work.job = jobs.Submit(std::move(descriptor));
    } catch (const std::logic_error &) {
      return false;
    }
    // No throwing owner publication after a successful Core submission.
    active.emplace(std::move(work));
    epoch = next_epoch;
    tick = now;
    needs_reset = true;
    return true;
  }
};

SelfPlayEnvironmentJobs::SelfPlayEnvironmentJobs(core::JobSystem &jobs,
                                                 std::unique_ptr<ISelfPlayEnvironment> environment,
                                                 SelfPlayJobLimits limits)
    : implementation_(std::make_unique<Implementation>(jobs, std::move(environment), limits)) {}
SelfPlayEnvironmentJobs::~SelfPlayEnvironmentJobs() = default;
bool SelfPlayEnvironmentJobs::BeginReset(std::uint64_t seed, std::uint64_t epoch,
                                         std::uint64_t tick) {
  return implementation_->Submit(SelfPlayJobOperation::Reset, seed, epoch, tick, {});
}
bool SelfPlayEnvironmentJobs::BeginStep(std::span<const AIAction> actions, std::uint64_t epoch,
                                        std::uint64_t tick) {
  return implementation_->Submit(SelfPlayJobOperation::Step, 0, epoch, tick, actions);
}
bool SelfPlayEnvironmentJobs::Collect() {
  auto &owner = *implementation_;
  if (owner.jobs.IsWorkerThread() || !owner.active || !Terminal(owner.active->job.Status()))
    return false;
  auto &work = *owner.active;
  const auto &input = *work.ticket;
  const auto status = work.job.Status();
  const auto error = work.cancelled || work.cancellation.Token().IsCancellationRequested() ||
                             status == core::JobStatus::Cancelled
                         ? SelfPlayJobError::Cancelled
                     : status == core::JobStatus::Failed ? SelfPlayJobError::WorkerFailed
                                                         : input.error;
  std::optional<SelfPlayJobResult> output{
      SelfPlayJobResult{input.operation, input.epoch, input.tick, error, {}}};
  if (error == SelfPlayJobError::None)
    output->frame = std::move(work.ticket->frame);
  owner.ready = std::move(output);
  owner.needs_reset = !owner.ready->frame || owner.ready->frame->done ||
                      owner.ready->frame->step >= owner.limits.maximum_steps;
  if (owner.ready->frame) {
    owner.rows = owner.ready->frame->observations.size();
    owner.step = owner.ready->frame->step;
  }
  owner.active.reset();
  return true;
}
std::optional<SelfPlayJobResult> SelfPlayEnvironmentJobs::Take() {
  auto &owner = *implementation_;
  if (owner.jobs.IsWorkerThread() || !owner.ready)
    return {};
  auto output = std::move(owner.ready);
  owner.ready.reset();
  return output;
}
bool SelfPlayEnvironmentJobs::Cancel() {
  auto &owner = *implementation_;
  if (owner.jobs.IsWorkerThread())
    return false;
  owner.needs_reset = true;
  if (owner.active) {
    owner.active->cancelled = true;
    owner.active->cancellation.Cancel();
  }
  if (owner.ready) {
    owner.ready->error = SelfPlayJobError::Cancelled;
    owner.ready->frame.reset();
  }
  return true;
}
bool SelfPlayEnvironmentJobs::HasPending() const noexcept {
  return implementation_->active.has_value();
}
bool SelfPlayEnvironmentJobs::HasReady() const noexcept {
  return implementation_->ready.has_value();
}
bool SelfPlayEnvironmentJobs::NeedsReset() const noexcept { return implementation_->needs_reset; }
std::uint64_t SelfPlayEnvironmentJobs::Epoch() const noexcept { return implementation_->epoch; }
std::optional<std::uint64_t> SelfPlayEnvironmentJobs::LastTick() const noexcept {
  return implementation_->tick;
}
} // namespace nexora::ai
