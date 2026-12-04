#include "Nexora/AI/PolicyJobs.h"

#include <atomic>
#include <chrono>
#include <future>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <thread>

using namespace nexora::ai;
using namespace std::chrono_literals;
namespace {
void Require(bool condition, const char *message) {
  if (!condition)
    throw std::runtime_error(message);
}
struct Gate {
  std::promise<void> entered, release;
  std::shared_future<void> ready{entered.get_future().share()};
  std::shared_future<void> released{release.get_future().share()};
  std::atomic<bool> opened{};
  void Open() {
    if (!opened.exchange(true))
      release.set_value();
  }
  void Block() {
    entered.set_value();
    if (released.wait_for(8s) != std::future_status::ready)
      throw std::runtime_error("gate timed out");
  }
  ~Gate() { Open(); }
};
// Unblocks workers on assertion failure before the pool's joining destructor runs.
struct ReleaseGuard {
  std::shared_ptr<Gate> gate;
  ~ReleaseGuard() { gate->Open(); }
};
struct State {
  std::atomic<unsigned> calls{}, alive{}, concurrent{}, peak{};
};
struct Provider final : IPolicyRuntime {
  std::shared_ptr<State> state;
  std::shared_ptr<Gate> gate;
  unsigned mode{};
  std::string id{"policy"};
  Provider(std::shared_ptr<State> s, std::shared_ptr<Gate> g = {}, unsigned m = 0)
      : state(std::move(s)), gate(std::move(g)), mode(m) {
    ++state->alive;
  }
  ~Provider() override { --state->alive; }
  const char *PolicyId() const noexcept override { return id.c_str(); }
  std::uint64_t PolicyVersion() const noexcept override { return 1; }
  PolicyEvaluationStatus Evaluate(std::span<const PolicyObservation> input,
                                  std::vector<AIAction> &out) override {
    ++state->calls;
    const auto running = ++state->concurrent;
    auto previous = state->peak.load();
    while (running > previous && !state->peak.compare_exchange_weak(previous, running)) {
    }
    struct Done {
      State &s;
      ~Done() { --s.concurrent; }
    } done{*state};
    if (gate) {
      auto once = std::move(gate);
      once->Block();
    }
    if (mode == 1)
      throw std::runtime_error("model failed");
    out.clear();
    for (const auto &observation : input)
      out.push_back({static_cast<std::uint32_t>(observation.values[0]), {}});
    if (mode == 2)
      out.front().character.desired_speed = -1;
    if (mode == 3)
      id = "changed-on-worker";
    if (mode == 4)
      return static_cast<PolicyEvaluationStatus>(99);
    return PolicyEvaluationStatus::Ready;
  }
};
std::vector<PolicyObservation> Batch(float value = 20, AgentId agent = 1) {
  return {{agent, {value}}};
}
const std::vector<AIAction> Sentinel{{999, {}}};
void Started(const std::shared_ptr<Gate> &gate) {
  Require(gate->ready.wait_for(3s) == std::future_status::ready, "worker entered provider");
}
PolicyEvaluation Poll(JobPolicyRuntime &runtime, const std::vector<PolicyObservation> &input,
                      std::uint64_t tick, std::vector<AIAction> &out) {
  const auto deadline = std::chrono::steady_clock::now() + 3s;
  PolicyEvaluation result;
  do {
    result = runtime.EvaluateAt(input, tick, out);
    if (result.status != PolicyEvaluationStatus::Deferred)
      return result;
    std::this_thread::yield();
  } while (std::chrono::steady_clock::now() < deadline);
  throw std::runtime_error("terminal publication timed out");
}
void OwnershipCoalescingAndFreshness() {
  nexora::core::JobSystem jobs{1};
  jobs.Start();
  auto state = std::make_shared<State>();
  auto gate = std::make_shared<Gate>();
  ReleaseGuard guard{gate};
  JobPolicyRuntime runtime(jobs);
  Require(runtime.Bind(std::make_unique<Provider>(state, gate), 1), "bind initial model");
  auto input = Batch();
  auto out = Sentinel;
  Require(runtime.EvaluateAt(input, 10, out).status == PolicyEvaluationStatus::Deferred,
          "dispatch is deferred");
  Started(gate);
  input[0].values[0] = 30;
  Require(runtime.EvaluateAt(input, 11, out).status == PolicyEvaluationStatus::Deferred &&
              out == Sentinel && runtime.PendingCount() == 1,
          "running input coalesces without waiting");
  input[0].values[0] = 40;
  runtime.EvaluateAt(input, 11, out);
  Require(runtime.Stats().coalesced == 1 && runtime.ActiveCount() == 1,
          "one latest pending snapshot");
  gate->Open();
  jobs.Stop();
  auto result = runtime.EvaluateAt(input, 11, out);
  Require(result.status == PolicyEvaluationStatus::Ready && result.source_tick == 10 &&
              result.epoch == 1 && out[0].action_id == 20,
          "owned input, original capture tick");
  jobs.Start();
  Require(runtime.EvaluateAt(input, 11, out).status == PolicyEvaluationStatus::Deferred,
          "next pending input admitted");
  jobs.Stop();
  result = runtime.EvaluateAt(input, 11, out);
  Require(result.source_tick == 11 && out[0].action_id == 40 && state->calls == 2,
          "latest input replaces intermediate sample");
  jobs.Start();
  runtime.EvaluateAt(input, 11, out);
  Require(runtime.Stats().submitted == 2, "no second successful dispatch in same tick");
  runtime.EvaluateAt(input, 12, out);
  jobs.Stop();
  out = Sentinel;
  Require(runtime.EvaluateAt(input, 15, out).status != PolicyEvaluationStatus::Ready &&
              out == Sentinel && runtime.Stats().discarded == 1,
          "late completion rejected");
  Require(runtime.EvaluateAt(input, 14, out).status == PolicyEvaluationStatus::Invalid &&
              runtime.LastTick() == 15,
          "no clock reversal");
  Require(runtime.Evaluate(input, out) == PolicyEvaluationStatus::Invalid, "clock is mandatory");
}
void QueuedCancellationAndRetry() {
  nexora::core::JobSystem jobs{1};
  JobPolicyRuntime runtime(jobs);
  auto state = std::make_shared<State>();
  Require(runtime.Bind(std::make_unique<Provider>(state), 1), "bind stopped pool");
  auto out = Sentinel;
  Require(runtime.EvaluateAt(Batch(), 0, out).status == PolicyEvaluationStatus::Unavailable &&
              runtime.PendingCount() == 1 && runtime.Stats().submitted == 0,
          "stopped pool retains request and dispatch budget");
  jobs.Start();
  auto gate = std::make_shared<Gate>();
  ReleaseGuard guard{gate};
  nexora::core::JobDescriptor descriptor;
  descriptor.function = [gate](const auto &) { gate->Block(); };
  auto blocker = jobs.Submit(std::move(descriptor));
  Started(gate);
  Require(runtime.EvaluateAt(Batch(), 0, out).status == PolicyEvaluationStatus::Deferred,
          "same-tick retry accepted");
  runtime.EvaluateAt(Batch(30), 1, out);
  Require(runtime.Stats().cancellation_requests == 1 && state->calls == 0,
          "new queued sample cancels old work");
  gate->Open();
  jobs.Wait(blocker);
  // Pool drains cancelled old work; next owner call admits only the latest demand.
  jobs.Stop();
  jobs.Start();
  runtime.EvaluateAt(Batch(40), 1, out);
  jobs.Stop();
  auto result = runtime.EvaluateAt(Batch(40), 1, out);
  Require(result.status == PolicyEvaluationStatus::Ready && out[0].action_id == 40 &&
              result.source_tick == 1 && state->calls == 1,
          "cancelled queued provider never invoked");
  jobs.Start();
  runtime.EvaluateAt(Batch(50), 2, out);
  jobs.Stop();
  out = Sentinel;
  runtime.EvaluateAt(Batch(60, 2), 2, out);
  Require(out == Sentinel && runtime.Stats().discarded == 2,
          "different agents suppress terminal output");
}
void ResetRetirementAndDestruction() {
  nexora::core::JobSystem jobs{2};
  jobs.Start();
  auto first = std::make_shared<State>(), second = std::make_shared<State>();
  auto gate1 = std::make_shared<Gate>(), gate2 = std::make_shared<Gate>();
  ReleaseGuard guard1{gate1}, guard2{gate2};
  PolicyJobConfig config;
  config.max_retired = 1;
  auto runtime = std::make_unique<JobPolicyRuntime>(jobs, config);
  Require(runtime->Bind(std::make_unique<Provider>(first, gate1), 1), "bind first model");
  auto out = Sentinel;
  runtime->EvaluateAt(Batch(), 1, out);
  Started(gate1);
  Require(runtime->Reset(2) && runtime->RetiredCount() == 1, "reset retires running job");
  Require(!runtime->Reset(2), "epoch must strictly increase");
  runtime->EvaluateAt(Batch(), 2, out);
  Require(runtime->ActiveCount() == 0 && first->calls == 1,
          "same session never called concurrently");
  Require(runtime->Bind(std::make_unique<Provider>(second, gate2), 3),
          "replace session during retirement");
  runtime->EvaluateAt(Batch(30), 3, out);
  Started(gate2);
  auto refused = std::make_shared<State>();
  Require(!runtime->Bind(std::make_unique<Provider>(refused), 4) && refused->alive == 0 &&
              runtime->Epoch() == 3 && runtime->ActiveCount() == 1,
          "full retirement preserves live binding and consumes candidate");
  Require(!runtime->Reset(4), "full retirement cannot reset live session");
  runtime.reset();
  Require(first->alive == 1 && second->alive == 1,
          "workers retain models beyond nonwaiting owner destruction");
  gate1->Open();
  gate2->Open();
  jobs.Stop();
  Require(first->alive == 0 && second->alive == 0 && first->peak == 1 && second->peak == 1,
          "worker closures retire all models safely");
}
void RunningResetAndFailure() {
  nexora::core::JobSystem jobs{1};
  jobs.Start();
  auto state = std::make_shared<State>();
  auto gate = std::make_shared<Gate>();
  ReleaseGuard guard{gate};
  JobPolicyRuntime runtime(jobs);
  runtime.Bind(std::make_unique<Provider>(state, gate), 1);
  auto out = Sentinel;
  runtime.EvaluateAt(Batch(), 1, out);
  Started(gate);
  Require(runtime.Reset(2), "running reset accepted");
  runtime.EvaluateAt(Batch(30), 2, out);
  gate->Open();
  jobs.Stop();
  jobs.Start();
  auto result = Poll(runtime, Batch(30), 2, out);
  Require(result.status == PolicyEvaluationStatus::Ready && result.epoch == 2 &&
              out[0].action_id == 30 && state->peak == 1,
          "reset suppresses old model result");
  jobs.Stop();
  Require(runtime.EvaluateAt({}, 2, out).status == PolicyEvaluationStatus::Ready && out.empty(),
          "empty demand publishes without provider");
  for (unsigned mode = 1; mode <= 4; ++mode) {
    Require(runtime.Bind(std::make_unique<Provider>(state, nullptr, mode), mode + 2),
            "failure model bind");
    jobs.Start();
    out = Sentinel;
    runtime.EvaluateAt(Batch(), mode + 2, out);
    jobs.Stop();
    result = runtime.EvaluateAt(Batch(), mode + 2, out);
    Require(result.status == (mode == 1 ? PolicyEvaluationStatus::Unavailable
                                        : PolicyEvaluationStatus::Invalid) &&
                out == Sentinel,
            "exception/action/metadata/status failure preserves caller output");
  }
  auto invalid = Batch();
  invalid[0].values[0] = std::numeric_limits<float>::infinity();
  Require(runtime.EvaluateAt(invalid, 10, out).status == PolicyEvaluationStatus::Invalid &&
              runtime.LastTick() == 6,
          "invalid observations do not advance clock");
  invalid = Batch();
  invalid.push_back(invalid[0]);
  Require(runtime.EvaluateAt(invalid, 10, out).status == PolicyEvaluationStatus::Invalid,
          "duplicate agent rejected");
}
struct Stamped final : IPolicyRuntime {
  PolicyEvaluation result{PolicyEvaluationStatus::Ready, 10, 1};
  AIAction action{20, {}};
  const char *PolicyId() const noexcept override { return "same-model"; }
  std::uint64_t PolicyVersion() const noexcept override { return 1; }
  PolicyEvaluationStatus Evaluate(std::span<const PolicyObservation>,
                                  std::vector<AIAction> &) override {
    throw std::runtime_error("driver must use clocked contract");
  }
  PolicyEvaluation EvaluateAt(std::span<const PolicyObservation> observations, std::uint64_t,
                              std::vector<AIAction> &actions) override {
    if (result.status == PolicyEvaluationStatus::Ready)
      actions.assign(observations.size(), action);
    return result;
  }
};
void DriverClockAndEpoch() {
  Stamped provider;
  PolicyRuntimeDriver driver(provider, {999, {}}, 2);
  auto input = Batch();
  auto r = driver.Evaluate(input, 11);
  Require(!r.used_fallback && r.source_tick == 10 && r.epoch == 1, "cache retains production time");
  provider.result.status = PolicyEvaluationStatus::Deferred;
  r = driver.Evaluate(input, 12);
  Require(r.reused_cached && r.source_tick == 10, "deferred does not refresh original age");
  Require(driver.Evaluate(input, 13).used_fallback, "original capture age expires");
  provider.result = {PolicyEvaluationStatus::Ready, 14, 1};
  Require(!driver.Evaluate(input, 14).used_fallback, "fresh cache");
  provider.result = {PolicyEvaluationStatus::Deferred, std::nullopt, 2};
  Require(driver.Evaluate(input, 14).used_fallback, "epoch invalidates identical ID/version cache");
  provider.result = {PolicyEvaluationStatus::Ready, 15, 2};
  Require(driver.Evaluate(input, 14).status == PolicyEvaluationStatus::Invalid,
          "future sample refused");
  provider.result.source_tick.reset();
  Require(driver.Evaluate(input, 14).used_fallback, "Ready without stamp refused");
  provider.result.source_tick = 10;
  Require(driver.Evaluate(input, 14).status == PolicyEvaluationStatus::Invalid,
          "already old Ready refused");
  provider.result.source_tick = 14;
  provider.action.character.desired_speed = -1;
  Require(driver.Evaluate(input, 14).used_fallback, "malformed common action refused");
  auto state = std::make_shared<State>();
  Provider synchronous(state);
  std::vector<AIAction> actions;
  auto compatible = synchronous.EvaluateAt(input, 99, actions);
  Require(compatible.source_tick == 99 && compatible.epoch == 0 && actions[0].action_id == 20,
          "legacy synchronous providers inherit current-tick contract");
}
} // namespace
int main() {
  try {
    OwnershipCoalescingAndFreshness();
    QueuedCancellationAndRetry();
    ResetRetirementAndDestruction();
    RunningResetAndFailure();
    DriverClockAndEpoch();
    return 0;
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
