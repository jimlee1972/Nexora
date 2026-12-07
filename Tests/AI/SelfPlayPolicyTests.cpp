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
      main_policy{}, resets{}, constructed{}, destroyed{}, identity_reads{};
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
unsigned Column(const PolicyObservation &row, bool inverted = false) {
  const double sign = inverted ? -1 : 1;
  const double x = row.values[0] * sign, y = row.values[1] * sign;
  const std::array<double, 3> scores{0, std::max(0., 2 * x - y), std::max(0., -x + 2 * y)};
  return unsigned(std::max_element(scores.begin(), scores.end()) - scores.begin());
}
std::vector<AIAction> ActionTable() {
  return {{10, {}},
          {20, {{1, 0, 0}, 2, {1, 0, 0}, CharacterMovementMode::Grounded, 0}},
          {30, {{0, 0, 1}, 3, {0, 0, 1}, CharacterMovementMode::Grounded, 0}}};
}
std::vector<AIAction> ControlActions(const SelfPlayFrame &frame, unsigned shift = 0,
                                     bool inverted = false) {
  auto table = ActionTable();
  std::vector<AIAction> result;
  for (const auto &row : frame.observations)
    result.push_back(table[(Column(row, inverted) + shift) % 3]);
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
  bool inverted{}, null_identity{};
  std::uint64_t version{7};
  std::string id{"common-policy"};
  Policy(std::shared_ptr<Probe> p, unsigned offset = 0, PolicyMode m = {},
         std::shared_ptr<Gate> g = {})
      : probe(std::move(p)), gate(std::move(g)), mode(m), shift(offset) {
    ++probe->policies;
    ++probe->constructed;
  }
  ~Policy() override {
    --probe->policies;
    ++probe->destroyed;
  }
  const char *PolicyId() const noexcept override {
    ++probe->identity_reads;
    return null_identity ? nullptr : id.c_str();
  }
  std::uint64_t PolicyVersion() const noexcept override {
    ++probe->identity_reads;
    return version;
  }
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
      output.push_back(table[(Column(row, inverted) + shift) % 3]);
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

std::uint64_t Mix(std::uint64_t v) {
  v += 0x9e3779b97f4a7c15ULL;
  v = (v ^ (v >> 30U)) * 0xbf58476d1ce4e5b9ULL;
  v = (v ^ (v >> 27U)) * 0x94d049bb133111ebULL;
  return v ^ (v >> 31U);
}
std::uint64_t Seed(std::uint64_t base, std::uint64_t id, unsigned episode) {
  return episode ? base ^ (id * 0x9e3779b97f4a7c15ULL) ^ (std::uint64_t(episode) * 131U)
                 : Mix(Mix(base) + id);
}
void StatsEqual(const SelfPlayOrchestrationStats &a, const SelfPlayOrchestrationStats &b) {
  Require(a.registered_worlds == b.registered_worlds && a.inflight_jobs == b.inflight_jobs &&
              a.terminal_worlds == b.terminal_worlds &&
              a.serviced_last_tick == b.serviced_last_tick &&
              a.submitted_last_tick == b.submitted_last_tick &&
              a.collected_last_tick == b.collected_last_tick && a.last_tick == b.last_tick,
          "exact work counters and accepted host clock");
}

unsigned Generation(unsigned episode) { return episode == 0 ? 0 : episode < 3 ? 1 : 2; }
const char *Identity(unsigned generation) {
  return generation < 2 ? "rollout-policy" : "updated-policy";
}
std::uint64_t Version(unsigned generation) { return generation < 2 ? 7 : 11; }
std::unique_ptr<IPolicyRuntime> Candidate(const std::shared_ptr<Probe> &p, unsigned shift = 0,
                                          unsigned generation = 1) {
  auto policy = std::make_unique<Policy>(p, shift);
  policy->id = Identity(generation);
  policy->version = Version(generation);
  policy->inverted = generation == 1;
  return policy;
}
using PolicyFactory = std::function<std::unique_ptr<IPolicyRuntime>(
    unsigned, unsigned, const std::shared_ptr<Probe> &)>;
bool Retain(SelfPlayJobOrchestrator &owner, SelfPlayWorldId id, std::uint64_t seed,
            std::uint64_t epoch) {
  fail_after = 0;
  const bool accepted = owner.BeginEpisode(id, seed, epoch);
  fail_after = -1;
  return accepted;
}
void Cohort(JobSystem &jobs, std::uint64_t base, bool real, const PolicyFactory &factory,
            std::array<unsigned, 3> &columns) {
  auto c = Config(base);
  c.worlds_per_tick = 1 + base % 3;
  c.maximum_inflight_jobs = 1 + (base / 3) % 3;
  c.environment.maximum_steps = 3 + (base & 1);
  auto off = c;
  off.recording.enabled = false;
  std::array<std::shared_ptr<Probe>, 3> probes;
  std::vector<SelfPlayExperience> owned;
  unsigned bindings = 0;
  {
    SelfPlayJobOrchestrator recorded(jobs, c), legacy(jobs, off);
    std::vector<std::unique_ptr<Environment>> controls;
    std::vector<std::unique_ptr<SelfPlayBridge>> bridges;
    for (unsigned i = 0; i < 3; ++i) {
      probes[i] = std::make_shared<Probe>();
      ++bindings;
      Require(recorded.AddWorld(std::make_unique<Environment>(probes[i]),
                                factory(i, 0, probes[i])) == i + 1,
              "initial owned policy admission");
      auto lp = std::make_shared<Probe>();
      Require(legacy.AddWorld(std::make_unique<Environment>(lp), Candidate(lp, i, 0)) == i + 1,
              "default-mode synchronous policy control");
      controls.push_back(std::make_unique<Environment>(std::make_shared<Probe>()));
      bridges.push_back(std::make_unique<SelfPlayBridge>(*controls.back()));
    }
    std::uint64_t tick = 0;
    for (unsigned episode = 0; episode < 4; ++episode) {
      const unsigned generation = Generation(episode);
      const std::uint64_t epoch = 1 + std::uint64_t(episode) * 4;
      std::array<std::optional<SelfPlayFrame>, 3> reference;
      std::array<std::optional<std::uint64_t>, 3> source;
      for (unsigned i = 0; i < 3; ++i) {
        if (episode) {
          const auto before = recorded.Stats();
          if (episode == 2) {
            Require(Retain(recorded, i + 1, Seed(base, i + 1, episode), epoch) &&
                        Retain(legacy, i + 1, Seed(base, i + 1, episode), epoch),
                    "existing noalloc retaining API reuses the newly bound provider");
          } else {
            ++bindings;
            auto replacement = factory(i, generation, probes[i]);
            auto lp = std::make_shared<Probe>();
            auto control = Candidate(lp, i, generation);
            Require(recorded.BeginEpisode(i + 1, Seed(base, i + 1, episode), epoch,
                                          std::move(replacement)) &&
                        legacy.BeginEpisode(i + 1, Seed(base, i + 1, episode), epoch,
                                            std::move(control)),
                    "explicit replacement commits new provider and next episode together");
            Require(!replacement && !control, "candidate ownership consumed");
          }
          Require(recorded.Stats().last_tick == before.last_tick && !recorded.Tick(tick - 1),
                  "replacement retains accepted host clock");
        }
        const auto s = Snapshot(recorded, i + 1);
        Require(s.phase == Phase::PendingReset && s.id == i + 1 && s.epoch == epoch &&
                    s.seed == Seed(base, i + 1, episode) && !s.frame && !s.frame_source_tick &&
                    !s.policy_source_tick && s.error == Error::None,
                "same world with fresh explicit episode metadata");
        SnapshotEqual(s, Snapshot(legacy, i + 1));
      }
      bool done = false;
      for (unsigned attempt = 0; attempt < 512; ++attempt, ++tick) {
        Drain(jobs);
        Require(recorded.Tick(tick) && legacy.Tick(tick), "co-running replacement/default ticks");
        StatsEqual(recorded.Stats(), legacy.Stats());
        Require(recorded.Stats().inflight_jobs <= c.maximum_inflight_jobs,
                "actual work cap retained");
        for (unsigned i = 0; i < 3; ++i) {
          const auto s = Snapshot(recorded, i + 1);
          SnapshotEqual(s, Snapshot(legacy, i + 1));
          auto e = recorded.TakeExperience(i + 1);
          if (!e)
            continue;
          Require(e->world == i + 1 && e->epoch == epoch && e->seed == s.seed &&
                      e->policy_id == Identity(generation) &&
                      e->policy_version == Version(generation) &&
                      e->environment_source_tick == s.frame_source_tick,
                  "exact newly cached policy identity/version in every actual record");
          if (!reference[i]) {
            reference[i] = bridges[i]->Reset(s.seed);
            Require(e->operation == SelfPlayJobOperation::Reset && e->before.empty() &&
                        e->actions.empty() && !e->observation_source_tick && !e->policy_source_tick,
                    "replacement has no invented old action or observation");
          } else {
            auto actions = ControlActions(*reference[i], i, generation == 1);
            if (generation == 1)
              Require(actions != ControlActions(*reference[i], i, false),
                      "same ID/version replacement must differ from old policy on the same input");
            Require(e->operation == SelfPlayJobOperation::Step && e->actions == actions &&
                        e->observation_source_tick == source[i] &&
                        e->policy_source_tick == s.policy_source_tick &&
                        e->observation_source_tick < e->policy_source_tick &&
                        *e->policy_source_tick < e->environment_source_tick,
                    "new actual actions even under reused ID/version and retained clocks");
            RowsEqual(e->before, reference[i]->observations);
            for (const auto &a : actions)
              ++columns[a.action_id / 10 - 1];
            reference[i] = bridges[i]->Step(actions);
          }
          Require(reference[i].has_value(), "complete direct synchronous replacement control");
          Equal(e->after, *reference[i]);
          Equal(e->after, *s.frame);
          Require(e->truncated == (!e->after.done && e->after.step == c.environment.maximum_steps),
                  "same termination/truncation semantics");
          source[i] = e->environment_source_tick;
          (void)Packet(*e);
          owned.push_back(std::move(*e));
        }
        if (recorded.Stats().terminal_worlds == 3) {
          done = true;
          ++tick;
          break;
        }
      }
      Require(done, "every mixed replacement/retention episode finishes");
      for (const auto &p : probes) {
        Require(p->environments == 1 && p->resets == episode + 1 && p->main_env == 0 &&
                    p->main_policy == 0,
                "same environment with exclusive worker callbacks");
        if (!real)
          Require(p->policies == 1 && p->constructed == generation + 1 &&
                      p->destroyed == generation &&
                      p->policy_calls == (episode + 1) * c.environment.maximum_steps,
                  "quiescent old provider destroyed, no old action replay or accidental rebind");
      }
    }
    Require(bindings == 9 && owned.size() == 12 * (c.environment.maximum_steps + 1),
            "exact replacement/retention binding and record counts");
    for (unsigned id = 1; id <= 3; ++id)
      Require(recorded.Retire(id) && legacy.Retire(id), "final consumed worlds retire");
    Require(Add(recorded, std::make_shared<Probe>()) == 4, "replacement consumes no world IDs");
  }
  for (const auto &p : probes)
    Require(p->environments == 0 && p->policies == 0, "eventual ownership retirement");
  for (const auto &e : owned)
    (void)Packet(e);
}
void Model() {
  JobSystem jobs{2};
  jobs.Start();
  std::array<unsigned, 3> columns{};
  for (std::uint64_t n = 0; n < 64; ++n)
    Cohort(
        jobs, n == 63 ? UINT64_MAX : n * 7919, false,
        [](unsigned i, unsigned g, const auto &p) { return Candidate(p, i, g); }, columns);
  Require(std::all_of(columns.begin(), columns.end(), [](auto n) { return n > 0; }),
          "all common action columns");
  std::cout << "SELF_PLAY_POLICY_MODEL cohorts64=1 episodes4=1 worlds3=1 records3456=1 steps2688=1 "
               "replacement_retention=1 same_id_version_new_actions=1 changed_identity_version=1 "
               "recorded_vs_default=1 synchronous_controls=1 exact_metadata=1 retained_clocks=1 "
               "no_callback_replay=1 old_provider_retired=1 owning_codec=1 all_columns=1\n";
}
SelfPlayOrchestrationConfig One() {
  auto c = Config();
  c.maximum_worlds = c.worlds_per_tick = c.maximum_inflight_jobs = 1;
  c.environment.maximum_steps = 1;
  return c;
}
std::vector<SelfPlayExperience> Finish(JobSystem &jobs, SelfPlayJobOrchestrator &owner,
                                       std::uint64_t &tick, bool consume_final = true) {
  std::vector<SelfPlayExperience> events;
  for (unsigned i = 0; i < 512; ++i) {
    Drain(jobs);
    Require(owner.Tick(tick++), "later terminal service");
    if (consume_final || !owner.Stats().terminal_worlds)
      if (auto e = owner.TakeExperience(1))
        events.push_back(std::move(*e));
    if (owner.Stats().terminal_worlds == owner.Stats().registered_worlds)
      return events;
  }
  throw std::runtime_error("replacement fixture failed to finish");
}
void Reject(SelfPlayJobOrchestrator &owner, SelfPlayWorldId id, std::uint64_t epoch) {
  auto before = owner.Snapshot(id);
  const auto stats = owner.Stats();
  auto p = std::make_shared<Probe>();
  auto incoming = Candidate(p);
  fail_after = 0;
  const bool accepted = owner.BeginEpisode(id, UINT64_MAX, epoch, std::move(incoming));
  fail_after = -1;
  Require(!accepted && !incoming && p->policies == 0 && p->destroyed == 1 &&
              p->identity_reads == 0 && p->policy_calls == 0,
          "pre-bind refusal consumes candidate without allocation/getters/evaluation");
  StatsEqual(stats, owner.Stats());
  const auto after = owner.Snapshot(id);
  Require(bool(before) == bool(after), "registration unchanged");
  if (before)
    SnapshotEqual(*before, *after);
}
void CheckEpisode(const std::vector<SelfPlayExperience> &events, std::string_view id,
                  std::uint64_t version, unsigned shift, bool inverted) {
  Require(events.size() == 2 && events[0].after.step == 0 && events[1].after.step == 1 &&
              events[1].truncated && !events[1].after.done,
          "complete bounded reset/step episode");
  for (const auto &e : events) {
    Require(e.policy_id == id && e.policy_version == version && e.epoch == 3,
            "exact accepted provider identity/epoch");
    (void)Packet(e);
  }
  Require(events[1].actions == ControlActions(events[0].after, shift, inverted),
          "actual accepted model actions");
}
void AllocationFaults(JobSystem &jobs) {
  unsigned faults = 0;
  bool success = false;
  for (long allowance = 0; allowance < 32; ++allowance) {
    auto p = std::make_shared<Probe>();
    SelfPlayJobOrchestrator owner(jobs, One());
    const auto id = Add(owner, p);
    std::uint64_t tick = 0;
    (void)Finish(jobs, owner, tick);
    const auto before = Snapshot(owner, id);
    const auto stats = owner.Stats();
    auto cp = std::make_shared<Probe>();
    auto concrete = std::make_unique<Policy>(cp, 2);
    concrete->id = std::string(128, 'R');
    concrete->version = UINT64_MAX;
    concrete->inverted = true;
    std::unique_ptr<IPolicyRuntime> incoming = std::move(concrete);
    bool threw = false, accepted = false;
    fail_after = allowance;
    try {
      accepted = owner.BeginEpisode(id, 101, 3, std::move(incoming));
    } catch (const std::bad_alloc &) {
      threw = true;
    }
    fail_after = -1;
    Require(!incoming && cp->policy_calls == 0 && p->resets == 1,
            "candidate consumed without evaluating or resetting environment");
    if (threw) {
      ++faults;
      SnapshotEqual(before, Snapshot(owner, id));
      StatsEqual(stats, owner.Stats());
      Require(cp->policies == 0 && cp->destroyed == 1 && p->policies == 1,
              "failed prepared bind preserves old live provider and all world metadata");
      Require(Retain(owner, id, 97, 3),
              "failed bind leaves epoch available for old-provider retry");
      CheckEpisode(Finish(jobs, owner, tick), "common-policy", 7, 0, false);
    } else {
      Require(accepted && cp->policies == 1 && p->policies == 0,
              "prepared bind reaches strong successful publication");
      CheckEpisode(Finish(jobs, owner, tick), std::string(128, 'R'), UINT64_MAX, 2, true);
      success = true;
    }
    Require(owner.Retire(id) && cp->policies == 0 && p->policies == 0,
            "accepted/failed candidate eventual destruction");
    if (success)
      break;
  }
  Require(success && faults >= 2,
          "counted every identity/model binding allocation failure before success");
}
void Limits() {
  JobSystem jobs{1};
  jobs.Start();
  auto c = One();
  auto p = std::make_shared<Probe>();
  SelfPlayJobOrchestrator owner(jobs, c);
  const auto id = Add(owner, p);
  Reject(owner, 0, 3);
  Reject(owner, 2, 3);
  Reject(owner, id, 3);
  std::uint64_t tick = 0;
  (void)Finish(jobs, owner, tick, false);
  Reject(owner, id, 3);
  auto saved = owner.TakeExperience(id);
  Require(saved && saved->truncated, "unconsumed final record preserved on rejection");
  for (auto e : {std::uint64_t(0), std::uint64_t(1), std::uint64_t(2), UINT64_MAX})
    Reject(owner, id, e);
  const auto before = Snapshot(owner, id);
  const auto stats = owner.Stats();
  Require(!owner.BeginEpisode(id, 2, 3, {}), "null candidate refuses");
  for (unsigned mode = 0; mode < 4; ++mode) {
    auto cp = std::make_shared<Probe>();
    auto concrete = std::make_unique<Policy>(cp);
    if (mode == 0)
      concrete->null_identity = true;
    if (mode == 1)
      concrete->id.clear();
    if (mode == 2)
      concrete->id.assign(129, 'x');
    if (mode == 3)
      concrete->version = 0;
    std::unique_ptr<IPolicyRuntime> incoming = std::move(concrete);
    Require(!owner.BeginEpisode(id, 2, 3, std::move(incoming)), "invalid identity/version refuses");
    Require(!incoming && cp->destroyed == 1 && cp->policy_calls == 0, "invalid candidate consumed");
    SnapshotEqual(before, Snapshot(owner, id));
    StatsEqual(stats, owner.Stats());
  }
  auto wp = std::make_shared<Probe>();
  auto transfer = std::make_shared<std::unique_ptr<IPolicyRuntime>>(Candidate(wp));
  bool refused = false;
  nexora::core::JobDescriptor worker;
  worker.debug_name = "SelfPlayPolicy.WorkerRefusal";
  worker.function = [&, transfer](const auto &) {
    fail_after = 0;
    refused = !owner.BeginEpisode(id, 5, 3, std::move(*transfer));
    fail_after = -1;
  };
  auto handle = jobs.Submit(std::move(worker));
  jobs.Wait(handle);
  Require(refused && !*transfer && wp->destroyed == 1 && wp->identity_reads == 0,
          "worker refuses before binding and consumes candidate");
  SnapshotEqual(before, Snapshot(owner, id));
  StatsEqual(stats, owner.Stats());
  jobs.Stop();
  auto cp = std::make_shared<Probe>();
  auto candidate = Candidate(cp);
  Require(owner.BeginEpisode(id, 19, 3, std::move(candidate)) && p->policies == 0 &&
              cp->policy_calls == 0 && p->resets == 1,
          "stopped pool binds explicitly without evaluating or resetting environment");
  Require(!owner.Tick(*stats.last_tick) && owner.Tick(tick++) &&
              Snapshot(owner, id).phase == Phase::PendingReset && owner.Stats().inflight_jobs == 0,
          "accepted clocks retained through stopped submission");
  jobs.Start();
  CheckEpisode(Finish(jobs, owner, tick), Identity(1), Version(1), 0, true);
  auto maxp = std::make_shared<Probe>();
  auto maximum = Candidate(maxp);
  Require(owner.BeginEpisode(id, UINT64_MAX, UINT64_MAX - 1, std::move(maximum)),
          "maximum usable epoch binds");
  (void)Finish(jobs, owner, tick);
  Reject(owner, id, UINT64_MAX);
  Reject(owner, id, UINT64_MAX - 1);
  Require(owner.Retire(id) && p->policies == 0 && cp->policies == 0 && maxp->policies == 0,
          "old and replacement providers retire exactly");
  (void)Packet(*saved);

  // Only actual native terminal collection releases a cancelled world for replacement.
  for (unsigned kind = 0; kind < 3; ++kind) {
    auto gate = std::make_shared<Gate>();
    ReleaseGuard guard{gate};
    auto probe = std::make_shared<Probe>();
    SelfPlayJobOrchestrator blocked(jobs, c);
    std::optional<nexora::core::JobHandle> blocker;
    if (kind == 0) {
      blocker = Block(jobs, gate);
      Started(gate);
    }
    const auto bid =
        Add(blocked, probe, 0, {}, {}, kind == 1 ? gate : nullptr, kind == 2 ? gate : nullptr);
    Require(blocked.Tick(0), "gated reset submission");
    if (kind == 1)
      Started(gate);
    if (kind == 2) {
      Drain(jobs);
      Require(blocked.Tick(1) && blocked.TakeExperience(bid).has_value() && blocked.Tick(2),
              "gated inference submission");
      Started(gate);
    }
    Reject(blocked, bid, 3);
    Require(blocked.Cancel(bid) && blocked.Stats().inflight_jobs == 1,
            "cancel retains actual charged work");
    Reject(blocked, bid, 3);
    gate->Open();
    Drain(jobs);
    tick = kind == 2 ? 3 : 1;
    Require(blocked.Tick(tick++), "actual cancellation collection");
    auto next_probe = std::make_shared<Probe>();
    auto next = Candidate(next_probe);
    Require(blocked.BeginEpisode(bid, 23, 3, std::move(next)),
            "quiescent cancelled world admits new provider");
    CheckEpisode(Finish(jobs, blocked, tick), Identity(1), Version(1), 0, true);
    Require(blocked.Retire(bid) && probe->policies == 0 && next_probe->policies == 0,
            "gated replacement lifetime");
    (void)blocker;
  }
  SelfPlayJobOrchestrator staged(jobs, c);
  const auto si = Add(staged, std::make_shared<Probe>());
  Require(staged.Tick(0), "staged reset");
  Drain(jobs);
  bool threw = false;
  fail_after = 0;
  try {
    staged.Tick(1);
  } catch (const std::bad_alloc &) {
    threw = true;
  }
  fail_after = -1;
  Require(threw && staged.Stats().inflight_jobs == 0, "native result privately staged");
  Reject(staged, si, 3);
  Require(staged.Tick(2), "old staged publication recovered");
  Reject(staged, si, 3);
  Require(staged.Cancel(si) && !staged.TakeExperience(si),
          "accepted cancellation clears ready old record");
  Reject(staged, si, 3);
  Require(staged.Tick(3), "ready cancellation terminal service");
  auto sp = std::make_shared<Probe>();
  Require(staged.BeginEpisode(si, 29, 3, Candidate(sp)),
          "staged result resolved before replacement");
  tick = 4;
  CheckEpisode(Finish(jobs, staged, tick), Identity(1), Version(1), 0, true);
  Require(staged.Retire(si), "staged fixture retirement");

  SelfPlayJobOrchestrator failed(jobs, c);
  const auto fi = Add(failed, std::make_shared<Probe>(), 0, {}, PolicyMode::Unavailable);
  tick = 0;
  (void)Finish(jobs, failed, tick);
  Require(Snapshot(failed, fi).error == Error::PolicyUnavailable, "actual old policy failure");
  auto fp = std::make_shared<Probe>();
  Require(failed.BeginEpisode(fi, 31, 3, Candidate(fp)),
          "replace failed policy on next explicit episode");
  CheckEpisode(Finish(jobs, failed, tick), Identity(1), Version(1), 0, true);
  Require(failed.Retire(fi), "failed policy replacement cleanup");

  SelfPlayJobOrchestrator exhausted(jobs, c);
  const auto xi = Add(exhausted, std::make_shared<Probe>(), 0, EnvMode::EmptyDone);
  Require(exhausted.Tick(UINT64_MAX - 1), "last usable reset clock");
  Drain(jobs);
  Require(exhausted.Tick(UINT64_MAX) && exhausted.TakeExperience(xi).has_value(),
          "maximum host clock terminal record");
  Reject(exhausted, xi, 3);
  Require(exhausted.Retire(xi), "clock exhaustion does not admit replacement or wrap");
  AllocationFaults(jobs);
  std::cout
      << "SELF_PLAY_POLICY_LIMITS candidate_consumed=1 null_invalid_identity=1 "
         "prebind_refusal_noalloc=1 "
         "no_getters_on_fence_refusal=1 strict_epoch=1 max_epoch_clock=1 worker_refusal=1 "
         "terminal_record_preserved=1 stopped_retry=1 queued_running_environment_policy_charges=1 "
         "staged_ready_preserved=1 failed_policy_recovery=1 counted_bind_allocation_faults=1 "
         "strong_old_binding_snapshot=1 old_policy_executes_after_failure=1 no_replay=1 "
         "lifetime=1\n";
}
void Wire() {
  JobSystem jobs{2};
  jobs.Start();
  std::uint64_t base{};
  unsigned n = 0;
  while (std::cin >> base) {
    auto c = Config(base);
    c.environment.maximum_steps = 3 + (base & 1);
    SelfPlayJobOrchestrator owner(jobs, c);
    std::array<unsigned, 3> episodes{};
    std::array<bool, 3> complete{};
    for (unsigned i = 0; i < 3; ++i) {
      auto p = std::make_shared<Probe>();
      Require(owner.AddWorld(std::make_unique<Environment>(p), Candidate(p, i, 0)) == i + 1,
              "wire world admission");
    }
    bool done = false;
    for (std::uint64_t tick = 0; tick < 2048; ++tick) {
      Drain(jobs);
      Require(owner.Tick(tick), "actual policy replacement producer tick");
      for (std::uint64_t id = 1; id <= 3; ++id) {
        if ((tick + id) % 4)
          continue;
        auto e = owner.TakeExperience(id);
        if (!e)
          continue;
        auto bytes = EncodeSelfPlayExperience(*e);
        Require(bytes.has_value(), "actual owning policy record encoded");
        std::cout << "{\"n\":" << n << ",\"tick\":" << tick << ",\"world\":" << id
                  << ",\"packet\":\"" << Hex(*bytes) << "\"}\n";
        if (e->after.done || e->truncated) {
          auto &episode = episodes[id - 1];
          if (++episode < 4) {
            const auto seed = Seed(base, id, episode), epoch = 1 + std::uint64_t(episode) * 4;
            if (episode == 2)
              Require(Retain(owner, id, seed, epoch), "wire retains replacement provider");
            else {
              auto p = std::make_shared<Probe>();
              Require(owner.BeginEpisode(id, seed, epoch,
                                         Candidate(p, unsigned(id - 1), Generation(episode))),
                      "wire replaces policy before next episode");
            }
          } else
            complete[id - 1] = true;
        }
      }
      if (std::all_of(complete.begin(), complete.end(), [](bool v) { return v; })) {
        for (unsigned id = 1; id <= 3; ++id)
          Require(owner.Retire(id), "last final replacement records consumed");
        done = true;
        break;
      }
    }
    Require(done, "mixed replacement/retention worlds finish");
    ++n;
  }
}
#ifdef NEXORA_TEST_SELF_PLAY_ONNX
std::vector<std::byte> ReadModel(const std::filesystem::path &path) {
  std::ifstream file(path, std::ios::binary | std::ios::ate);
  Require(file.good(), "actual model fixture opened");
  const auto size = file.tellg();
  Require(size > 0 && size < 1024 * 1024, "bounded model bytes");
  std::vector<std::byte> bytes(static_cast<std::size_t>(size));
  file.seekg(0);
  file.read(reinterpret_cast<char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  Require(file.good(), "actual model fixture read");
  return bytes;
}
void Onnx(const std::filesystem::path &root) {
  using namespace nexora::ai::inference;
  auto original = ReadModel(root / "valid.onnx"),
       inverted = ReadModel(root / "valid-inverted.onnx");
  Require(original != inverted, "actual distinct ONNX weight model bytes");
  JobSystem jobs{2};
  jobs.Start();
  std::array<unsigned, 3> columns{};
  unsigned sessions = 0;
  for (std::uint64_t n = 0; n < 16; ++n)
    Cohort(
        jobs, n, true,
        [&](unsigned i, unsigned g, const auto &) {
          OnnxPolicyConfig c;
          c.policy_id = Identity(g);
          c.version = Version(g);
          c.observation_dimensions = 2;
          c.max_batch = 8;
          c.actions = ActionTable();
          std::rotate(c.actions.begin(), c.actions.begin() + i, c.actions.end());
          ++sessions;
          return CreateOnnxPolicyRuntime(g == 1 ? inverted : original, c);
        },
        columns);
  Require(sessions == 144 &&
              std::all_of(columns.begin(), columns.end(), [](auto n) { return n > 0; }),
          "actual144 sessions and all common columns");
  std::cout
      << "SELF_PLAY_POLICY_ONNX real_cpu=1 models2=1 distinct_weight_bytes=1 cohorts16=1 worlds3=1 "
         "episodes4=1 sessions144=1 steps672=1 records864=1 same_id_version_new_model=1 "
         "changed_identity_version=1 replacement_retention=1 scalar_default_controls=1 "
         "actual_actions_rewards=1 capture_clocks=1 owning_codec=1 all_columns=1\n";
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
      throw std::invalid_argument("unknown policy replacement mode");
    return 0;
  } catch (const std::exception &e) {
    fail_after = -1;
    std::cerr << e.what() << '\n';
    return 1;
  }
}
