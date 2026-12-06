#include "Nexora/AI/SelfPlayJobs.h"
#ifdef NEXORA_TEST_SELF_PLAY_ONNX
#include "Nexora/AI/PolicyJobs.h"
#include "Nexora/AIInference/OnnxPolicyRuntime.h"
#endif
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <limits>
#include <new>
#include <stdexcept>
#include <string_view>
#include <thread>

// Only the submitting thread is faulted; workers may allocate their own frames.
namespace {
thread_local long fail_after = -1;
}
#if defined(__GNUC__)
__attribute__((visibility("default")))
#endif
void *operator new(std::size_t size) {
  if (fail_after == 0) {
    fail_after = -1;
    throw std::bad_alloc();
  }
  if (fail_after > 0)
    --fail_after;
  if (auto *p = std::malloc(size ? size : 1))
    return p;
  throw std::bad_alloc();
}
void *operator new[](std::size_t size) { return ::operator new(size); }
void operator delete(void *p) noexcept { std::free(p); }
void operator delete[](void *p) noexcept { std::free(p); }
void operator delete(void *p, std::size_t) noexcept { std::free(p); }
void operator delete[](void *p, std::size_t) noexcept { std::free(p); }

using namespace nexora::ai;
using nexora::core::JobSystem;
using namespace std::chrono_literals;
namespace {
void Require(bool ok, const char *message) {
  if (!ok)
    throw std::runtime_error(message);
}
struct Gate {
  std::promise<void> entered, release;
  std::shared_future<void> ready{entered.get_future().share()},
      released{release.get_future().share()};
  std::atomic<bool> opened{};
  void Open() {
    if (!opened.exchange(true))
      release.set_value();
  }
  void Block() {
    entered.set_value();
    Require(released.wait_for(8s) == std::future_status::ready, "worker gate deadline");
  }
  ~Gate() { Open(); }
};
struct ReleaseGuard {
  std::shared_ptr<Gate> gate;
  ~ReleaseGuard() { gate->Open(); }
};
void Started(const std::shared_ptr<Gate> &g) {
  Require(g->ready.wait_for(3s) == std::future_status::ready, "worker gate entered");
}
struct Probe {
  std::atomic<unsigned> alive{}, calls{}, caller_calls{}, resets{};
  std::atomic<std::uint64_t> seed{};
  const std::thread::id caller{std::this_thread::get_id()};
};
enum class Mode {
  Normal,
  ResetFalse,
  ApplyFalse,
  StepFalse,
  ThrowObserve,
  ThrowStep,
  Empty,
  Duplicate,
  Zero,
  NanObservation,
  ShortRewards,
  NanReward,
  EmptyDone
};
struct Environment final : ISelfPlayEnvironment {
  std::shared_ptr<Probe> probe;
  mutable std::shared_ptr<Gate> gate;
  Mode mode{};
  unsigned gate_stage{}, step{};
  std::array<int, 2> x{}, delta{};
  Environment(std::shared_ptr<Probe> p, Mode m = {}, std::shared_ptr<Gate> g = {},
              unsigned stage = 0)
      : probe(std::move(p)), gate(std::move(g)), mode(m), gate_stage(stage) {
    ++probe->alive;
  }
  ~Environment() override { --probe->alive; }
  void Call(unsigned stage) const {
    ++probe->calls;
    if (std::this_thread::get_id() == probe->caller)
      ++probe->caller_calls;
    if (gate && gate_stage == stage) {
      auto once = std::move(gate);
      once->Block();
    }
  }
  bool Reset(std::uint64_t seed) override {
    Call(0);
    ++probe->resets;
    probe->seed = seed;
    step = 0;
    x = {int(seed % 7) - 3, int((seed >> 3) % 7) - 3};
    delta = {};
    return mode != Mode::ResetFalse;
  }
  std::vector<PolicyObservation> Observe() const override {
    Call(1);
    if (mode == Mode::ThrowObserve)
      throw std::runtime_error("observe failed");
    if (mode == Mode::Empty || mode == Mode::EmptyDone)
      return {};
    std::vector<PolicyObservation> rows{{11, {float(x[0]), 1}}, {29, {float(x[1]), -1}}};
    if (mode == Mode::Duplicate)
      rows[1].agent = 11;
    if (mode == Mode::Zero)
      rows[0].agent = 0;
    if (mode == Mode::NanObservation)
      rows[1].values[1] = std::numeric_limits<float>::quiet_NaN();
    return rows;
  }
  bool ApplyActions(std::span<const AIAction> actions) override {
    Call(2);
    if (mode == Mode::ApplyFalse || actions.size() != 2)
      return false;
    for (unsigned i = 0; i < 2; ++i) {
      if (actions[i].action_id != 10 && actions[i].action_id != 20 && actions[i].action_id != 30)
        return false;
      // All common action fields participate, so the gated copy fixture detects shallow/stale data.
      delta[i] = actions[i].action_id == 20 ? 1 : actions[i].action_id == 30 ? -1 : 0;
      if (actions[i].character.flags == 17) {
        Require(actions[i].character ==
                    CharacterIntent{
                        {.25, .5, .75}, 2, {-.25, -.5, -.75}, CharacterMovementMode::Airborne, 17},
                "complete copied common action");
      }
    }
    return true;
  }
  bool StepSimulation() override {
    Call(3);
    x[0] += delta[0];
    x[1] += delta[1];
    ++step;
    if (mode == Mode::ThrowStep)
      throw std::runtime_error("step failed after mutation");
    return mode != Mode::StepFalse;
  }
  std::vector<double> Rewards() const override {
    Call(4);
    if (mode == Mode::EmptyDone)
      return {};
    std::vector<double> rewards{x[0] * .5 + step * .25, x[1] * .5 + step * .25};
    if (mode == Mode::ShortRewards)
      rewards.pop_back();
    if (mode == Mode::NanReward)
      rewards[1] = std::numeric_limits<double>::infinity();
    return rewards;
  }
  bool Done() const override {
    Call(5);
    return mode == Mode::EmptyDone || step >= 8;
  }
};
std::vector<AIAction> Actions(std::uint64_t seed, unsigned step) {
  return {{((seed ^ step) & 1) ? 20U : 30U, {}}, {((seed ^ step ^ 1) & 1) ? 20U : 30U, {}}};
}
// Host-only test synchronization; the production adapter never starts/stops/waits for the pool.
void Drain(JobSystem &jobs) {
  jobs.Stop();
  jobs.Start();
}
SelfPlayJobResult Finish(JobSystem &jobs, SelfPlayEnvironmentJobs &owner) {
  Drain(jobs);
  Require(owner.HasPending() && !owner.HasReady(), "terminal remains charged before collection");
  Require(owner.Collect() && !owner.Collect() && owner.HasReady(), "collect exactly once");
  Require(!owner.BeginReset(1, owner.Epoch() + 1, 9999999), "ready data charges slot");
  auto result = owner.Take();
  Require(result.has_value() && !owner.Take() && !owner.HasReady(), "owning result taken once");
  return std::move(*result);
}
void Equal(const SelfPlayFrame &a, const SelfPlayFrame &b) {
  Require(a.step == b.step && a.done == b.done && a.rewards == b.rewards &&
              a.observations.size() == b.observations.size(),
          "complete frame matches synchronous control");
  for (std::size_t i = 0; i < a.observations.size(); ++i)
    Require(a.observations[i].agent == b.observations[i].agent &&
                a.observations[i].values == b.observations[i].values,
            "ordered observations match control");
}
void Stamp(const SelfPlayJobResult &r, SelfPlayJobOperation op, std::uint64_t epoch,
           std::uint64_t tick, SelfPlayJobError error = SelfPlayJobError::None) {
  Require(r.operation == op && r.epoch == epoch && r.source_tick == tick && r.error == error &&
              r.frame.has_value() == (error == SelfPlayJobError::None),
          "operation epoch source-time error ownership");
}
void Model() {
  JobSystem jobs{2};
  jobs.Start();
  auto probe = std::make_shared<Probe>();
  std::optional<SelfPlayJobResult> retained;
  {
    SelfPlayEnvironmentJobs owner(jobs, std::make_unique<Environment>(probe));
    Environment control(std::make_shared<Probe>());
    SelfPlayBridge bridge(control);
    for (std::uint64_t n = 0; n < 256; ++n) {
      const auto seed = n == 255 ? UINT64_MAX : n * 7919;
      const auto epoch = n + 1, tick = n * 16;
      Require(owner.BeginReset(seed, epoch, tick), "reset submission");
      auto r = Finish(jobs, owner);
      Stamp(r, SelfPlayJobOperation::Reset, epoch, tick);
      Equal(*r.frame, *bridge.Reset(seed));
      Require(probe->seed == seed && !owner.NeedsReset(), "exact seed and usable frame");
      for (unsigned step = 1; step <= 8; ++step) {
        const auto actions = Actions(seed, step);
        Require(owner.BeginStep(actions, epoch, tick + step), "step submission");
        r = Finish(jobs, owner);
        Stamp(r, SelfPlayJobOperation::Step, epoch, tick + step);
        Equal(*r.frame, *bridge.Step(actions));
        Require(owner.NeedsReset() == (step == 8), "terminal reset requirement");
      }
      Require(!owner.BeginStep(Actions(seed, 9), epoch, tick + 9), "done cannot step");
      retained = std::move(r);
    }
  }
  Require(probe->alive == 0 && probe->caller_calls == 0 && retained->frame->step == 8,
          "worker-exclusive environment and owning data after teardown");

  // Independent sessions really enter two workers; a completed slot still prevents re-entry.
  auto g1 = std::make_shared<Gate>(), g2 = std::make_shared<Gate>();
  ReleaseGuard guard1{g1}, guard2{g2};
  SelfPlayEnvironmentJobs a(
      jobs, std::make_unique<Environment>(std::make_shared<Probe>(), Mode::Normal, g1));
  SelfPlayEnvironmentJobs b(
      jobs, std::make_unique<Environment>(std::make_shared<Probe>(), Mode::Normal, g2));
  Require(a.BeginReset(1, 1, 0) && b.BeginReset(2, 1, 0), "parallel admission");
  Started(g1);
  Started(g2);
  Require(!a.Collect() && !b.Collect(), "nonblocking running collection");
  g2->Open();
  const auto deadline = std::chrono::steady_clock::now() + 3s;
  while (!b.Collect() && std::chrono::steady_clock::now() < deadline)
    std::this_thread::yield();
  Require(b.HasReady() && a.HasPending() && !a.Collect(), "independent world progresses");
  auto result = b.Take();
  Require(result && result->frame, "parallel result");
  g1->Open();
  Finish(jobs, a);

  // Caller may destroy/mutate input while ApplyActions is gated, before the worker reads it.
  auto copied = std::make_shared<Gate>();
  ReleaseGuard copied_guard{copied};
  auto copy_probe = std::make_shared<Probe>();
  SelfPlayEnvironmentJobs copy(jobs,
                               std::make_unique<Environment>(copy_probe, Mode::Normal, copied, 2));
  Require(copy.BeginReset(0, 1, 0), "copy reset");
  auto initial = Finish(jobs, copy);
  {
    auto actions = Actions(0, 1);
    for (auto &action : actions)
      action.character = {
          {.25, .5, .75}, 2, {-.25, -.5, -.75}, CharacterMovementMode::Airborne, 17};
    Require(copy.BeginStep(actions, 1, 1), "copied actions submission");
    Started(copied);
    for (auto &action : actions)
      action = {999, {}};
  }
  copied->Open();
  auto next = Finish(jobs, copy);
  Require(next.error == SelfPlayJobError::None &&
              next.frame->observations[0].values[0] == initial.frame->observations[0].values[0] + 1,
          "deep copied actions preserve semantics");
  std::cout << "SELF_PLAY_JOBS_MODEL episodes256=1 steps2048=1 bridge_control=1 complete_frames=1 "
               "parallel_worlds=1 independent_progress=1 nonblocking=1 charged_terminal=1 "
               "charged_ready=1 "
               "copied_actions=1 worker_exclusive=1 seed64=1 source_time=1 owning_teardown=1 "
               "done_reset=1\n";
}
void CancellationAndLifetime() {
  JobSystem jobs{1};
  jobs.Start();
  auto blocker = std::make_shared<Gate>();
  ReleaseGuard guard{blocker};
  auto h = jobs.Submit({[blocker](const auto &) { blocker->Block(); },
                        nexora::core::JobPriority::Normal,
                        {},
                        "SelfPlayFixture.Blocker"});
  Started(blocker);
  auto probe = std::make_shared<Probe>();
  SelfPlayEnvironmentJobs queued(jobs, std::make_unique<Environment>(probe));
  Require(queued.BeginReset(1, 1, 0) && queued.Cancel() && queued.HasPending() && !queued.Collect(),
          "queued cancel stays charged");
  Require(!queued.BeginReset(2, 2, 1), "cancel cannot free active slot");
  blocker->Open();
  auto r = Finish(jobs, queued);
  Stamp(r, SelfPlayJobOperation::Reset, 1, 0, SelfPlayJobError::Cancelled);
  Require(probe->resets == 0 && queued.NeedsReset(), "queued cancellation skips environment");
  Require(queued.BeginReset(2, 2, 1), "fresh reset after cancellation");
  Drain(jobs);
  Require(queued.Cancel(), "completed uncollected cancellation");
  r = Finish(jobs, queued);
  Stamp(r, SelfPlayJobOperation::Reset, 2, 1, SelfPlayJobError::Cancelled);
  Require(queued.BeginReset(3, 3, 2), "ready cancellation reset");
  Drain(jobs);
  Require(queued.Collect() && queued.Cancel(), "cancel before take");
  r = *queued.Take();
  Stamp(r, SelfPlayJobOperation::Reset, 3, 2, SelfPlayJobError::Cancelled);
  for (auto mode : {Mode::Normal, Mode::ThrowStep}) {
    auto gate = std::make_shared<Gate>();
    ReleaseGuard running_guard{gate};
    auto state = std::make_shared<Probe>();
    SelfPlayEnvironmentJobs owner(jobs, std::make_unique<Environment>(state, mode, gate, 3));
    Require(owner.BeginReset(0, 1, 0), "running cancel setup");
    Finish(jobs, owner);
    Require(owner.BeginStep(Actions(0, 1), 1, 1), "running step");
    Started(gate);
    Require(owner.Cancel() && !owner.Collect(), "running cancel no wait");
    gate->Open();
    r = Finish(jobs, owner);
    Stamp(r, SelfPlayJobOperation::Step, 1, 1, SelfPlayJobError::Cancelled);
    Require(owner.NeedsReset() && !owner.BeginStep(Actions(0, 2), 1, 2) &&
                !owner.BeginReset(0, 1, 2),
            "no rollback; newer reset required");
    Require(owner.BeginReset(0, 2, 2), "new epoch recovers");
    Finish(jobs, owner);
  }
  auto gate = std::make_shared<Gate>();
  ReleaseGuard lifetime_guard{gate};
  auto state = std::make_shared<Probe>();
  {
    auto owner = std::make_unique<SelfPlayEnvironmentJobs>(
        jobs, std::make_unique<Environment>(state, Mode::Normal, gate));
    Require(owner->BeginReset(1, 1, 0), "lifetime reset");
    Started(gate);
    owner.reset();
    Require(state->alive == 1, "owner destruction does not wait or destroy running environment");
  }
  gate->Open();
  Drain(jobs);
  Require(state->alive == 0 && state->caller_calls == 0,
          "worker envelope owns environment through retirement");
  (void)h;
}
void Failure(Mode mode, SelfPlayJobError error, SelfPlayJobLimits limits = {}, bool step = false) {
  JobSystem jobs{1};
  jobs.Start();
  auto probe = std::make_shared<Probe>();
  SelfPlayEnvironmentJobs owner(jobs, std::make_unique<Environment>(probe, mode), limits);
  Require(owner.BeginReset(3, 1, 0), "failure reset submitted");
  auto result = Finish(jobs, owner);
  if (step) {
    Require(result.error == SelfPlayJobError::None && owner.BeginStep(Actions(3, 1), 1, 1),
            "failure step setup");
    result = Finish(jobs, owner);
  }
  Stamp(result, step ? SelfPlayJobOperation::Step : SelfPlayJobOperation::Reset, 1, step ? 1 : 0,
        error);
  Require(owner.NeedsReset() && !owner.BeginStep(Actions(3, 2), 1, 2) && !owner.BeginReset(3, 1, 2),
          "failed state requires newer reset");
  Require(probe->caller_calls == 0, "failure callbacks worker-only");
}
void Limits() {
  CancellationAndLifetime();
  Failure(Mode::ResetFalse, SelfPlayJobError::Environment);
  for (auto mode : {Mode::ApplyFalse, Mode::StepFalse})
    Failure(mode, SelfPlayJobError::Environment, {}, true);
  Failure(Mode::ThrowObserve, SelfPlayJobError::WorkerFailed);
  Failure(Mode::ThrowStep, SelfPlayJobError::WorkerFailed, {}, true);
  for (auto mode : {Mode::Empty, Mode::Duplicate, Mode::Zero, Mode::NanObservation,
                    Mode::ShortRewards, Mode::NanReward})
    Failure(mode, SelfPlayJobError::InvalidOutput);
  auto limits = SelfPlayJobLimits{};
  limits.maximum_agents = 1;
  Failure(Mode::Normal, SelfPlayJobError::Capacity, limits);
  limits = {};
  limits.maximum_dimensions = 1;
  Failure(Mode::Normal, SelfPlayJobError::Capacity, limits);
  limits = {};
  limits.maximum_frame_bytes = 47;
  Failure(Mode::Normal, SelfPlayJobError::Capacity, limits);
  JobSystem jobs{1};
  jobs.Start();
  for (unsigned field = 0; field < 9; ++field) {
    limits = {};
    if (field == 0)
      limits.maximum_agents = 0;
    if (field == 1)
      limits.maximum_agents = 1025;
    if (field == 2)
      limits.maximum_dimensions = 0;
    if (field == 3)
      limits.maximum_dimensions = 257;
    if (field == 4)
      limits.maximum_frame_bytes = 0;
    if (field == 5)
      limits.maximum_frame_bytes = 4U * 1024U * 1024U + 1;
    if (field == 6)
      limits.maximum_steps = 0;
    if (field == 7)
      limits.maximum_steps = 1000001;
    auto probe = std::make_shared<Probe>();
    bool threw = false;
    try {
      SelfPlayEnvironmentJobs bad(jobs, field == 8 ? nullptr : std::make_unique<Environment>(probe),
                                  limits);
    } catch (const std::invalid_argument &) {
      threw = true;
    }
    Require(threw && probe->alive == 0, "invalid ctor consumes candidate");
  }
  SelfPlayEnvironmentJobs empty(
      jobs, std::make_unique<Environment>(std::make_shared<Probe>(), Mode::EmptyDone));
  Require(empty.BeginReset(0, 1, 0), "empty terminal reset");
  auto r = Finish(jobs, empty);
  Require(r.error == SelfPlayJobError::None && r.frame->done && r.frame->observations.empty() &&
              empty.NeedsReset(),
          "empty done allowed");
  limits = {};
  limits.maximum_steps = 1;
  limits.maximum_frame_bytes = 48;
  SelfPlayEnvironmentJobs owner(jobs, std::make_unique<Environment>(std::make_shared<Probe>()),
                                limits);
  Require(!owner.BeginReset(1, 0, 0) && owner.BeginReset(1, 1, 0), "nonzero epoch");
  Finish(jobs, owner);
  const auto actions = Actions(1, 1);
  for (unsigned invalid = 0; invalid < 8; ++invalid) {
    auto bad = actions;
    if (invalid == 0)
      bad.pop_back();
    if (invalid == 1)
      bad[0].character.desired_speed = -1;
    if (invalid == 2)
      bad[0].character.desired_speed = std::numeric_limits<double>::infinity();
    if (invalid == 3)
      bad[1].character.desired_move_direction.z = std::numeric_limits<double>::quiet_NaN();
    if (invalid == 4)
      bad[0].character.desired_facing.x = std::numeric_limits<double>::infinity();
    if (invalid == 5)
      bad[1].character.movement_mode = static_cast<CharacterMovementMode>(99);
    fail_after = 0;
    const bool admitted = owner.BeginStep(bad, invalid == 6 ? 2 : 1, invalid == 7 ? 0 : 1);
    fail_after = -1;
    Require(!admitted && owner.Epoch() == 1 && owner.LastTick() == 0 && !owner.NeedsReset(),
            "noalloc preflight preserves fences/frame");
  }
  Require(owner.BeginStep(actions, 1, 1), "48-byte exact logical bound");
  r = Finish(jobs, owner);
  Require(r.frame && !r.frame->done && owner.NeedsReset() && !owner.BeginStep(actions, 1, 2),
          "step limit requires reset");
  // Every caller-side allocation up to successful submission is faulted with the worker held.
  unsigned failures = 0;
  for (long allowance = 0; allowance < 128; ++allowance) {
    SelfPlayEnvironmentJobs trial(jobs, std::make_unique<Environment>(std::make_shared<Probe>()));
    Require(trial.BeginReset(0, 1, 0), "allocation setup");
    Finish(jobs, trial);
    auto gate = std::make_shared<Gate>();
    ReleaseGuard guard{gate};
    auto h = jobs.Submit({[gate](const auto &) { gate->Block(); },
                          nexora::core::JobPriority::Normal,
                          {},
                          "SelfPlayFixture.Allocation"});
    Started(gate);
    bool threw = false, admitted = false;
    fail_after = allowance;
    try {
      admitted = trial.BeginStep(actions, 1, 1);
    } catch (const std::bad_alloc &) {
      threw = true;
    }
    fail_after = -1;
    if (threw) {
      ++failures;
      Require(!trial.HasPending() && !trial.HasReady() && trial.Epoch() == 1 &&
                  trial.LastTick() == 0 && !trial.NeedsReset(),
              "submission fault preserves slot/fences");
      Require(trial.BeginStep(actions, 1, 1), "same-tick allocation retry");
    } else
      Require(admitted, "sweep reaches successful submission");
    gate->Open();
    r = Finish(jobs, trial);
    Stamp(r, SelfPlayJobOperation::Step, 1, 1);
    (void)h;
    if (!threw)
      break;
  }
  Require(failures >= 3, "actual caller allocation failures counted");
  SelfPlayEnvironmentJobs stopped(jobs, std::make_unique<Environment>(std::make_shared<Probe>()));
  jobs.Stop();
  Require(!stopped.BeginReset(0, 1, 0) && stopped.Epoch() == 0 && !stopped.LastTick() &&
              !stopped.HasPending(),
          "stopped pool preserves fences");
  jobs.Start();
  Require(stopped.BeginReset(0, UINT64_MAX, UINT64_MAX), "same tick high fences retry");
  Finish(jobs, stopped);
  Require(!stopped.BeginReset(0, 1, 0) && !stopped.BeginStep(actions, UINT64_MAX, 0),
          "fences never wrap");
  SelfPlayEnvironmentJobs worker(jobs, std::make_unique<Environment>(std::make_shared<Probe>()));
  bool refused = false;
  auto h = jobs.Submit({[&](const auto &) {
                          bool ctor = false;
                          try {
                            SelfPlayEnvironmentJobs bad(
                                jobs, std::make_unique<Environment>(std::make_shared<Probe>()));
                          } catch (const std::invalid_argument &) {
                            ctor = true;
                          }
                          refused = ctor && !worker.BeginReset(0, 1, 0) &&
                                    !worker.BeginStep(actions, 1, 1) && !worker.Collect() &&
                                    !worker.Take() && !worker.Cancel();
                        },
                        nexora::core::JobPriority::Normal,
                        {},
                        "SelfPlayFixture.WorkerRefusal"});
  jobs.Wait(h);
  Require(refused, "same-pool worker refusal");
  std::cout
      << "SELF_PLAY_JOBS_LIMITS queued_cancel=1 running_cancel=1 completed_cancel=1 ready_cancel=1 "
         "cancel_over_failure=1 charged_until_terminal=1 reset_required=1 no_wait_teardown=1 "
         "worker_lifetime=1 "
         "provider_failures=1 invalid_frames=1 logical_bounds=1 step_limit=1 ctor_bounds=1 "
         "noalloc_preflight=1 "
         "counted_submission_faults=1 same_tick_retry=1 stopped_pool=1 worker_refusal=1 "
         "fences64=1\n";
}
void Wire() {
  JobSystem jobs{2};
  jobs.Start();
  std::uint64_t seed{};
  unsigned n = 0;
  while (std::cin >> seed) {
    SelfPlayEnvironmentJobs owner(jobs, std::make_unique<Environment>(std::make_shared<Probe>()));
    for (unsigned step = 0; step <= 8; ++step) {
      const auto epoch = std::uint64_t(n) + 1, tick = std::uint64_t(n) * 16 + step;
      Require(step ? owner.BeginStep(Actions(seed, step), epoch, tick)
                   : owner.BeginReset(seed, epoch, tick),
              "wire actual adapter submission");
      auto r = Finish(jobs, owner);
      Require(r.error == SelfPlayJobError::None && r.frame.has_value(), "wire actual result");
      const auto &f = *r.frame;
      std::cout << "{\"n\":" << n << ",\"op\":" << unsigned(r.operation) << ",\"epoch\":" << r.epoch
                << ",\"tick\":" << r.source_tick << ",\"step\":" << f.step << ",\"done\":" << f.done
                << ",\"reset\":" << owner.NeedsReset() << ",\"rows\":[";
      for (std::size_t i = 0; i < f.observations.size(); ++i) {
        if (i)
          std::cout << ',';
        std::cout << '[' << f.observations[i].agent << ',' << f.observations[i].values[0] << ','
                  << f.observations[i].values[1] << ',' << f.rewards[i] << ']';
      }
      std::cout << "]}\n";
    }
    ++n;
  }
}
#ifdef NEXORA_TEST_SELF_PLAY_ONNX
void Onnx(const std::filesystem::path &root) {
  using namespace nexora::ai::inference;
  std::ifstream file(root / "valid.onnx", std::ios::binary | std::ios::ate);
  Require(file.good(), "actual fixture opened");
  const auto size = file.tellg();
  Require(size > 0 && size < 1024 * 1024, "bounded actual ONNX bytes");
  std::vector<std::byte> bytes(static_cast<std::size_t>(size));
  file.seekg(0);
  file.read(reinterpret_cast<char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  Require(file.good(), "read fixture");
  OnnxPolicyConfig config;
  config.policy_id = "self-play";
  config.version = 7;
  config.observation_dimensions = 2;
  config.max_batch = 8;
  config.actions = {{10, {}},
                    {20, {{1, 0, 0}, 2, {1, 0, 0}, CharacterMovementMode::Grounded, 0}},
                    {30, {{0, 0, 1}, 3, {0, 0, 1}, CharacterMovementMode::Grounded, 0}}};
  JobSystem jobs{2};
  jobs.Start();
  PolicyJobConfig jc;
  jc.max_result_lag_ticks = 0;
  JobPolicyRuntime policy(jobs, jc);
  Require(policy.Bind(CreateOnnxPolicyRuntime(bytes, config), 1), "real owned ONNX policy job");
  bytes.clear();
  bytes.shrink_to_fit();
  std::array<unsigned, 3> selected{};
  for (std::uint64_t n = 0; n < 32; ++n) {
    SelfPlayEnvironmentJobs environment(jobs,
                                        std::make_unique<Environment>(std::make_shared<Probe>()));
    Environment control(std::make_shared<Probe>());
    SelfPlayBridge bridge(control);
    Require(environment.BeginReset(n, 1, n * 16), "onnx environment reset");
    auto frame = Finish(jobs, environment);
    Equal(*frame.frame, *bridge.Reset(n));
    for (unsigned step = 1; step <= 8; ++step) {
      const auto tick = n * 16 + step;
      std::vector<AIAction> actual, expected;
      for (const auto &row : frame.frame->observations) {
        // Independent scalar MatMul/Relu/first-maximum; no reference provider/session invocation.
        std::array<double, 3> scores{0, std::max(0., 2. * row.values[0] - row.values[1]),
                                     std::max(0., -row.values[0] + 2. * row.values[1])};
        const auto index =
            std::size_t(std::max_element(scores.begin(), scores.end()) - scores.begin());
        expected.push_back(config.actions[index]);
        ++selected[index];
      }
      Require(policy.EvaluateAt(frame.frame->observations, tick, actual).status ==
                  PolicyEvaluationStatus::Deferred,
              "actual inference deferred");
      Drain(jobs);
      auto evaluation = policy.EvaluateAt(frame.frame->observations, tick, actual);
      Require(evaluation.status == PolicyEvaluationStatus::Ready &&
                  evaluation.source_tick == tick && evaluation.epoch == 1 && actual == expected,
              "real CPU scalar argmax and capture stamp");
      Require(environment.BeginStep(actual, 1, tick), "policy output feeds environment job");
      actual.assign(2, {999, {}});
      frame = Finish(jobs, environment);
      Stamp(frame, SelfPlayJobOperation::Step, 1, tick);
      Equal(*frame.frame, *bridge.Step(expected));
    }
  }
  Require(std::all_of(selected.begin(), selected.end(), [](auto count) { return count > 0; }),
          "all actual action columns exercised");
  std::cout
      << "SELF_PLAY_JOBS_ONNX real_cpu_model=1 policy_job=1 environment_job=1 episodes32=1 "
         "steps256=1 "
         "scalar_argmax=1 all_columns=1 common_actions=1 source_time=1 bridge_control=1 owning=1\n";
}
#endif
} // namespace
int main(int argc, char **argv) {
  try {
    const std::string_view mode = argc > 1 ? argv[1] : "model";
    if (mode == "model")
      Model();
    else if (mode == "limits")
      Limits();
    else if (mode == "wire")
      Wire();
#ifdef NEXORA_TEST_SELF_PLAY_ONNX
    else if (mode == "--onnx" && argc == 3)
      Onnx(argv[2]);
#endif
    else
      throw std::invalid_argument("unknown self-play job test mode");
    return 0;
  } catch (const std::exception &e) {
    fail_after = -1;
    std::cerr << e.what() << '\n';
    return 1;
  }
}
