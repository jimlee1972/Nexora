#include "Nexora/AI/PolicyJobs.h"
#include "Nexora/AI/SelfPlayOrchestration.h"
#ifdef NEXORA_TEST_SELF_PLAY_ONNX
#include "Nexora/AIInference/OnnxPolicyRuntime.h"
#endif
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <iomanip>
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
enum class EnvMode { Normal, ResetFalse, StepFalse, Duplicate, EmptyDone };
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
    if (mode == EnvMode::EmptyDone)
      return {};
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
    if (mode == EnvMode::EmptyDone)
      return {};
    return {x[0] * .5 + step * .25, x[1] * .5 + step * .25};
  }
  bool Done() const override {
    Call();
    return mode == EnvMode::EmptyDone || step >= 4;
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
void RowsEqual(std::span<const PolicyObservation> a, std::span<const PolicyObservation> b) {
  Require(a.size() == b.size(), "owning ordered row count");
  for (std::size_t i = 0; i < a.size(); ++i)
    Require(a[i].agent == b[i].agent && a[i].values == b[i].values, "complete owning rows");
}
SelfPlayOrchestrationConfig Config(std::uint64_t seed = 0) {
  SelfPlayOrchestrationConfig c{3, 2, 2, seed, {}};
  c.recording.enabled = true;
  return c;
}
std::string Hex(std::span<const std::byte> bytes) {
  constexpr char digits[] = "0123456789abcdef";
  std::string text;
  text.reserve(bytes.size() * 2);
  for (auto b : bytes) {
    const auto value = std::to_integer<unsigned>(b);
    text.push_back(digits[value >> 4]);
    text.push_back(digits[value & 15]);
  }
  return text;
}
std::optional<std::vector<std::byte>> Unhex(std::string_view text) {
  if (text == "-")
    return std::vector<std::byte>{};
  if (text.size() % 2 || text.size() > SelfPlayExperienceMaximumBytes * 2)
    return {};
  auto digit = [](char c) {
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
  };
  std::vector<std::byte> bytes;
  bytes.reserve(text.size() / 2);
  for (std::size_t i = 0; i < text.size(); i += 2) {
    auto a = digit(text[i]), b = digit(text[i + 1]);
    if (a < 0 || b < 0)
      return {};
    bytes.push_back(std::byte(a * 16 + b));
  }
  return bytes;
}
std::vector<std::byte> Packet(const SelfPlayExperience &experience) {
  auto packet = EncodeSelfPlayExperience(experience, SelfPlayExperienceMaximumBytes);
  Require(packet.has_value() && SelfPlayExperienceEncodedSize(experience) == packet->size(),
          "complete measured packet");
  auto decoded = DecodeSelfPlayExperience(*packet, SelfPlayExperienceMaximumBytes);
  Require(decoded.has_value(), "owning packet decode");
  auto again = EncodeSelfPlayExperience(*decoded, SelfPlayExperienceMaximumBytes);
  Require(again && *again == *packet, "canonical bit-preserving codec roundtrip");
  Require(decoded->world == experience.world && decoded->seed == experience.seed &&
              decoded->epoch == experience.epoch && decoded->policy_id == experience.policy_id &&
              decoded->policy_version == experience.policy_version &&
              decoded->operation == experience.operation &&
              decoded->environment_source_tick == experience.environment_source_tick &&
              decoded->observation_source_tick == experience.observation_source_tick &&
              decoded->policy_source_tick == experience.policy_source_tick &&
              decoded->truncated == experience.truncated && decoded->actions == experience.actions,
          "complete source/policy/action metadata");
  RowsEqual(decoded->before, experience.before);
  Equal(decoded->after, experience.after);
  return std::move(*packet);
}
void SnapshotEqual(const SelfPlayJobWorldSnapshot &a, const SelfPlayJobWorldSnapshot &b) {
  Require(a.id == b.id && a.seed == b.seed && a.epoch == b.epoch && a.phase == b.phase &&
              a.error == b.error && a.environment_error == b.environment_error &&
              a.frame_source_tick == b.frame_source_tick &&
              a.policy_source_tick == b.policy_source_tick && bool(a.frame) == bool(b.frame),
          "recording preserves legacy phases/source clocks");
  if (a.frame)
    Equal(*a.frame, *b.frame);
}
void Cohort(JobSystem &jobs, std::uint64_t seed, std::size_t budget, std::size_t cap, bool real,
            const Factory &factory, std::array<unsigned, 3> &selected) {
  auto c = Config(seed);
  c.worlds_per_tick = budget;
  c.maximum_inflight_jobs = cap;
  auto off = c;
  off.recording.enabled = false;
  std::array<std::shared_ptr<Probe>, 3> probes;
  std::vector<SelfPlayExperience> owned;
  {
    SelfPlayJobOrchestrator recorded(jobs, c), legacy(jobs, off);
    std::array<std::optional<SelfPlayFrame>, 3> reference;
    std::array<std::optional<std::uint64_t>, 3> source;
    std::vector<std::unique_ptr<Environment>> controls;
    std::vector<std::unique_ptr<SelfPlayBridge>> bridges;
    for (unsigned i = 0; i < 3; ++i) {
      probes[i] = std::make_shared<Probe>();
      auto id = recorded.AddWorld(std::make_unique<Environment>(probes[i]), factory(i, probes[i]));
      Require(id == i + 1 && Add(legacy, std::make_shared<Probe>(), real ? 0 : i) == id,
              "same deterministic world admission");
      controls.push_back(std::make_unique<Environment>(std::make_shared<Probe>()));
      bridges.push_back(std::make_unique<SelfPlayBridge>(*controls.back()));
    }
    bool complete = false;
    for (std::uint64_t tick = 0; tick < 512; ++tick) {
      Drain(jobs);
      Require(recorded.Tick(tick) && legacy.Tick(tick), "co-running record/default ticks");
      const auto a = recorded.Stats(), b = legacy.Stats();
      Require(a.registered_worlds == b.registered_worlds && a.inflight_jobs == b.inflight_jobs &&
                  a.terminal_worlds == b.terminal_worlds &&
                  a.serviced_last_tick == b.serviced_last_tick &&
                  a.submitted_last_tick == b.submitted_last_tick &&
                  a.collected_last_tick == b.collected_last_tick && a.last_tick == b.last_tick &&
                  a.inflight_jobs <= cap,
              "recording adds no jobs or phase transitions");
      for (unsigned i = 0; i < 3; ++i) {
        const auto s = Snapshot(recorded, i + 1);
        SnapshotEqual(s, Snapshot(legacy, i + 1));
        Require(!legacy.TakeExperience(i + 1), "recording OFF has no output");
        auto event = recorded.TakeExperience(i + 1);
        if (!event)
          continue;
        Require(!recorded.TakeExperience(i + 1) && event->world == i + 1 && event->epoch == 1 &&
                    event->seed == s.seed && event->policy_version == 7 &&
                    event->policy_id == (real ? "experience-onnx" : "common-policy") &&
                    event->environment_source_tick == s.frame_source_tick,
                "exact owning record and cached policy identity");
        if (!reference[i]) {
          Require(event->operation == SelfPlayJobOperation::Reset && event->before.empty() &&
                      event->actions.empty() && !event->observation_source_tick &&
                      !event->policy_source_tick && !event->truncated,
                  "reset record has no invented prior state");
          reference[i] = bridges[i]->Reset(s.seed);
        } else {
          const auto actions = ControlActions(*reference[i], real ? 0 : i);
          Require(event->operation == SelfPlayJobOperation::Step && event->actions == actions &&
                      event->observation_source_tick == source[i] &&
                      event->policy_source_tick == s.policy_source_tick &&
                      event->observation_source_tick < event->policy_source_tick &&
                      *event->policy_source_tick < event->environment_source_tick,
                  "actual applied actions and three capture clocks");
          RowsEqual(event->before, reference[i]->observations);
          for (const auto &action : actions)
            ++selected[action.action_id / 10 - 1];
          reference[i] = bridges[i]->Step(actions);
        }
        Equal(event->after, *reference[i]);
        Equal(event->after, *s.frame);
        Require(!event->truncated, "natural completion is not truncation");
        source[i] = event->environment_source_tick;
        (void)Packet(*event);
        owned.push_back(std::move(*event));
      }
      if (a.terminal_worlds == 3) {
        complete = true;
        break;
      }
    }
    Require(complete && owned.size() == 15, "every reset and step delivered exactly once");
    for (unsigned i = 0; i < 3; ++i) {
      Require(recorded.Retire(i + 1) && legacy.Retire(i + 1),
              "consumed terminal record permits retirement");
      Require(probes[i]->resets == 1 && probes[i]->main_env == 0 && probes[i]->main_policy == 0 &&
                  (!real ? probes[i]->policy_calls == 4 : true),
              "exclusive native callbacks and no replay");
    }
  }
  for (const auto &p : probes)
    Require(p->environments == 0 && p->policies == 0, "callback ownership retired");
  for (const auto &event : owned)
    (void)Packet(event);
}
void Model() {
  JobSystem jobs{2};
  jobs.Start();
  std::array<unsigned, 3> selected{};
  for (std::uint64_t n = 0; n < 256; ++n)
    Cohort(
        jobs, n == 255 ? UINT64_MAX : n * 7919, 1 + n % 3, 1 + (n / 3) % 3, false,
        [](unsigned i, const auto &p) { return std::make_unique<Policy>(p, i); }, selected);
  Require(std::all_of(selected.begin(), selected.end(), [](auto n) { return n > 0; }),
          "all action columns");
  std::cout
      << "SELF_PLAY_EXPERIENCE_MODEL cohorts256=1 worlds3=1 frames3840=1 recorded_vs_default=1 "
         "no_extra_jobs=1 before_actions_after=1 policy_identity=1 three_clocks=1 reset_records=1 "
         "terminal_records=1 codec_roundtrip=1 owning_teardown=1 worker_only=1 no_replay=1\n";
}
void ConsumeUntilDone(JobSystem &jobs, SelfPlayJobOrchestrator &owner, std::uint64_t &tick) {
  for (unsigned i = 0; i < 512; ++i) {
    Drain(jobs);
    Require(owner.Tick(tick++), "later consumer tick");
    for (std::uint64_t id = 1; id <= 3; ++id)
      (void)owner.TakeExperience(id);
    const auto s = owner.Stats();
    if (s.terminal_worlds == s.registered_worlds)
      return;
  }
  throw std::runtime_error("consumer failed to finish");
}
void Backpressure() {
  JobSystem jobs{2};
  jobs.Start();
  auto c = Config();
  c.environment.maximum_steps = 1;
  SelfPlayJobOrchestrator owner(jobs, c);
  std::array<std::shared_ptr<Probe>, 3> probes;
  for (auto &p : probes) {
    p = std::make_shared<Probe>();
    Add(owner, p);
  }
  std::array<unsigned, 3> counts{};
  for (std::uint64_t tick = 0; tick < 100; ++tick) {
    Drain(jobs);
    Require(owner.Tick(tick) && owner.Stats().inflight_jobs <= 2, "bounded slow-consumer work");
    for (unsigned i = 1; i < 3; ++i) {
      auto s = Snapshot(owner, i + 1);
      if (s.phase == Phase::Truncated && counts[i] == 1)
        Require(!owner.Retire(i + 1), "terminal event cannot be silently retired");
      if (auto event = owner.TakeExperience(i + 1)) {
        (void)Packet(*event);
        ++counts[i];
      }
    }
  }
  Require(probes[0]->resets == 1 && probes[0]->policy_calls == 0 &&
              Snapshot(owner, 1).frame->step == 0 && counts[1] == 2 && counts[2] == 2,
          "held reset event pauses only its own world");
  auto reset = owner.TakeExperience(1);
  Require(reset && reset->after.step == 0 && !owner.TakeExperience(1),
          "one owning unconsumed slot");
  std::uint64_t tick = 100;
  bool completed = false;
  for (unsigned i = 0; i < 32; ++i) {
    Drain(jobs);
    Require(owner.Tick(tick++), "released backpressure progress");
    auto s = Snapshot(owner, 1);
    if (s.phase == Phase::Truncated) {
      Require(!owner.Retire(1) && !owner.Cancel(1),
              "terminal cancellation contract and unconsumed retention");
      auto event = owner.TakeExperience(1);
      Require(event && event->truncated && !event->after.done && event->after.step == 1,
              "explicit final truncation record");
      (void)Packet(*event);
      completed = true;
      break;
    }
  }
  Require(completed, "released world eventually completes");
  for (unsigned id = 1; id <= 3; ++id)
    Require(owner.Retire(id), "consumer retirement");

  auto one = Config();
  one.maximum_worlds = one.worlds_per_tick = one.maximum_inflight_jobs = 1;
  SelfPlayJobOrchestrator ready(jobs, one);
  const auto id = Add(ready, std::make_shared<Probe>());
  Require(ready.Tick(0), "ready cancel reset");
  Drain(jobs);
  Require(ready.Tick(1) && ready.Cancel(id), "cancel unconsumed nonterminal event");
  Require(!ready.TakeExperience(id) && !Snapshot(ready, id).frame && ready.Tick(2) &&
              ready.Retire(id),
          "cancel suppresses ready data");

  // Queued work stays charged, and neither queued nor already-collected data escapes cancellation.
  JobSystem single{1};
  single.Start();
  auto gate = std::make_shared<Gate>();
  ReleaseGuard guard{gate};
  auto block = Block(single, gate);
  Started(gate);
  SelfPlayJobOrchestrator queued(single, one);
  auto probe = std::make_shared<Probe>();
  const auto queued_id = Add(queued, probe);
  Require(queued.Tick(0) && queued.Cancel(queued_id) && queued.Stats().inflight_jobs == 1 &&
              !queued.Retire(queued_id),
          "queued cancellation retains actual work");
  gate->Open();
  Drain(single);
  Require(queued.Tick(1) && queued.Retire(queued_id) && !queued.TakeExperience(queued_id) &&
              probe->resets == 0,
          "queued cancellation exports nothing");
  (void)block;

  SelfPlayJobOrchestrator worker(jobs, one);
  const auto worker_id = Add(worker, std::make_shared<Probe>());
  Require(worker.Tick(0), "worker take setup");
  Drain(jobs);
  Require(worker.Tick(1), "worker take publication");
  bool refused = false;
  nexora::core::JobDescriptor d;
  d.function = [&](const auto &) { refused = !worker.TakeExperience(worker_id); };
  auto h = jobs.Submit(std::move(d));
  jobs.Wait(h);
  Require(refused && worker.TakeExperience(worker_id).has_value(),
          "same-pool take refuses without consuming");
  std::uint64_t worker_tick = 2;
  ConsumeUntilDone(jobs, worker, worker_tick);
  Require(worker.Retire(worker_id),
          "worker-refused event still permits ordinary consumer completion");
}
void PublicationFaults(bool step) {
  JobSystem jobs{2};
  jobs.Start();
  unsigned faults = 0;
  for (long allowance = 0; allowance < 128; ++allowance) {
    auto c = Config();
    c.maximum_worlds = c.worlds_per_tick = c.maximum_inflight_jobs = 1;
    c.environment.maximum_steps = 1;
    SelfPlayJobOrchestrator owner(jobs, c);
    auto probe = std::make_shared<Probe>();
    const auto id = Add(owner, probe);
    Require(owner.Tick(0), "publication fault reset");
    Drain(jobs);
    std::uint64_t target = 1;
    if (step) {
      Require(owner.Tick(1), "initial reset publication");
      Require(owner.TakeExperience(id).has_value(), "take initial reset");
      Require(owner.Tick(2), "dispatch policy");
      Drain(jobs);
      Require(owner.Tick(3) && owner.Tick(4), "prepare actual step");
      Drain(jobs);
      target = 5;
    }
    const auto before = Snapshot(owner, id);
    const auto calls = probe->env_calls.load(), policy_calls = probe->policy_calls.load();
    bool threw = false, accepted = false;
    fail_after = allowance;
    try {
      accepted = owner.Tick(target);
    } catch (const std::bad_alloc &) {
      threw = true;
    }
    fail_after = -1;
    if (threw) {
      ++faults;
      SnapshotEqual(Snapshot(owner, id), before);
      Require(owner.Stats().last_tick == target && owner.Stats().inflight_jobs == 0 &&
                  owner.Stats().collected_last_tick == 1 && !owner.TakeExperience(id),
              "collected frame retained privately through failed publication");
      fail_after = 0;
      const bool duplicate = owner.Tick(target);
      fail_after = -1;
      Require(!duplicate, "failed host tick cannot replay");
      Require(owner.Tick(target + 1) && owner.Stats().collected_last_tick == 0,
              "later tick publishes same collected result without recollection");
    } else
      Require(accepted, "publication sweep reaches success");
    if (step)
      Require(!owner.Retire(id), "unconsumed terminal record blocks retirement");
    auto event = owner.TakeExperience(id);
    Require(event.has_value() && event->after.step == (step ? 1U : 0U) &&
                event->environment_source_tick == (step ? 4U : 0U),
            "original frame and source tick survive publication retry");
    Equal(event->after, *Snapshot(owner, id).frame);
    if (step) {
      Require(event->truncated && event->observation_source_tick == 0 &&
                  event->policy_source_tick == 2 && event->actions == ControlActions(*before.frame),
              "actions and prior observation survive allocation failures");
      RowsEqual(event->before, before.frame->observations);
      Require(owner.Retire(id), "consume then retire");
    }
    Require(probe->env_calls == calls && probe->policy_calls == policy_calls && probe->resets == 1,
            "no simulation or policy callback replay");
    (void)Packet(*event);
    if (!threw)
      break;
  }
  Require(faults >= 3, "actual publication allocation failures counted");
}
void RecordingBounds() {
  JobSystem jobs{1};
  jobs.Start();
  auto c = Config();
  c.maximum_worlds = c.worlds_per_tick = c.maximum_inflight_jobs = 1;
  for (auto bytes : {std::size_t(0), SelfPlayExperienceMaximumBytes + 1}) {
    auto invalid = c;
    invalid.recording.maximum_experience_bytes = bytes;
    bool threw = false;
    try {
      SelfPlayJobOrchestrator bad(jobs, invalid);
    } catch (const std::invalid_argument &) {
      threw = true;
    }
    Require(threw, "enabled recording bounds");
  }
  c.recording.maximum_experience_bytes = 1;
  SelfPlayJobOrchestrator quota(jobs, c);
  auto probe = std::make_shared<Probe>();
  const auto id = Add(quota, probe);
  Require(quota.Tick(0), "quota reset submitted");
  Drain(jobs);
  Require(quota.Tick(1), "quota result collected");
  const auto s = Snapshot(quota, id);
  Require(s.phase == Phase::Failed && s.error == Error::RecordingCapacity && !s.frame &&
              !quota.TakeExperience(id) && probe->resets == 1 && quota.Retire(id),
          "explicit recording capacity failure never silently drops a successful record");
  c.recording.maximum_experience_bytes = 2U * 1024U * 1024U;
  SelfPlayJobOrchestrator cancelled(jobs, c);
  const auto other = Add(cancelled, std::make_shared<Probe>());
  Require(cancelled.Tick(0), "staged cancel reset");
  Drain(jobs);
  bool failed = false;
  fail_after = 0;
  try {
    cancelled.Tick(1);
  } catch (const std::bad_alloc &) {
    failed = true;
  }
  fail_after = -1;
  Require(failed && cancelled.Stats().inflight_jobs == 0 && cancelled.Cancel(other) &&
              cancelled.Tick(2) && !cancelled.TakeExperience(other) && cancelled.Retire(other),
          "cancel discards already-collected unpublished data");
  SelfPlayJobOrchestrator empty(jobs, c);
  auto empty_probe = std::make_shared<Probe>();
  const auto done_id = Add(empty, empty_probe, 0, EnvMode::EmptyDone);
  Require(empty.Tick(0), "empty completed reset dispatched");
  Drain(jobs);
  Require(empty.Tick(1) && !empty.Retire(done_id), "empty terminal reset retains its record");
  auto event = empty.TakeExperience(done_id);
  Require(event && event->operation == SelfPlayJobOperation::Reset && event->after.done &&
              event->after.observations.empty() && event->after.rewards.empty() &&
              empty_probe->policy_calls == 0 && empty.Retire(done_id),
          "empty reset completion exports without an invented decision");
  (void)Packet(*event);
}
SelfPlayExperience Example() {
  SelfPlayExperience e;
  e.operation = SelfPlayJobOperation::Step;
  e.world = 7;
  e.epoch = 1;
  e.seed = UINT64_MAX;
  e.policy_version = 7;
  e.policy_id = "common-policy";
  e.observation_source_tick = 0;
  e.policy_source_tick = 2;
  e.environment_source_tick = 4;
  e.before = {{11, {1, 1}}, {29, {-1, -1}}};
  e.actions = ActionTable();
  e.actions.resize(2);
  e.after = {1, {{11, {2, 1}}, {29, {-1, -1}}}, {1.25, -.25}, false};
  return e;
}
void Put(std::vector<std::byte> &bytes, std::size_t offset, std::uint64_t value,
         std::size_t width) {
  for (std::size_t i = 0; i < width; ++i)
    bytes[offset + i] = std::byte((value >> (8 * i)) & 255);
}
void Crc(std::vector<std::byte> &bytes) {
  std::uint32_t crc = ~0U;
  for (std::size_t i = 0; i < bytes.size(); ++i) {
    crc ^= i >= 12 && i < 16 ? 0U : std::to_integer<std::uint8_t>(bytes[i]);
    for (unsigned j = 0; j < 8; ++j)
      crc = crc & 1 ? (crc >> 1) ^ 0xedb88320U : crc >> 1;
  }
  Put(bytes, 12, ~crc, 4);
}
void CodecBounds() {
  auto e = Example();
  auto packet = Packet(e);
  auto refuse = [&](const std::vector<std::byte> &bytes) {
    fail_after = 0;
    const auto result = DecodeSelfPlayExperience(bytes, SelfPlayExperienceMaximumBytes);
    fail_after = -1;
    Require(!result, "malformed packet rejected before output allocation");
  };
  for (std::size_t length = 0; length < packet.size(); ++length)
    refuse(std::vector<std::byte>(packet.begin(), packet.begin() + length));
  auto change = [&](std::size_t offset, std::uint64_t value, std::size_t width) {
    auto bad = packet;
    Put(bad, offset, value, width);
    Crc(bad);
    refuse(bad);
  };
  change(0, 0, 4);
  change(4, 2, 2);
  change(6, 9, 2);
  change(6, 7, 2);
  change(8, packet.size() - 1, 4);
  change(16, 0, 8);
  change(24, 0, 8);
  change(40, 0, 8);
  change(48, 0, 8);
  change(48, 1000001, 8);
  change(64, 2, 8);
  change(72, 4, 8);
  change(80, 0, 4);
  change(80, 129, 4);
  change(84, 1025, 4);
  change(84, 0, 4);
  change(88, 0, 4);
  change(88, 1025, 4);
  change(92, 1, 4);
  change(96, 0, 1);
  const std::size_t row = 96 + e.policy_id.size(), action = row + 40, after = action + 136;
  change(row, 0, 8);
  change(row + 20, 11, 8);
  change(row + 8, 0, 4);
  change(row + 8, 257, 4);
  change(row + 12, 0x7fc00000, 4);
  change(action + 4, 3, 1);
  change(action + 5, 1, 1);
  change(action + 36, std::bit_cast<std::uint64_t>(-1.), 8);
  change(action + 12, 0x7ff0000000000000ULL, 8);
  change(after + 28, 11, 8);
  change(after + 8, 257, 4);
  change(after + 20, 0x7ff8000000000000ULL, 8);
  auto checksum = packet;
  checksum.back() ^= std::byte{1};
  refuse(checksum);
  auto trailing = packet;
  trailing.push_back(std::byte{0});
  Put(trailing, 8, trailing.size(), 4);
  Crc(trailing);
  refuse(trailing);
  fail_after = 0;
  const auto short_encode = EncodeSelfPlayExperience(e, packet.size() - 1);
  const auto short_decode = DecodeSelfPlayExperience(packet, packet.size() - 1);
  fail_after = -1;
  Require(!short_encode && !short_decode && !EncodeSelfPlayExperience(e, 0) &&
              !DecodeSelfPlayExperience(packet, SelfPlayExperienceMaximumBytes + 1),
          "exact byte limits before allocation");
  auto bits = Example();
  bits.before[0].values = {-0.F, std::numeric_limits<float>::denorm_min(),
                           std::numeric_limits<float>::max()};
  bits.actions[0] = {
      0,
      {{-0., std::numeric_limits<double>::denorm_min(), std::numeric_limits<double>::max()},
       -0.,
       {0, 0, -0.},
       CharacterMovementMode::Disabled,
       UINT32_MAX}};
  bits.after.observations = {{90, {-0.F, std::numeric_limits<float>::denorm_min()}}, {91, {1}}};
  bits.after.rewards = {-0., std::numeric_limits<double>::denorm_min()};
  bits.truncated = true;
  auto raw = Packet(bits);
  auto decoded = DecodeSelfPlayExperience(raw);
  raw.assign(raw.size(), std::byte{0});
  Require(decoded && std::signbit(decoded->before[0].values[0]) &&
              std::signbit(decoded->after.rewards[0]),
          "finite IEEE bits and ownership survive source destruction");
  auto empty = Example();
  empty.after.observations.clear();
  empty.after.rewards.clear();
  empty.after.done = true;
  (void)Packet(empty);
  auto large = Example();
  large.policy_id.assign(128, 'x');
  large.world = large.epoch = large.seed = large.policy_version = UINT64_MAX;
  large.observation_source_tick = UINT64_MAX - 2;
  large.policy_source_tick = UINT64_MAX - 1;
  large.environment_source_tick = UINT64_MAX;
  large.after.step = 1000000;
  large.truncated = true;
  large.before.clear();
  large.actions.clear();
  large.after.observations.clear();
  large.after.rewards.clear();
  for (unsigned i = 0; i < 1024; ++i) {
    large.before.push_back({i + 1, std::vector<float>(256, float(i))});
    large.actions.push_back({0, {}});
    large.after.observations.push_back({i + 1025, std::vector<float>(256, float(i))});
    large.after.rewards.push_back(i);
  }
  const auto size = SelfPlayExperienceEncodedSize(large);
  Require(size && *size == 2199776, "actual1024rows256dimensions128policy packet boundary");
  fail_after = 0;
  const auto limited = EncodeSelfPlayExperience(large);
  fail_after = -1;
  Require(!limited, "default published byte quota");
  (void)Packet(large);
  auto invalid = e;
  invalid.actions.pop_back();
  fail_after = 0;
  const auto bad = EncodeSelfPlayExperience(invalid);
  fail_after = -1;
  Require(!bad, "ordered action count rejects without allocation");
}
void Limits() {
  Backpressure();
  PublicationFaults(false);
  PublicationFaults(true);
  RecordingBounds();
  CodecBounds();
  std::cout << "SELF_PLAY_EXPERIENCE_LIMITS one_slot=1 slow_consumer=1 independent_worlds=1 "
               "global_budget=1 terminal_retire=1 "
               "cancel_ready_queued_staged=1 worker_take_refusal=1 "
               "counted_reset_publication_faults=1 counted_step_publication_faults=1 "
               "retained_collected_result=1 old_snapshot_preserved=1 later_tick_delivery=1 "
               "no_callback_replay=1 quota_error=1 config_bounds=1 "
               "decode_preflight_noalloc=1 malformed_matrix=1 crc_extent=1 reserved=1 "
               "source_order=1 ieee_bits=1 owning=1 empty_reset_done=1 maximum_rows_dimensions=1 "
               "byte_limits=1\n";
}
void Wire() {
  JobSystem jobs{2};
  jobs.Start();
  std::uint64_t seed{};
  unsigned n = 0;
  while (std::cin >> seed) {
    auto c = Config(seed);
    c.environment.maximum_steps = 3 + (seed & 1);
    SelfPlayJobOrchestrator owner(jobs, c);
    std::array<bool, 3> final_consumed{};
    for (unsigned i = 0; i < 3; ++i)
      Add(owner, std::make_shared<Probe>(), i);
    bool done = false;
    for (std::uint64_t tick = 0; tick < 512; ++tick) {
      Drain(jobs);
      Require(owner.Tick(tick), "actual recorded producer tick");
      for (std::uint64_t id = 1; id <= 3; ++id)
        if ((tick + id) % 4 == 0) {
          if (auto event = owner.TakeExperience(id)) {
            auto packet = EncodeSelfPlayExperience(*event);
            Require(packet.has_value(), "actual event encoded");
            final_consumed[id - 1] = event->after.done || event->truncated;
            std::cout << "{\"n\":" << n << ",\"tick\":" << tick << ",\"world\":" << id
                      << ",\"packet\":\"" << Hex(*packet) << "\"}\n";
          }
        }
      if (std::all_of(final_consumed.begin(), final_consumed.end(),
                      [](bool value) { return value; })) {
        for (std::uint64_t id = 1; id <= 3; ++id)
          Require(owner.Retire(id), "all terminal records consumed");
        done = true;
        break;
      }
    }
    Require(done, "all final events consumed before retirement");
    ++n;
  }
}
void DecodeWire() {
  std::string text;
  while (std::cin >> text) {
    auto bytes = Unhex(text);
    auto value =
        bytes ? DecodeSelfPlayExperience(*bytes, SelfPlayExperienceMaximumBytes) : std::nullopt;
    if (!value)
      std::cout << "N\n";
    else {
      auto packet = EncodeSelfPlayExperience(*value, SelfPlayExperienceMaximumBytes);
      Require(packet.has_value(), "decoded event re-encoded");
      std::cout << "Y " << Hex(*packet) << '\n';
    }
  }
}
#ifdef NEXORA_TEST_SELF_PLAY_ONNX
void Onnx(const std::filesystem::path &root) {
  using namespace nexora::ai::inference;
  std::ifstream file(root / "valid.onnx", std::ios::binary | std::ios::ate);
  Require(file.good(), "actual ONNX fixture opened");
  const auto size = file.tellg();
  Require(size > 0 && size < 1024 * 1024, "bounded model bytes");
  std::vector<std::byte> bytes(static_cast<std::size_t>(size));
  file.seekg(0);
  file.read(reinterpret_cast<char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  Require(file.good(), "actual model bytes read");
  OnnxPolicyConfig config;
  config.policy_id = "experience-onnx";
  config.version = 7;
  config.observation_dimensions = 2;
  config.max_batch = 8;
  config.actions = ActionTable();
  JobSystem jobs{2};
  jobs.Start();
  std::array<unsigned, 3> selected{};
  for (std::uint64_t n = 0; n < 32; ++n)
    Cohort(
        jobs, n, 1 + n % 3, 1 + (n / 3) % 3, true,
        [&](unsigned, const auto &) { return CreateOnnxPolicyRuntime(bytes, config); }, selected);
  Require(std::all_of(selected.begin(), selected.end(), [](auto n) { return n > 0; }),
          "actual CPU model all action columns");
  std::cout
      << "SELF_PLAY_EXPERIENCE_ONNX real_cpu=1 cohorts32=1 sessions96=1 steps384=1 "
         "actual_actions=1 before_after_reward=1 "
         "scalar_control=1 capture_clocks=1 recorded_vs_default=1 owning_codec=1 all_columns=1\n";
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
    else if (mode == "decode")
      DecodeWire();
#ifdef NEXORA_TEST_SELF_PLAY_ONNX
    else if (mode == "--onnx" && argc == 3)
      Onnx(argv[2]);
#endif
    else
      throw std::invalid_argument("unknown experience mode");
    return 0;
  } catch (const std::exception &e) {
    fail_after = -1;
    std::cerr << e.what() << '\n';
    return 1;
  }
}
