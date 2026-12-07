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
bool BeginNoAlloc(SelfPlayJobOrchestrator &owner, SelfPlayWorldId id, std::uint64_t seed,
                  std::uint64_t epoch) {
  fail_after = 0;
  const bool accepted = owner.BeginEpisode(id, seed, epoch);
  fail_after = -1;
  return accepted;
}
void Reject(SelfPlayJobOrchestrator &owner, SelfPlayWorldId id, std::uint64_t epoch) {
  const auto before = owner.Snapshot(id);
  const auto stats = owner.Stats();
  Require(!BeginNoAlloc(owner, id, UINT64_MAX, epoch),
          "episode admission refused without allocation");
  StatsEqual(owner.Stats(), stats);
  const auto after = owner.Snapshot(id);
  Require(bool(before) == bool(after), "registration unchanged on refusal");
  if (before)
    SnapshotEqual(*before, *after);
}
void Cohort(JobSystem &jobs, std::uint64_t base, unsigned episodes, bool real,
            const Factory &factory, std::array<unsigned, 3> &selected) {
  auto c = Config(base);
  c.worlds_per_tick = 1 + base % 3;
  c.maximum_inflight_jobs = 1 + (base / 3) % 3;
  c.environment.maximum_steps = 3 + (base & 1);
  auto off = c;
  off.recording.enabled = false;
  std::array<std::shared_ptr<Probe>, 3> probes;
  std::vector<SelfPlayExperience> owned;
  unsigned creations = 0;
  {
    SelfPlayJobOrchestrator recorded(jobs, c), legacy(jobs, off);
    std::vector<std::unique_ptr<Environment>> controls;
    std::vector<std::unique_ptr<SelfPlayBridge>> bridges;
    for (unsigned i = 0; i < 3; ++i) {
      probes[i] = std::make_shared<Probe>();
      ++creations;
      auto id = recorded.AddWorld(std::make_unique<Environment>(probes[i]), factory(i, probes[i]));
      Require(id == i + 1 && Add(legacy, std::make_shared<Probe>(), real ? 0 : i) == id,
              "same stable world admission");
      controls.push_back(std::make_unique<Environment>(std::make_shared<Probe>()));
      bridges.push_back(std::make_unique<SelfPlayBridge>(*controls.back()));
    }
    std::uint64_t tick = 0;
    for (unsigned episode = 0; episode < episodes; ++episode) {
      const auto epoch = 1 + std::uint64_t(episode) * 4;
      std::array<std::optional<SelfPlayFrame>, 3> reference;
      std::array<std::optional<std::uint64_t>, 3> source;
      for (unsigned i = 0; i < 3; ++i) {
        if (episode) {
          const auto before = recorded.Stats();
          Require(BeginNoAlloc(recorded, i + 1, Seed(base, i + 1, episode), epoch) &&
                      BeginNoAlloc(legacy, i + 1, Seed(base, i + 1, episode), epoch),
                  "explicit noalloc episode admission retains environment and provider");
          Require(recorded.Stats().last_tick == before.last_tick && !recorded.Tick(tick - 1),
                  "episode admission never rewinds the consumed host clock");
        }
        const auto s = Snapshot(recorded, i + 1);
        Require(s.id == i + 1 && s.epoch == epoch && s.seed == Seed(base, i + 1, episode) &&
                    s.phase == Phase::PendingReset && s.error == Error::None &&
                    s.environment_error == SelfPlayJobError::None && !s.frame &&
                    !s.frame_source_tick && !s.policy_source_tick,
                "clean episode metadata without callbacks or work");
        SnapshotEqual(s, Snapshot(legacy, i + 1));
      }
      bool complete = false;
      for (unsigned attempt = 0; attempt < 512; ++attempt, ++tick) {
        Drain(jobs);
        Require(recorded.Tick(tick) && legacy.Tick(tick), "co-running repeated episode ticks");
        StatsEqual(recorded.Stats(), legacy.Stats());
        Require(recorded.Stats().inflight_jobs <= c.maximum_inflight_jobs,
                "actual shared work cap");
        for (unsigned i = 0; i < 3; ++i) {
          const auto s = Snapshot(recorded, i + 1);
          SnapshotEqual(s, Snapshot(legacy, i + 1));
          auto e = recorded.TakeExperience(i + 1);
          if (!e)
            continue;
          Require(e->world == i + 1 && e->epoch == epoch && e->seed == s.seed &&
                      e->policy_id == (real ? "episodes-onnx" : "common-policy") &&
                      e->policy_version == 7 && e->environment_source_tick == s.frame_source_tick,
                  "exact episode policy and environment record identity");
          if (!reference[i]) {
            Require(e->operation == SelfPlayJobOperation::Reset && e->before.empty() &&
                        e->actions.empty() && !e->observation_source_tick && !e->policy_source_tick,
                    "fresh reset has no prior episode action or clock");
            reference[i] = bridges[i]->Reset(s.seed);
          } else {
            const auto actions = ControlActions(*reference[i], real ? 0 : i);
            Require(e->operation == SelfPlayJobOperation::Step && e->actions == actions &&
                        e->observation_source_tick == source[i] &&
                        e->policy_source_tick == s.policy_source_tick &&
                        e->observation_source_tick < e->policy_source_tick &&
                        *e->policy_source_tick < e->environment_source_tick,
                    "episode-local observation/action and strictly retained source clocks");
            RowsEqual(e->before, reference[i]->observations);
            for (const auto &action : actions)
              ++selected[action.action_id / 10 - 1];
            reference[i] = bridges[i]->Step(actions);
          }
          Require(reference[i].has_value(), "synchronous repeated episode control");
          Equal(e->after, *reference[i]);
          Equal(e->after, *s.frame);
          Require(e->truncated == (!e->after.done && e->after.step == c.environment.maximum_steps),
                  "same explicit done and truncation semantics");
          source[i] = e->environment_source_tick;
          (void)Packet(*e);
          owned.push_back(std::move(*e));
        }
        if (recorded.Stats().terminal_worlds == 3) {
          complete = true;
          ++tick;
          break;
        }
      }
      Require(complete, "every episode finishes without re-registration");
      for (unsigned i = 0; i < 3; ++i) {
        Require(
            probes[i]->environments == 1 && probes[i]->resets == episode + 1 &&
                probes[i]->main_env == 0 && probes[i]->main_policy == 0 &&
                (real || (probes[i]->policies == 1 &&
                          probes[i]->policy_calls == (episode + 1) * c.environment.maximum_steps)),
            "same live environment and provider with no inference replay");
      }
    }
    Require(creations == 3 && owned.size() == 3 * episodes * (c.environment.maximum_steps + 1),
            "all actual callbacks and owning records accounted without recreating bindings");
    for (unsigned id = 1; id <= 3; ++id)
      Require(recorded.Retire(id) && legacy.Retire(id), "terminal consumed worlds retire normally");
    Require(Add(recorded, std::make_shared<Probe>()) == 4, "restart never consumes a new world ID");
  }
  for (const auto &p : probes)
    Require(p->environments == 0 && p->policies == 0, "reused resources eventually retire");
  for (const auto &e : owned)
    (void)Packet(e);
}
void Model() {
  JobSystem jobs{2};
  jobs.Start();
  std::array<unsigned, 3> selected{};
  for (std::uint64_t n = 0; n < 64; ++n)
    Cohort(
        jobs, n == 63 ? UINT64_MAX : n * 7919, 8, false,
        [](unsigned i, const auto &p) { return std::make_unique<Policy>(p, i); }, selected);
  Require(std::all_of(selected.begin(), selected.end(), [](auto n) { return n > 0; }),
          "all common action columns across epochs");
  std::cout
      << "SELF_PLAY_EPISODES_MODEL cohorts64=1 episodes8=1 worlds3=1 records6912=1 steps5376=1 "
         "stable_worlds=1 reusable_bindings=1 initial_seed_unchanged=1 explicit_seed_epoch=1 "
         "recorded_vs_default=1 synchronous_controls=1 retained_clocks=1 noalloc_restart=1 "
         "no_replay=1 full_codec=1 owning_teardown=1 all_columns=1\n";
}
void Finish(JobSystem &jobs, SelfPlayJobOrchestrator &owner, std::uint64_t &tick,
            bool consume = true) {
  for (unsigned i = 0; i < 512; ++i) {
    Drain(jobs);
    Require(owner.Tick(tick++), "later completion tick");
    if (consume || !owner.Stats().terminal_worlds)
      (void)owner.TakeExperience(1);
    if (owner.Stats().terminal_worlds == owner.Stats().registered_worlds)
      return;
  }
  throw std::runtime_error("episode fixture failed to finish");
}
SelfPlayOrchestrationConfig One() {
  auto c = Config();
  c.maximum_worlds = c.worlds_per_tick = c.maximum_inflight_jobs = 1;
  return c;
}
void Limits() {
  JobSystem jobs{1};
  jobs.Start();
  auto c = One();
  auto probe = std::make_shared<Probe>();
  SelfPlayJobOrchestrator owner(jobs, c);
  const auto id = Add(owner, probe);
  Reject(owner, 0, 3);
  Reject(owner, id + 1, 3);
  Reject(owner, id, 3);
  std::uint64_t tick = 0;
  Finish(jobs, owner, tick, false);
  const auto calls = probe->env_calls.load(), policy_calls = probe->policy_calls.load();
  Reject(owner, id, 3);
  auto final = owner.TakeExperience(id);
  Require(final && final->after.done && !final->truncated,
          "terminal record must be consumed first");
  for (auto epoch : {std::uint64_t(0), std::uint64_t(1), std::uint64_t(2), UINT64_MAX})
    Reject(owner, id, epoch);
  bool refused = false;
  nexora::core::JobDescriptor descriptor;
  descriptor.debug_name = "SelfPlayEpisodes.WorkerRefusal";
  descriptor.function = [&](const auto &) { refused = !BeginNoAlloc(owner, id, 3, 3); };
  auto handle = jobs.Submit(std::move(descriptor));
  jobs.Wait(handle);
  Require(refused, "same-pool worker refuses episode admission");
  const auto last = owner.Stats().last_tick;
  jobs.Stop();
  Require(BeginNoAlloc(owner, id, UINT64_MAX, 3) && owner.Stats().last_tick == last &&
              probe->env_calls == calls && probe->policy_calls == policy_calls,
          "stopped pool admits quiescent metadata without callbacks or clock rewind");
  Require(!owner.Tick(*last) && owner.Tick(tick++) && owner.Stats().inflight_jobs == 0 &&
              Snapshot(owner, id).phase == Phase::PendingReset,
          "unavailable submission retains episode metadata until later host tick");
  jobs.Start();
  Finish(jobs, owner, tick);
  Require(probe->resets == 2 && Snapshot(owner, id).epoch == 3 &&
              BeginNoAlloc(owner, id, 17, UINT64_MAX - 1),
          "strict next epoch and maximum usable episode admitted");
  Finish(jobs, owner, tick);
  Reject(owner, id, UINT64_MAX - 1);
  Reject(owner, id, UINT64_MAX);
  Reject(owner, id, 3);
  Require(probe->resets == 3 && Snapshot(owner, id).epoch == UINT64_MAX - 1 && owner.Retire(id),
          "maximum episode completes with reserved invalidation epoch and can retire");
  (void)Packet(*final);

  // Queued cancellation must keep the actual charged slot until native terminal collection.
  auto gate = std::make_shared<Gate>();
  ReleaseGuard guard{gate};
  auto blocker = Block(jobs, gate);
  Started(gate);
  SelfPlayJobOrchestrator queued(jobs, c);
  auto qp = std::make_shared<Probe>();
  const auto qi = Add(queued, qp);
  Require(queued.Tick(0) && queued.Cancel(qi) && queued.Stats().inflight_jobs == 1,
          "cancel queued reset keeps work charged");
  Reject(queued, qi, 3);
  gate->Open();
  Drain(jobs);
  Require(queued.Tick(1) && qp->resets == 0 && !queued.TakeExperience(qi) &&
              Snapshot(queued, qi).phase == Phase::Cancelled && BeginNoAlloc(queued, qi, 91, 3),
          "cancelled world can reuse same resources only after retirement collection");
  tick = 2;
  Finish(jobs, queued, tick);
  Require(qp->resets == 1 && queued.Retire(qi), "new episode after skipped queued callback");
  (void)blocker;

  auto eg = std::make_shared<Gate>();
  ReleaseGuard eguard{eg};
  auto rp = std::make_shared<Probe>();
  SelfPlayJobOrchestrator resetting(jobs, c);
  const auto ri = Add(resetting, rp, 0, {}, {}, eg);
  Require(resetting.Tick(0), "running environment reset");
  Started(eg);
  Reject(resetting, ri, 3);
  Require(resetting.Cancel(ri) && resetting.Stats().inflight_jobs == 1,
          "cancelled running environment stays charged");
  Reject(resetting, ri, 3);
  eg->Open();
  Drain(jobs);
  Require(resetting.Tick(1) && !resetting.TakeExperience(ri) && BeginNoAlloc(resetting, ri, 71, 3),
          "actual running environment must finish before reuse");
  tick = 2;
  Finish(jobs, resetting, tick);
  Require(rp->resets == 2 && resetting.Retire(ri), "same environment restarts after cancellation");

  // Cancelled running inference retains its provider until actual worker completion/reaping.
  auto pg = std::make_shared<Gate>();
  ReleaseGuard pguard{pg};
  auto pp = std::make_shared<Probe>();
  SelfPlayJobOrchestrator running(jobs, c);
  const auto pi = Add(running, pp, 0, {}, {}, {}, pg);
  Require(running.Tick(0), "running inference reset");
  Drain(jobs);
  Require(running.Tick(1) && running.TakeExperience(pi).has_value() && running.Tick(2),
          "actual policy dispatched");
  Started(pg);
  Reject(running, pi, 3);
  Require(running.Cancel(pi) && running.Stats().inflight_jobs == 1, "running policy stays charged");
  Reject(running, pi, 3);
  pg->Open();
  Drain(jobs);
  Require(running.Tick(3) && running.Stats().inflight_jobs == 0 &&
              BeginNoAlloc(running, pi, 101, 3),
          "only actual retired inference permits reuse");
  tick = 4;
  Finish(jobs, running, tick);
  Require(pp->resets == 2 && pp->policies == 1 && running.Retire(pi),
          "same provider survives cancellation and next episode");

  // Native collection followed by failed record construction must not be overwritten by restart.
  auto staged_probe = std::make_shared<Probe>();
  SelfPlayJobOrchestrator staged(jobs, c);
  const auto si = Add(staged, staged_probe);
  Require(staged.Tick(0), "staged reset submitted");
  Drain(jobs);
  bool threw = false;
  fail_after = 0;
  try {
    staged.Tick(1);
  } catch (const std::bad_alloc &) {
    threw = true;
  }
  fail_after = -1;
  Require(threw && staged.Stats().inflight_jobs == 0, "actual collected record allocation failure");
  Reject(staged, si, 3);
  Require(staged.Tick(2) && staged_probe->resets == 1 && Snapshot(staged, si).frame.has_value(),
          "staged result recovered without reset replay");
  Require(staged.Cancel(si) && !staged.TakeExperience(si),
          "ready record cancellation discards data");
  Reject(staged, si, 3);
  Require(staged.Tick(3) && BeginNoAlloc(staged, si, 23, 3),
          "ready record cancellation clears it before explicit episode restart");
  tick = 4;
  Finish(jobs, staged, tick);
  Require(staged_probe->resets == 2 && staged.Retire(si), "staged cancellation reuse lifetime");

  // Mutable test provider modes are changed only while their world has no outstanding work.
  auto ep = std::make_shared<Probe>();
  auto env = std::make_unique<Environment>(ep, EnvMode::ResetFalse);
  auto *env_mode = env.get();
  auto policy = std::make_unique<Policy>(ep);
  auto *policy_mode = policy.get();
  SelfPlayJobOrchestrator failed(jobs, c);
  const auto fi = failed.AddWorld(std::move(env), std::move(policy));
  Require(fi.has_value(), "failure recovery admission");
  tick = 0;
  Finish(jobs, failed, tick);
  Require(Snapshot(failed, *fi).error == Error::Environment, "actual environment failure");
  env_mode->mode = EnvMode::Normal;
  policy_mode->mode = PolicyMode::Unavailable;
  Require(BeginNoAlloc(failed, *fi, 11, 3), "environment failure admits explicit clean episode");
  Finish(jobs, failed, tick);
  Require(Snapshot(failed, *fi).error == Error::PolicyUnavailable, "actual policy failure");
  policy_mode->mode = PolicyMode::Normal;
  Reject(failed, *fi, 4);
  Require(BeginNoAlloc(failed, *fi, 13, 5), "new epoch clears typed errors without rebinding");
  Finish(jobs, failed, tick);
  Require(Snapshot(failed, *fi).error == Error::None && ep->resets == 3 && failed.Retire(*fi),
          "healthy same resources after two different failed episodes");

  SelfPlayJobOrchestrator exhausted(jobs, c);
  const auto xi = Add(exhausted, std::make_shared<Probe>(), 0, EnvMode::EmptyDone);
  Require(exhausted.Tick(UINT64_MAX - 1), "last usable reset submission clock");
  Drain(jobs);
  Require(exhausted.Tick(UINT64_MAX) && exhausted.TakeExperience(xi).has_value(),
          "maximum host clock terminal publication");
  Reject(exhausted, xi, 3);
  Require(exhausted.Retire(xi),
          "exhausted clock refuses reuse without wrapping and permits retire");
  std::cout << "SELF_PLAY_EPISODES_LIMITS noalloc_admit_refuse=1 strict_epoch_fence=1 max_epoch=1 "
               "max_host_clock=1 unknown_world=1 terminal_record_retained=1 worker_refusal=1 "
               "stopped_retry=1 queued_cancel_charged=1 running_environment_charged=1 "
               "running_policy_charged=1 "
               "collected_staging=1 ready_cancel=1 environment_recovery=1 policy_recovery=1 "
               "no_rebind=1 no_callback_replay=1 retained_clocks=1 ownership=1\n";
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
    for (unsigned i = 0; i < 3; ++i)
      Add(owner, std::make_shared<Probe>(), i);
    bool done = false;
    for (std::uint64_t tick = 0; tick < 2048; ++tick) {
      Drain(jobs);
      Require(owner.Tick(tick), "actual multi-episode recorded producer");
      for (std::uint64_t id = 1; id <= 3; ++id) {
        if ((tick + id) % 4)
          continue;
        auto e = owner.TakeExperience(id);
        if (!e)
          continue;
        auto bytes = EncodeSelfPlayExperience(*e);
        Require(bytes.has_value(), "actual next-episode event encoded");
        std::cout << "{\"n\":" << n << ",\"tick\":" << tick << ",\"world\":" << id
                  << ",\"packet\":\"" << Hex(*bytes) << "\"}\n";
        if (e->after.done || e->truncated) {
          if (++episodes[id - 1] < 4)
            Require(BeginNoAlloc(owner, id, Seed(base, id, episodes[id - 1]),
                                 1 + std::uint64_t(episodes[id - 1]) * 4),
                    "independent worlds explicitly advance episodes after consumption");
          else
            complete[id - 1] = true;
        }
      }
      if (std::all_of(complete.begin(), complete.end(), [](bool v) { return v; })) {
        for (unsigned id = 1; id <= 3; ++id)
          Require(owner.Retire(id), "all final episode data consumed");
        done = true;
        break;
      }
    }
    Require(done, "four episodes for every world finish without rebuilding owners");
    ++n;
  }
}
#ifdef NEXORA_TEST_SELF_PLAY_ONNX
void Onnx(const std::filesystem::path &root) {
  using namespace nexora::ai::inference;
  std::ifstream file(root / "valid.onnx", std::ios::binary | std::ios::ate);
  Require(file.good(), "actual ONNX model opened");
  const auto size = file.tellg();
  Require(size > 0 && size < 1024 * 1024, "bounded model bytes");
  std::vector<std::byte> bytes(static_cast<std::size_t>(size));
  file.seekg(0);
  file.read(reinterpret_cast<char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  Require(file.good(), "actual ONNX model read");
  OnnxPolicyConfig config;
  config.policy_id = "episodes-onnx";
  config.version = 7;
  config.observation_dimensions = 2;
  config.max_batch = 8;
  config.actions = ActionTable();
  JobSystem jobs{2};
  jobs.Start();
  std::array<unsigned, 3> selected{};
  unsigned sessions = 0;
  for (std::uint64_t n = 0; n < 16; ++n)
    Cohort(
        jobs, n, 4, true,
        [&](unsigned, const auto &) {
          ++sessions;
          return CreateOnnxPolicyRuntime(bytes, config);
        },
        selected);
  Require(sessions == 48 &&
              std::all_of(selected.begin(), selected.end(), [](auto n) { return n > 0; }),
          "same48 real CPU sessions reused across192 episodes and all common actions");
  std::cout << "SELF_PLAY_EPISODES_ONNX real_cpu=1 cohorts16=1 sessions48=1 episodes4=1 worlds3=1 "
               "steps672=1 records864=1 no_session_recreation=1 scalar_controls=1 "
               "recorded_vs_default=1 epoch_seed_clocks=1 actual_actions_rewards=1 "
               "all_columns=1 owning_codec=1\n";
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
      throw std::invalid_argument("unknown self-play episode mode");
    return 0;
  } catch (const std::exception &e) {
    fail_after = -1;
    std::cerr << e.what() << '\n';
    return 1;
  }
}
