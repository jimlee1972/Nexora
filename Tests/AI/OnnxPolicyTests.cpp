#include "Nexora/AI/PolicyJobs.h"
#include "Nexora/AIInference/OnnxPolicyRuntime.h"

#include <chrono>
#include <future>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace nexora::ai;
using namespace nexora::ai::inference;
namespace {
void Require(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}
std::vector<std::byte> Read(const std::filesystem::path &path) {
  std::ifstream file(path, std::ios::binary | std::ios::ate);
  Require(file.good(), "read actual generated ONNX model");
  const auto size = file.tellg();
  Require(size > 0 && size < 1024 * 1024, "bounded fixture bytes");
  std::vector<std::byte> bytes(static_cast<std::size_t>(size));
  file.seekg(0);
  file.read(reinterpret_cast<char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  Require(file.good(), "complete model bytes");
  return bytes;
}
OnnxPolicyConfig Config() {
  OnnxPolicyConfig c;
  c.policy_id = "cpu-locomotion";
  c.version = 7;
  c.observation_dimensions = 2;
  c.max_batch = 8;
  c.actions = {{10, {{}, 0, {}, CharacterMovementMode::Grounded, 0}},
               {20, {{1, 0, 0}, 2, {1, 0, 0}, CharacterMovementMode::Grounded, 0}},
               {30, {{0, 0, 1}, 3, {0, 0, 1}, CharacterMovementMode::Grounded, 0}}};
  return c;
}
void ActualInference(const std::filesystem::path &root) {
  auto bytes = Read(root / "valid.onnx");
  auto config = Config();
  auto runtime = CreateOnnxPolicyRuntime(bytes, config);
  Require(runtime != nullptr, "real CPU ONNX session admission");
  bytes.clear();
  bytes.shrink_to_fit();
  config.policy_id = "mutated";
  config.actions[1].action_id = 999;
  Require(std::string(runtime->PolicyId()) == "cpu-locomotion" && runtime->PolicyVersion() == 7,
          "owned immutable model identity/config");
  const std::vector<PolicyObservation> observations{
      {42, {1, 0}}, {9, {0, 1}}, {73, {-1, -1}}, {1, {1, 1}}};
  std::vector<AIAction> actions;
  Require(runtime->Evaluate(observations, actions) == PolicyEvaluationStatus::Ready &&
              actions.size() == 4,
          "actual batched MatMul/Add/Relu inference");
  Require(actions[0].action_id == 20 && actions[1].action_id == 30 && actions[2].action_id == 10 &&
              actions[3].action_id == 20,
          "independent score argmax and exact-tie column order");
  Require(actions[0].character.desired_move_direction == Vec3{1, 0, 0} &&
              actions[0].character.desired_speed == 2 && actions[1].character.desired_speed == 3,
          "same common AIAction mapping");
  const auto original = actions;
  Require(runtime->Evaluate(observations, actions) == PolicyEvaluationStatus::Ready &&
              actions == original,
          "repeat identical CPU batch");
  auto reordered = observations;
  std::swap(reordered[0], reordered[1]);
  Require(runtime->Evaluate(reordered, actions) == PolicyEvaluationStatus::Ready &&
              actions[0].action_id == 30 && actions[1].action_id == 20,
          "input agent order preserved");
  const std::vector<AIAction> sentinel{{999, {}}};
  auto refuse = [&](std::vector<PolicyObservation> batch) {
    actions = sentinel;
    Require(runtime->Evaluate(batch, actions) == PolicyEvaluationStatus::Invalid &&
                actions == sentinel,
            "invalid batch must preserve previous output");
  };
  auto invalid = observations;
  invalid[0].agent = 0;
  refuse(invalid);
  invalid = observations;
  invalid[0].agent = invalid[1].agent;
  refuse(invalid);
  invalid = observations;
  invalid[0].values.push_back(1);
  refuse(invalid);
  invalid = observations;
  invalid[0].values[0] = std::numeric_limits<float>::quiet_NaN();
  refuse(invalid);
  invalid = observations;
  invalid[0].values[1] = std::numeric_limits<float>::infinity();
  refuse(invalid);
  invalid.clear();
  for (AgentId id = 1; id <= 9; ++id)
    invalid.push_back({id, {1, 0}});
  refuse(invalid);
  actions = sentinel;
  Require(runtime->Evaluate({}, actions) == PolicyEvaluationStatus::Ready && actions.empty(),
          "empty ready batch without model run");
  actions = sentinel;
  const std::vector<PolicyObservation> overflow{{1, {std::numeric_limits<float>::max(), 0}}};
  Require(runtime->Evaluate(overflow, actions) == PolicyEvaluationStatus::Invalid &&
              actions == sentinel,
          "finite inputs producing infinite scores refused transactionally");
}
void Admission(const std::filesystem::path &root) {
  const auto bytes = Read(root / "valid.onnx");
  auto config = Config();
  Require(!CreateOnnxPolicyRuntime({}, config), "empty model refused");
  auto truncated = bytes;
  truncated.resize(8);
  Require(!CreateOnnxPolicyRuntime(truncated, config), "malformed model refused");
  for (auto name : {"fixed-batch", "wrong-width", "wrong-actions", "input-int64", "output-vector",
                    "two-inputs", "two-outputs"})
    Require(!CreateOnnxPolicyRuntime(Read(root / (std::string(name) + ".onnx")), config),
            "strict model tensor contract");
  auto reject = [&](const OnnxPolicyConfig &c) {
    Require(!CreateOnnxPolicyRuntime(bytes, c),
            "invalid configuration rejected before session publication");
  };
  config.policy_id.clear();
  reject(config);
  config = Config();
  config.policy_id = std::string("x\0y", 3);
  reject(config);
  config = Config();
  config.version = 0;
  reject(config);
  config = Config();
  config.observation_dimensions = 257;
  reject(config);
  config = Config();
  config.max_batch = 0;
  reject(config);
  config.max_batch = 1025;
  reject(config);
  config = Config();
  config.max_model_bytes = 1;
  reject(config);
  config.max_model_bytes = 65U * 1024U * 1024U;
  reject(config);
  config = Config();
  config.actions.clear();
  reject(config);
  config = Config();
  config.actions[1].action_id = 10;
  reject(config);
  config = Config();
  config.actions[0].character.desired_speed = -1;
  reject(config);
  config = Config();
  config.actions[0].character.desired_facing.x = std::numeric_limits<double>::infinity();
  reject(config);
  config = Config();
  config.actions[0].character.movement_mode = static_cast<CharacterMovementMode>(99);
  reject(config);
  auto nan = CreateOnnxPolicyRuntime(Read(root / "nan-scores.onnx"), Config());
  Require(nan != nullptr, "nonfinite-score model metadata admitted");
  std::vector<AIAction> actions{{999, {}}};
  const auto before = actions;
  const std::vector<PolicyObservation> input{{1, {1, 0}}};
  Require(nan->Evaluate(input, actions) == PolicyEvaluationStatus::Invalid && actions == before,
          "actual nonfinite model output never published");
  auto failing = CreateOnnxPolicyRuntime(Read(root / "run-error.onnx"), Config());
  Require(failing != nullptr, "runtime-failure model metadata admitted");
  Require(failing->Evaluate(input, actions) == PolicyEvaluationStatus::Unavailable &&
              actions == before,
          "actual ORT run failure preserves output");
  PolicyRuntimeDriver fallback(*failing, {888, {}}, 2);
  const auto result = fallback.Evaluate(input, 1);
  Require(result.used_fallback && result.status == PolicyEvaluationStatus::Unavailable &&
              result.actions[0].action_id == 888,
          "real provider failure enters common fallback");
}
class DeferredPolicy final : public IPolicyRuntime {
public:
  explicit DeferredPolicy(IPolicyRuntime &real) : real_(real) {}
  const char *PolicyId() const noexcept override {
    return id.empty() ? real_.PolicyId() : id.c_str();
  }
  std::uint64_t PolicyVersion() const noexcept override {
    return version ? version : real_.PolicyVersion();
  }
  PolicyEvaluationStatus Evaluate(std::span<const PolicyObservation> input,
                                  std::vector<AIAction> &actions) override {
    return deferred ? PolicyEvaluationStatus::Deferred : real_.Evaluate(input, actions);
  }
  bool deferred{};
  std::string id;
  std::uint64_t version{};

private:
  IPolicyRuntime &real_;
};
void CacheIdentity(const std::filesystem::path &root) {
  auto real = CreateOnnxPolicyRuntime(Read(root / "valid.onnx"), Config());
  Require(real != nullptr, "cache real ONNX session");
  DeferredPolicy policy(*real);
  PolicyRuntimeDriver driver(policy, {999, {}}, 4);
  const std::vector<PolicyObservation> a{{1, {1, 0}}, {2, {0, 1}}};
  auto ready = driver.Evaluate(a, 1);
  Require(!ready.used_fallback && ready.actions[0].action_id == 20, "cache actual model result");
  policy.deferred = true;
  Require(driver.Evaluate(a, 2).reused_cached,
          "same ordered agents/model can reuse bounded-age action");
  auto b = a;
  std::swap(b[0], b[1]);
  Require(driver.Evaluate(b, 2).used_fallback, "reordered agents cannot receive old ordered batch");
  b = a;
  b[0].agent = 3;
  Require(driver.Evaluate(b, 2).used_fallback,
          "same-size different agent batch cannot receive cached action");
  policy.version = 8;
  Require(driver.Evaluate(a, 2).used_fallback,
          "new policy version cannot reuse older model output");
  policy.version = 7;
  policy.id = "another-policy";
  Require(driver.Evaluate(a, 2).used_fallback, "new policy identity cannot reuse old output");
  policy.id.clear();
  Require(driver.Evaluate(a, 10).used_fallback, "stale cache still expires");
}
class Environment final : public ISelfPlayEnvironment {
public:
  Environment(AgentId id, bool forward) : id_(id), forward_(forward) {}
  bool Reset(std::uint64_t) override {
    step_ = 0;
    position = {};
    return true;
  }
  std::vector<PolicyObservation> Observe() const override {
    return {{id_, forward_ ? std::vector<float>{0, 1} : std::vector<float>{1, 0}}};
  }
  bool ApplyActions(std::span<const AIAction> actions) override {
    if (actions.size() != 1)
      return false;
    action_ = actions[0];
    return true;
  }
  bool StepSimulation() override {
    position.x +=
        action_.character.desired_move_direction.x * action_.character.desired_speed * 0.1;
    position.z +=
        action_.character.desired_move_direction.z * action_.character.desired_speed * 0.1;
    ++step_;
    return true;
  }
  std::vector<double> Rewards() const override { return {position.x + position.z}; }
  bool Done() const override { return step_ == 3; }
  Vec3 position;

private:
  AgentId id_{};
  bool forward_{};
  unsigned step_{};
  AIAction action_;
};
void SelfPlay(const std::filesystem::path &root) {
  auto runtime = CreateOnnxPolicyRuntime(Read(root / "valid.onnx"), Config());
  Require(runtime != nullptr, "self-play real policy");
  Environment right(10, false), forward(20, true);
  SelfPlayBridge a(right), b(forward);
  Require(a.Reset(5).has_value() && b.Reset(9).has_value(), "actual self-play environment reset");
  PolicyRuntimeDriver first(*runtime, {999, {}}, 2), second(*runtime, {999, {}}, 2);
  for (std::uint64_t tick = 1; tick <= 3; ++tick) {
    auto x = first.Evaluate(right.Observe(), tick), z = second.Evaluate(forward.Observe(), tick);
    Require(!x.used_fallback && !z.used_fallback && x.actions[0].action_id == 20 &&
                z.actions[0].action_id == 30,
            "same real session produces independent world actions");
    Require(a.Step(x.actions).has_value() && b.Step(z.actions).has_value(),
            "inferred common actions drive real self-play step");
  }
  Require(right.Done() && forward.Done() && std::abs(right.position.x - 0.6) < 1e-9 &&
              std::abs(forward.position.z - 0.9) < 1e-9,
          "independent expected self-play movement");
}

void ActualJobInference(const std::filesystem::path &root) {
  using namespace std::chrono_literals;
  nexora::core::JobSystem pool{1};
  pool.Start();
  JobPolicyRuntime first(pool), second(pool);
  const auto bytes = Read(root / "valid.onnx");
  Require(first.Bind(CreateOnnxPolicyRuntime(bytes, Config()), 1) &&
              second.Bind(CreateOnnxPolicyRuntime(bytes, Config()), 1),
          "own independent real sessions");
  std::promise<void> entered, release;
  auto released = release.get_future().share();
  nexora::core::JobDescriptor descriptor;
  descriptor.function = [&entered, released](const auto &) {
    entered.set_value();
    if (released.wait_for(8s) != std::future_status::ready)
      throw std::runtime_error("actual ONNX queue gate timed out");
  };
  auto blocker = pool.Submit(std::move(descriptor));
  struct Release {
    std::promise<void> &p;
    bool open{};
    void Open() {
      if (!open) {
        p.set_value();
        open = true;
      }
    }
    ~Release() { Open(); }
  } guard{release};
  Require(entered.get_future().wait_for(3s) == std::future_status::ready, "ONNX worker blocked");
  std::vector<PolicyObservation> right{{42, {1, 0}}}, forward{{42, {0, 1}}};
  std::vector<AIAction> a{{999, {}}}, b = a;
  Require(first.EvaluateAt(right, 10, a).status == PolicyEvaluationStatus::Deferred &&
              second.EvaluateAt(forward, 10, b).status == PolicyEvaluationStatus::Deferred &&
              a[0].action_id == 999 && b[0].action_id == 999,
          "real sessions queued without caller execution");
  right[0].values = {-1, -1}; // Worker keeps its owned original {1,0} input.
  guard.Open();
  pool.Wait(blocker);
  pool.Stop();
  auto x = first.EvaluateAt(right, 11, a), z = second.EvaluateAt(forward, 11, b);
  Require(x.status == PolicyEvaluationStatus::Ready && z.status == PolicyEvaluationStatus::Ready &&
              x.source_tick == 10 && z.source_tick == 10 && a[0].action_id == 20 &&
              b[0].action_id == 30,
          "actual jobs retain independent world inputs and source time");
  PolicyRuntimeDriver driver(first, {999, {}}, 2);
  pool.Start();
  Require(driver.Evaluate(right, 11).used_fallback, "first background sample uses common fallback");
  pool.Stop();
  auto fresh = driver.Evaluate(right, 12);
  Require(!fresh.used_fallback && fresh.source_tick == 11 && fresh.actions[0].action_id == 10,
          "common driver consumes real background result without restamping");
  Require(first.Reset(2), "real session epoch reset");
  auto reset = driver.Evaluate(right, 12);
  Require(reset.used_fallback && reset.epoch == 2, "reset invalidates real session common cache");
  pool.Start();
  first.EvaluateAt(right, 12, a); // Retry stopped-pool submission at same tick.
  pool.Stop();
  x = first.EvaluateAt(right, 12, a);
  Require(x.status == PolicyEvaluationStatus::Ready && x.epoch == 2 && a[0].action_id == 10,
          "real session survives reset and same-tick pool retry");
  pool.Start();
  first.EvaluateAt(forward, 13, a);
  pool.Stop();
  a = {{999, {}}};
  Require(first.EvaluateAt(forward, 16, a).status != PolicyEvaluationStatus::Ready &&
              a[0].action_id == 999,
          "late actual ONNX result never extends freshness budget");
}
} // namespace
int main(int argc, char **argv) {
  try {
    Require(argc == 2 || (argc == 3 && std::string(argv[2]) == "--jobs"),
            "model directory required");
    const std::filesystem::path root(argv[1]);
    if (argc == 3) {
      ActualJobInference(root);
      return 0;
    }
    ActualInference(root);
    Admission(root);
    CacheIdentity(root);
    SelfPlay(root);
    return 0;
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
