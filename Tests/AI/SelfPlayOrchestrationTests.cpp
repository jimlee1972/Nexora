#include "Nexora/AI/PolicyJobs.h"
#include "Nexora/AI/SelfPlayOrchestration.h"
#ifdef NEXORA_TEST_SELF_PLAY_ONNX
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
#include <functional>
#include <future>
#include <iostream>
#include <limits>
#include <new>
#include <stdexcept>
#include <string_view>
#include <thread>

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
using Phase = SelfPlayJobWorldPhase;
using Error = SelfPlayJobWorldError;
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
    Require(released.wait_for(8s) == std::future_status::ready, "gate timeout");
  }
  ~Gate() { Open(); }
};
struct ReleaseGuard {
  std::shared_ptr<Gate> gate;
  ~ReleaseGuard() { gate->Open(); }
};
void Started(const std::shared_ptr<Gate> &g) {
  Require(g->ready.wait_for(3s) == std::future_status::ready, "worker entered");
}
nexora::core::JobHandle Block(JobSystem &jobs, const std::shared_ptr<Gate> &gate) {
  nexora::core::JobDescriptor descriptor;
  descriptor.debug_name = "SelfPlayOrchestration.Fixture";
  descriptor.function = [gate](const auto &) { gate->Block(); };
  return jobs.Submit(std::move(descriptor));
}
struct Probe {
  std::atomic<unsigned> environments{}, policies{}, env_calls{}, policy_calls{}, main_env{},
      main_policy{}, resets{};
  const std::thread::id caller{std::this_thread::get_id()};
};
enum class EnvMode { Normal, ResetFalse, StepFalse, Duplicate };
struct Environment final : ISelfPlayEnvironment {
  std::shared_ptr<Probe> probe;
  std::shared_ptr<Gate> gate;
  EnvMode mode{};
  unsigned step{};
  std::array<int, 2> x{}, delta{};
  Environment(std::shared_ptr<Probe> p, EnvMode m = {}, std::shared_ptr<Gate> g = {})
      : probe(std::move(p)), gate(std::move(g)), mode(m) {
    ++probe->environments;
  }
  ~Environment() override { --probe->environments; }
  void Call() const {
    ++probe->env_calls;
    if (std::this_thread::get_id() == probe->caller)
      ++probe->main_env;
  }
  bool Reset(std::uint64_t seed) override {
    Call();
    if (gate) {
      auto once = std::move(gate);
      once->Block();
    }
    ++probe->resets;
    step = 0;
    x = {int(seed % 7) - 3, int((seed >> 3) % 7) - 3};
    delta = {};
    return mode != EnvMode::ResetFalse;
  }
  std::vector<PolicyObservation> Observe() const override {
    Call();
    return {{11, {float(x[0]), 1}}, {mode == EnvMode::Duplicate ? 11U : 29U, {float(x[1]), -1}}};
  }
  bool ApplyActions(std::span<const AIAction> input) override {
    Call();
    if (input.size() != 2)
      return false;
    for (unsigned i = 0; i < 2; ++i) {
      if (input[i].action_id != 10 && input[i].action_id != 20 && input[i].action_id != 30)
        return false;
      delta[i] = input[i].action_id == 20 ? 1 : input[i].action_id == 30 ? -1 : 0;
    }
    return true;
  }
  bool StepSimulation() override {
    Call();
    x[0] += delta[0];
    x[1] += delta[1];
    ++step;
    return mode != EnvMode::StepFalse;
  }
  std::vector<double> Rewards() const override {
    Call();
    return {x[0] * .5 + step * .25, x[1] * .5 + step * .25};
  }
  bool Done() const override {
    Call();
    return step >= 4;
  }
};
unsigned Column(const PolicyObservation &row) {
  const double x = row.values[0], y = row.values[1];
  const std::array<double, 3> scores{0, std::max(0., 2 * x - y), std::max(0., -x + 2 * y)};
  return unsigned(std::max_element(scores.begin(), scores.end()) - scores.begin());
}
std::vector<AIAction> ActionTable() {
  return {{10, {}},
          {20, {{1, 0, 0}, 2, {1, 0, 0}, CharacterMovementMode::Grounded, 0}},
          {30, {{0, 0, 1}, 3, {0, 0, 1}, CharacterMovementMode::Grounded, 0}}};
}
std::vector<AIAction> ControlActions(const SelfPlayFrame &frame, unsigned shift = 0) {
  auto table = ActionTable();
  std::vector<AIAction> result;
  for (const auto &row : frame.observations)
    result.push_back(table[(Column(row) + shift) % 3]);
  return result;
}
enum class PolicyMode {
  Normal,
  Throw,
  Unavailable,
  InvalidAction,
  WrongCount,
  Deferred,
  ChangedIdentity,
  UnknownStatus
};
struct Policy final : IPolicyRuntime {
  std::shared_ptr<Probe> probe;
  std::shared_ptr<Gate> gate;
  PolicyMode mode{};
  unsigned shift{};
  std::string id{"common-policy"};
  Policy(std::shared_ptr<Probe> p, unsigned offset = 0, PolicyMode m = {},
         std::shared_ptr<Gate> g = {})
      : probe(std::move(p)), gate(std::move(g)), mode(m), shift(offset) {
    ++probe->policies;
  }
  ~Policy() override { --probe->policies; }
  const char *PolicyId() const noexcept override { return id.c_str(); }
  std::uint64_t PolicyVersion() const noexcept override { return 7; }
  PolicyEvaluationStatus Evaluate(std::span<const PolicyObservation> input,
                                  std::vector<AIAction> &output) override {
    ++probe->policy_calls;
    if (std::this_thread::get_id() == probe->caller)
      ++probe->main_policy;
    if (gate) {
      auto once = std::move(gate);
      once->Block();
    }
    if (mode == PolicyMode::Throw)
      throw std::runtime_error("worker policy failed");
    if (mode == PolicyMode::Unavailable)
      return PolicyEvaluationStatus::Unavailable;
    if (mode == PolicyMode::Deferred)
      return PolicyEvaluationStatus::Deferred;
    if (mode == PolicyMode::UnknownStatus)
      return static_cast<PolicyEvaluationStatus>(99);
    const auto table = ActionTable();
    output.clear();
    for (const auto &row : input)
      output.push_back(table[(Column(row) + shift) % 3]);
    if (mode == PolicyMode::WrongCount)
      output.pop_back();
    if (mode == PolicyMode::InvalidAction)
      output[0].character.desired_speed = -1;
    if (mode == PolicyMode::ChangedIdentity)
      id = "changed-worker-identity";
    return PolicyEvaluationStatus::Ready;
  }
};
void Drain(JobSystem &jobs) {
  jobs.Stop();
  jobs.Start();
} // Fixture barrier only; never added to the engine.
SelfPlayJobWorldSnapshot Snapshot(const SelfPlayJobOrchestrator &owner, SelfPlayWorldId id) {
  auto s = owner.Snapshot(id);
  Require(s.has_value(), "registered owning snapshot");
  return std::move(*s);
}
SelfPlayWorldId Add(SelfPlayJobOrchestrator &owner, const std::shared_ptr<Probe> &p,
                    unsigned shift = 0, EnvMode em = {}, PolicyMode pm = {},
                    std::shared_ptr<Gate> eg = {}, std::shared_ptr<Gate> pg = {}) {
  auto id = owner.AddWorld(std::make_unique<Environment>(p, em, std::move(eg)),
                           std::make_unique<Policy>(p, shift, pm, std::move(pg)));
  Require(id.has_value(), "world admission");
  return *id;
}
void Finish(JobSystem &jobs, SelfPlayJobOrchestrator &owner, std::uint64_t &tick) {
  for (unsigned i = 0; i < 512; ++i) {
    Drain(jobs);
    Require(owner.Tick(tick++), "later host tick");
    const auto stats = owner.Stats();
    if (stats.terminal_worlds == stats.registered_worlds) {
      Require(stats.inflight_jobs == 0, "terminal worlds retain no worker charge");
      return;
    }
  }
  throw std::runtime_error("finite cohort failed to finish");
}
void Equal(const SelfPlayFrame &a, const SelfPlayFrame &b) {
  Require(a.step == b.step && a.done == b.done && a.rewards == b.rewards &&
              a.observations.size() == b.observations.size(),
          "complete synchronous frame control");
  for (std::size_t i = 0; i < a.observations.size(); ++i)
    Require(a.observations[i].agent == b.observations[i].agent &&
                a.observations[i].values == b.observations[i].values,
            "ordered complete observations");
}
using Factory =
    std::function<std::unique_ptr<IPolicyRuntime>(unsigned, const std::shared_ptr<Probe> &)>;
void Cohort(JobSystem &jobs, std::uint64_t seed, std::size_t budget, std::size_t cap, bool shifts,
            const Factory &factory, std::array<unsigned, 3> &selected) {
  const SelfPlayOrchestrationConfig config{3, budget, cap, seed, {}};
  std::array<std::shared_ptr<Probe>, 3> probes;
  std::array<std::optional<SelfPlayFrame>, 3> expected;
  std::array<std::optional<SelfPlayJobWorldSnapshot>, 3> retained;
  {
    SelfPlayJobOrchestrator owner(jobs, config);
    std::vector<std::unique_ptr<Environment>> controls;
    std::vector<std::unique_ptr<SelfPlayBridge>> bridges;
    auto legacy_probe = std::make_shared<Probe>();
    Policy legacy_policy(legacy_probe);
    SelfPlayBatchOrchestrator legacy(legacy_policy, {10, {}}, 0, seed, 3, 3);
    for (unsigned i = 0; i < 3; ++i) {
      probes[i] = std::make_shared<Probe>();
      auto id = owner.AddWorld(std::make_unique<Environment>(probes[i]), factory(i, probes[i]));
      Require(id == i + 1, "stable world IDs");
      controls.push_back(std::make_unique<Environment>(std::make_shared<Probe>()));
      bridges.push_back(std::make_unique<SelfPlayBridge>(*controls.back()));
      Require(legacy.AddWorld(*controls.back()) == id, "legacy seed control registration");
    }
    const auto seeds = legacy.Snapshot();
    bool complete = false;
    for (std::uint64_t tick = 0; tick < 512; ++tick) {
      Drain(jobs);
      Require(owner.Tick(tick), "cohort tick accepted");
      const auto stats = owner.Stats();
      Require(stats.registered_worlds == 3 && stats.inflight_jobs <= cap &&
                  stats.serviced_last_tick <= budget && stats.submitted_last_tick <= budget,
              "registered/global actual work/per-tick service and submission bounds");
      for (unsigned i = 0; i < 3; ++i) {
        auto s = Snapshot(owner, i + 1);
        Require(s.seed == seeds[i].seed && s.epoch == 1 && s.error == Error::None,
                "legacy-equivalent deterministic independent world seeds");
        if (s.frame && (!expected[i] || s.frame->step != expected[i]->step)) {
          if (!expected[i])
            expected[i] = bridges[i]->Reset(s.seed);
          else {
            const auto actions = ControlActions(*expected[i], shifts ? i : 0);
            for (const auto &a : actions)
              ++selected[(a.action_id / 10) - 1];
            expected[i] = bridges[i]->Step(actions);
            Require(s.policy_source_tick && s.frame_source_tick &&
                        *s.frame_source_tick > *s.policy_source_tick,
                    "held inference capture precedes environment dispatch");
          }
          Equal(*s.frame, *expected[i]);
          Require(s.frame_source_tick && *s.frame_source_tick <= tick,
                  "frame retains submission time");
        }
        retained[i] = std::move(s);
      }
      fail_after = 0;
      const bool duplicate = owner.Tick(tick);
      fail_after = -1;
      Require(!duplicate && owner.Stats().last_tick == tick,
              "duplicate host tick refuses without allocation/collection");
      if (stats.terminal_worlds == 3) {
        complete = true;
        break;
      }
    }
    Require(complete, "cohort fairness completes every world");
    for (unsigned i = 0; i < 3; ++i) {
      Require(retained[i]->phase == Phase::Completed && retained[i]->frame->done &&
                  retained[i]->frame->step == 4,
              "natural episode termination");
      Require(probes[i]->resets == 1 && (!shifts || probes[i]->policy_calls == 4) &&
                  probes[i]->main_env == 0 && probes[i]->main_policy == 0,
              "one reset/exclusive worker callbacks per world");
      Require(owner.Retire(i + 1) && !owner.Snapshot(i + 1),
              "terminal retirement and owning snapshot");
    }
    Require(owner.Stats().registered_worlds == 0 && owner.Stats().inflight_jobs == 0,
            "all capacity reclaimed");
  }
  for (unsigned i = 0; i < 3; ++i) {
    Require(probes[i]->environments == 0 && probes[i]->policies == 0,
            "all environment/model owners released");
    Equal(*retained[i]->frame, *expected[i]);
  }
}
void Model() {
  JobSystem jobs{2};
  jobs.Start();
  std::array<unsigned, 3> selected{};
  for (std::uint64_t n = 0; n < 256; ++n)
    Cohort(
        jobs, n == 255 ? UINT64_MAX : n * 7919, 1 + n % 3, 1 + (n / 3) % 3, true,
        [](unsigned i, const auto &probe) { return std::make_unique<Policy>(probe, i); }, selected);
  Require(std::all_of(selected.begin(), selected.end(), [](auto x) { return x > 0; }),
          "all per-world action columns");
  std::cout
      << "SELF_PLAY_ORCHESTRATION_MODEL cohorts256=1 worlds3=1 steps3072=1 frames3840=1 "
         "legacy_seeds=1 bridge_control=1 full_frames=1 distinct_policies=1 duplicate_agent_ids=1 "
         "round_robin=1 global_charge=1 tick_budget=1 held_policy_clock=1 environment_clock=1 "
         "worker_exclusive=1 owning_retirement=1 no_replay=1\n";
}
void Cancellation() {
  JobSystem jobs{2};
  jobs.Start();
  auto g1 = std::make_shared<Gate>(), g2 = std::make_shared<Gate>();
  ReleaseGuard guard1{g1}, guard2{g2};
  SelfPlayJobOrchestrator owner(jobs, {3, 3, 2, 7, {}});
  auto p1 = std::make_shared<Probe>(), p2 = std::make_shared<Probe>(),
       p3 = std::make_shared<Probe>();
  const auto a = Add(owner, p1, 0, {}, {}, g1), b = Add(owner, p2, 0, {}, {}, g2),
             c = Add(owner, p3);
  Require(owner.Tick(0) && owner.Stats().inflight_jobs == 2 &&
              owner.Stats().submitted_last_tick == 2,
          "two actual gated resets charge global cap");
  Started(g1);
  Started(g2);
  Require(owner.Tick(1) && owner.Cancel(a) && owner.Cancel(a) && owner.Tick(2),
          "nonblocking cancel/service");
  Require(owner.Stats().inflight_jobs == 2 && !owner.Retire(a) && p3->resets == 0 &&
              !Snapshot(owner, a).frame,
          "running cancel retains charge and suppresses output");
  Require(!owner.AddWorld(std::make_unique<Environment>(std::make_shared<Probe>()),
                          std::make_unique<Policy>(std::make_shared<Probe>())),
          "registration cannot bypass cancelling work");
  g1->Open();
  std::uint64_t tick = 3;
  const auto deadline = std::chrono::steady_clock::now() + 3s;
  while (p3->resets == 0 && std::chrono::steady_clock::now() < deadline) {
    Require(owner.Tick(tick++), "cancellation progress tick");
    std::this_thread::yield();
  }
  Require(p3->resets == 1 && owner.Stats().inflight_jobs <= 2 &&
              Snapshot(owner, a).phase == Phase::Cancelled && owner.Retire(a),
          "one world progresses while another worker remains gated");
  const auto d = Add(owner, std::make_shared<Probe>());
  Require(d == 4, "retirement does not reuse world identity");
  Require(owner.Cancel(b) && owner.Cancel(c) && owner.Cancel(d), "cancel remaining worlds");
  g2->Open();
  Finish(jobs, owner, tick);
  for (auto id : {b, c, d})
    Require(Snapshot(owner, id).phase == Phase::Cancelled && owner.Retire(id),
            "actual terminal retirement");

  // Explicit retirement observation does not change policy identity/epoch or launch work.
  auto pg = std::make_shared<Gate>();
  ReleaseGuard policy_guard{pg};
  JobPolicyRuntime policy(jobs);
  auto pp = std::make_shared<Probe>();
  Require(policy.Bind(std::make_unique<Policy>(pp, 0, PolicyMode::Normal, pg), 1),
          "policy retirement bind");
  const std::vector<PolicyObservation> observations{{11, {1, 1}}, {29, {-1, -1}}};
  std::vector<AIAction> actions;
  Require(policy.EvaluateAt(observations, 0, actions).status == PolicyEvaluationStatus::Deferred,
          "gated policy submitted");
  Started(pg);
  Require(policy.Reset(2) && policy.RetiredCount() == 1 && policy.ReapRetired() == 0,
          "running retained work remains charged");
  bool refused = false;
  nexora::core::JobDescriptor worker;
  worker.function = [&](const auto &) { refused = policy.ReapRetired() == 0; };
  auto h = jobs.Submit(std::move(worker));
  jobs.Wait(h);
  Require(refused && policy.RetiredCount() == 1, "same-pool reaping refusal");
  pg->Open();
  Drain(jobs);
  Require(policy.ReapRetired() == 1 && policy.ReapRetired() == 0 && policy.Epoch() == 2 &&
              policy.LastTick() == 0,
          "terminal reaping preserves clocks");

  // Destroy either kind of owner while its callback is gated; its capture remains alive.
  for (bool inference : {false, true}) {
    auto gate = std::make_shared<Gate>();
    ReleaseGuard guard{gate};
    auto probe = std::make_shared<Probe>();
    auto cohort = std::make_unique<SelfPlayJobOrchestrator>(
        jobs, SelfPlayOrchestrationConfig{1, 1, 1, 0, {}});
    auto id =
        Add(*cohort, probe, 0, {}, {}, inference ? nullptr : gate, inference ? gate : nullptr);
    Require(cohort->Tick(0), "teardown reset");
    if (inference) {
      Drain(jobs);
      Require(cohort->Tick(1) && cohort->Tick(2), "teardown inference");
    }
    Started(gate);
    Require(cohort->Cancel(id) && !Snapshot(*cohort, id).frame &&
                cohort->Stats().inflight_jobs == 1,
            "policy/env cancellation keeps actual charge");
    Require(cohort->Tick(3) && cohort->Stats().inflight_jobs == 1 && !cohort->Retire(id),
            "cancel polling never waits or frees running work");
    cohort.reset();
    Require((inference ? probe->policies : probe->environments) == 1,
            "callback owner capture survives orchestrator destruction");
    gate->Open();
    Drain(jobs);
    Require(probe->environments == 0 && probe->policies == 0,
            "pool retirement releases late captures");
  }
}
void FailuresAndClocks() {
  JobSystem jobs{2};
  jobs.Start();
  for (auto mode : {PolicyMode::Throw, PolicyMode::Unavailable, PolicyMode::InvalidAction,
                    PolicyMode::WrongCount, PolicyMode::Deferred, PolicyMode::ChangedIdentity,
                    PolicyMode::UnknownStatus}) {
    SelfPlayJobOrchestrator owner(jobs, {2, 2, 2, 17, {}});
    auto p = std::make_shared<Probe>();
    const auto bad = Add(owner, p, 0, {}, mode), good = Add(owner, std::make_shared<Probe>());
    std::uint64_t tick = 0;
    Finish(jobs, owner, tick);
    const auto s = Snapshot(owner, bad);
    Require(s.phase == Phase::Failed && !s.frame &&
                s.error == ((mode == PolicyMode::Throw || mode == PolicyMode::Unavailable)
                                ? Error::PolicyUnavailable
                                : Error::PolicyInvalid),
            "policy failure/deferred/identity isolation without fallback");
    Require(Snapshot(owner, good).phase == Phase::Completed && p->resets == 1 &&
                p->policy_calls == 1,
            "healthy world survives failed provider");
  }
  for (auto mode : {EnvMode::ResetFalse, EnvMode::StepFalse, EnvMode::Duplicate}) {
    SelfPlayJobOrchestrator owner(jobs, {1, 1, 1, 0, {}});
    auto id = Add(owner, std::make_shared<Probe>(), 0, mode);
    std::uint64_t tick = 0;
    Finish(jobs, owner, tick);
    auto s = Snapshot(owner, id);
    Require(s.phase == Phase::Failed && s.error == Error::Environment && !s.frame &&
                s.environment_error == (mode == EnvMode::Duplicate ? SelfPlayJobError::InvalidOutput
                                                                   : SelfPlayJobError::Environment),
            "typed environment failure drops data");
  }
  SelfPlayOrchestrationConfig config{1, 1, 1, 0, {}};
  config.environment.maximum_steps = 1;
  SelfPlayJobOrchestrator limited(jobs, config);
  auto id = Add(limited, std::make_shared<Probe>());
  std::uint64_t tick = 0;
  Finish(jobs, limited, tick);
  auto s = Snapshot(limited, id);
  Require(s.phase == Phase::Truncated && s.frame && s.frame->step == 1 && !s.frame->done,
          "logical step limit is explicit truncation");
  Require(limited.Tick(tick++) && limited.Stats().submitted_last_tick == 0 && limited.Retire(id),
          "no automatic reset or replay");
  SelfPlayJobOrchestrator stopped(jobs, {1, 1, 1, 0, {}});
  id = Add(stopped, std::make_shared<Probe>());
  jobs.Stop();
  Require(stopped.Tick(0) && stopped.Stats().inflight_jobs == 0 &&
              Snapshot(stopped, id).phase == Phase::PendingReset,
          "stopped reset preserves pending world");
  jobs.Start();
  Require(stopped.Tick(1), "later host tick retries reset");
  Drain(jobs);
  Require(stopped.Tick(2) && Snapshot(stopped, id).frame_source_tick == 1,
          "reset keeps actual dispatch stamp");
  jobs.Stop();
  Require(stopped.Tick(3) && stopped.Stats().inflight_jobs == 0 &&
              Snapshot(stopped, id).phase == Phase::AwaitingPolicy,
          "stopped inference retains decision");
  jobs.Start();
  Require(stopped.Tick(4), "retry same held policy input tick");
  Drain(jobs);
  Require(stopped.Tick(5) && Snapshot(stopped, id).policy_source_tick == 3,
          "held policy capture time survives host progress");
  jobs.Stop();
  Require(stopped.Tick(6) && Snapshot(stopped, id).phase == Phase::ReadyStep,
          "stopped step keeps owning actions");
  jobs.Start();
  Require(stopped.Tick(7), "retry step on later host tick");
  Drain(jobs);
  Require(stopped.Tick(8), "adopt actual step");
  s = Snapshot(stopped, id);
  Require(s.frame && s.frame->step == 1 && s.frame_source_tick == 7 && s.policy_source_tick == 3,
          "independent policy and environment clocks");
  Require(stopped.Cancel(id), "cancel stopped-pool fixture");
  tick = 9;
  Finish(jobs, stopped, tick);
  SelfPlayJobOrchestrator high(jobs, {1, 1, 1, 0, {}});
  id = Add(high, std::make_shared<Probe>());
  Require(high.Tick(UINT64_MAX), "maximum host clock");
  Drain(jobs);
  fail_after = 0;
  const bool same = high.Tick(UINT64_MAX), back = high.Tick(0);
  fail_after = -1;
  Require(!same && !back && high.Stats().last_tick == UINT64_MAX && high.Cancel(id),
          "host fences never wrap");
}
void AdmissionAndAllocations() {
  JobSystem jobs{2};
  jobs.Start();
  for (unsigned field = 0; field < 10; ++field) {
    SelfPlayOrchestrationConfig c{1, 1, 1, 0, {}};
    if (field == 0)
      c.maximum_worlds = 0;
    if (field == 1)
      c.maximum_worlds = 65;
    if (field == 2)
      c.worlds_per_tick = 0;
    if (field == 3)
      c.worlds_per_tick = 2;
    if (field == 4)
      c.maximum_inflight_jobs = 0;
    if (field == 5)
      c.maximum_inflight_jobs = 2;
    if (field == 6)
      c.environment.maximum_agents = 1025;
    if (field == 7)
      c.environment.maximum_dimensions = 0;
    if (field == 8)
      c.environment.maximum_frame_bytes = 4U * 1024U * 1024U + 1;
    if (field == 9)
      c.environment.maximum_steps = 0;
    bool threw = false;
    try {
      SelfPlayJobOrchestrator bad(jobs, c);
    } catch (const std::invalid_argument &) {
      threw = true;
    }
    Require(threw, "constructor bounds");
  }
  SelfPlayJobOrchestrator full(jobs, {64, 3, 2, 0, {}});
  for (unsigned i = 0; i < 64; ++i)
    Require(Add(full, std::make_shared<Probe>()) == i + 1, "actual64world capacity");
  auto p = std::make_shared<Probe>();
  const auto rejected =
      full.AddWorld(std::make_unique<Environment>(p), std::make_unique<Policy>(p));
  Require(!rejected && p->environments == 0 && p->policies == 0,
          "capacity rejection consumes candidates");
  Require(!full.Retire(1) && !full.Cancel(999) && !full.Snapshot(999),
          "unknown/active lifecycle guards");
  for (unsigned i = 1; i <= 64; ++i)
    Require(full.Cancel(i), "cancel undispatched registration");
  std::uint64_t tick = 0;
  Finish(jobs, full, tick);
  for (unsigned i = 1; i <= 64; ++i)
    Require(full.Retire(i), "retire cancelled registration");
  unsigned add_faults = 0;
  for (long allowance = 0; allowance < 128; ++allowance) {
    SelfPlayJobOrchestrator trial(jobs, {1, 1, 1, 7, {}});
    auto probe = std::make_shared<Probe>();
    auto env = std::make_unique<Environment>(probe);
    auto policy = std::make_unique<Policy>(probe);
    std::optional<SelfPlayWorldId> admitted;
    bool threw = false;
    fail_after = allowance;
    try {
      admitted = trial.AddWorld(std::move(env), std::move(policy));
    } catch (const std::bad_alloc &) {
      threw = true;
    }
    fail_after = -1;
    if (threw) {
      ++add_faults;
      Require(trial.Stats().registered_worlds == 0 && trial.Stats().inflight_jobs == 0 &&
                  probe->environments == 0 && probe->policies == 0,
              "faulted admission consumes candidates and preserves registration/ID");
      Require(Add(trial, std::make_shared<Probe>()) == 1, "same ID admission retry");
    } else {
      Require(admitted == 1, "successful owning admission sweep");
      break;
    }
  }
  Require(add_faults >= 3, "actual AddWorld allocation faults counted");
  unsigned tick_faults = 0, partial = 0;
  for (long allowance = 0; allowance < 128; ++allowance) {
    SelfPlayJobOrchestrator trial(jobs, {2, 2, 2, 0, {}});
    auto a = std::make_shared<Probe>(), b = std::make_shared<Probe>();
    Add(trial, a);
    Add(trial, b);
    auto g1 = std::make_shared<Gate>(), g2 = std::make_shared<Gate>();
    ReleaseGuard guard1{g1}, guard2{g2};
    auto h1 = Block(jobs, g1), h2 = Block(jobs, g2);
    Started(g1);
    Started(g2);
    bool threw = false, accepted = false;
    fail_after = allowance;
    try {
      accepted = trial.Tick(0);
    } catch (const std::bad_alloc &) {
      threw = true;
    }
    fail_after = -1;
    const auto stats = trial.Stats();
    Require(stats.last_tick == 0 && stats.inflight_jobs <= 2 && stats.submitted_last_tick <= 2,
            "partially published tick remains charged and consumed");
    if (threw) {
      ++tick_faults;
      if (stats.inflight_jobs == 1)
        ++partial;
    } else
      Require(accepted && stats.inflight_jobs == 2,
              "tick sweep reaches successful two-job dispatch");
    fail_after = 0;
    const bool retry = trial.Tick(0);
    fail_after = -1;
    Require(!retry, "partial tick never replays same host budget");
    g1->Open();
    g2->Open();
    std::uint64_t next = 1;
    Finish(jobs, trial, next);
    Require(a->resets == 1 && b->resets == 1 && a->policy_calls == 4 && b->policy_calls == 4,
            "later tick resumes partial work without duplicate simulation");
    (void)h1;
    (void)h2;
    if (!threw)
      break;
  }
  Require(tick_faults >= 3 && partial > 0, "counted actual partially committed tick faults");
  SelfPlayJobOrchestrator worker(jobs, {1, 1, 1, 0, {}});
  const auto id = Add(worker, std::make_shared<Probe>());
  bool refused = false;
  nexora::core::JobDescriptor descriptor;
  descriptor.function = [&](const auto &) {
    bool ctor = false;
    try {
      SelfPlayJobOrchestrator bad(jobs, {1, 1, 1, 0, {}});
    } catch (const std::invalid_argument &) {
      ctor = true;
    }
    refused = ctor && !worker.Tick(0) && !worker.Cancel(id) && !worker.Retire(id) &&
              !worker.Snapshot(id) &&
              !worker.AddWorld(std::make_unique<Environment>(std::make_shared<Probe>()),
                               std::make_unique<Policy>(std::make_shared<Probe>()));
  };
  auto h = jobs.Submit(std::move(descriptor));
  jobs.Wait(h);
  Require(refused && !worker.Stats().last_tick, "same-pool worker refuses before publication");
}
void Limits() {
  Cancellation();
  FailuresAndClocks();
  AdmissionAndAllocations();
  std::cout
      << "SELF_PLAY_ORCHESTRATION_LIMITS parallel_gates=1 charged_cancel=1 independent_progress=1 "
         "retire_after_terminal=1 unique_world_ids=1 policy_reaping=1 worker_reap_refusal=1 "
         "no_wait_teardown=1 "
         "owned_late_callbacks=1 policy_failures=1 native_deferred_failure=1 "
         "environment_failures=1 "
         "truncation=1 stopped_retry=1 separate_clocks=1 fences64=1 ctor_bounds=1 capacity64=1 "
         "consumed_candidates=1 counted_add_faults=1 counted_partial_tick_faults=1 "
         "consumed_failed_tick=1 "
         "later_tick_recovery=1 no_replay=1 worker_refusal=1\n";
}
void OptionalTick(std::optional<std::uint64_t> tick) {
  if (tick)
    std::cout << *tick;
  else
    std::cout << "null";
}
void Wire() {
  JobSystem jobs{2};
  jobs.Start();
  std::uint64_t seed{};
  unsigned n = 0;
  while (std::cin >> seed) {
    SelfPlayJobOrchestrator owner(jobs, {3, 2, 2, seed, {}});
    for (unsigned i = 0; i < 3; ++i)
      Add(owner, std::make_shared<Probe>(), i);
    bool done = false;
    for (std::uint64_t tick = 0; tick < 512; ++tick) {
      Drain(jobs);
      Require(owner.Tick(tick), "wire actual orchestration tick");
      const auto stats = owner.Stats();
      for (unsigned world = 1; world <= 3; ++world) {
        auto s = Snapshot(owner, world);
        std::cout << "{\"n\":" << n << ",\"tick\":" << tick << ",\"world\":" << s.id
                  << ",\"seed\":" << s.seed << ",\"epoch\":" << s.epoch
                  << ",\"phase\":" << unsigned(s.phase) << ",\"error\":" << unsigned(s.error)
                  << ",\"frame_tick\":";
        OptionalTick(s.frame_source_tick);
        std::cout << ",\"policy_tick\":";
        OptionalTick(s.policy_source_tick);
        std::cout << ",\"inflight\":" << stats.inflight_jobs
                  << ",\"serviced\":" << stats.serviced_last_tick
                  << ",\"submitted\":" << stats.submitted_last_tick
                  << ",\"collected\":" << stats.collected_last_tick
                  << ",\"terminals\":" << stats.terminal_worlds << ",\"frame\":";
        if (!s.frame)
          std::cout << "null";
        else {
          const auto &f = *s.frame;
          std::cout << "{\"step\":" << f.step << ",\"done\":" << f.done << ",\"rows\":[";
          for (std::size_t i = 0; i < f.observations.size(); ++i) {
            if (i)
              std::cout << ',';
            std::cout << '[' << f.observations[i].agent << ',' << f.observations[i].values[0] << ','
                      << f.observations[i].values[1] << ',' << f.rewards[i] << ']';
          }
          std::cout << "]}";
        }
        std::cout << "}\n";
      }
      if (stats.terminal_worlds == 3) {
        done = true;
        break;
      }
    }
    Require(done, "wire finite cohort");
    ++n;
  }
}
#ifdef NEXORA_TEST_SELF_PLAY_ONNX
void Onnx(const std::filesystem::path &root) {
  using namespace nexora::ai::inference;
  std::ifstream file(root / "valid.onnx", std::ios::binary | std::ios::ate);
  Require(file.good(), "open actual ONNX fixture");
  const auto size = file.tellg();
  Require(size > 0 && size < 1024 * 1024, "bounded fixture");
  std::vector<std::byte> bytes(static_cast<std::size_t>(size));
  file.seekg(0);
  file.read(reinterpret_cast<char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  Require(file.good(), "read actual model");
  OnnxPolicyConfig config;
  config.policy_id = "cohort-onnx";
  config.version = 7;
  config.observation_dimensions = 2;
  config.max_batch = 8;
  config.actions = ActionTable();
  JobSystem jobs{2};
  jobs.Start();
  std::array<unsigned, 3> selected{};
  for (std::uint64_t n = 0; n < 32; ++n)
    Cohort(
        jobs, n, 1 + n % 3, 1 + (n / 3) % 3, false,
        [&](unsigned, const auto &) { return CreateOnnxPolicyRuntime(bytes, config); }, selected);
  Require(std::all_of(selected.begin(), selected.end(), [](auto x) { return x > 0; }),
          "actual ONNX all three action columns");
  std::cout << "SELF_PLAY_ORCHESTRATION_ONNX actual_cpu_model=1 cohorts32=1 "
               "independent_sessions3=1 steps384=1 "
               "policy_jobs=1 environment_jobs=1 scalar_argmax=1 all_columns=1 exact_frames=1 "
               "held_policy_clock=1 later_environment_clock=1 global_budget=1 owning=1\n";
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
      throw std::invalid_argument("unknown orchestration test mode");
    return 0;
  } catch (const std::exception &e) {
    fail_after = -1;
    std::cerr << e.what() << '\n';
    return 1;
  }
}
