#include "Nexora/AIInference/OnnxPolicyRuntime.h"

#include <cpu_provider_factory.h>
#include <onnxruntime_cxx_api.h>

#include <array>
#include <cmath>
#include <stdexcept>
#include <unordered_set>

static_assert(ORT_API_VERSION >= 23, "ONNX Runtime API 23 or newer is required");

namespace nexora::ai::inference {
namespace {
constexpr std::size_t MaximumModelBytes = 64U * 1024U * 1024U;
constexpr std::size_t MaximumBatch = 1024;
constexpr std::size_t MaximumDimensions = 256;
bool Direction(Vec3 v) {
  return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z) && std::abs(v.x) <= 1 &&
         std::abs(v.y) <= 1 && std::abs(v.z) <= 1;
}
bool Valid(const OnnxPolicyConfig &config, std::size_t model_size) {
  if (config.policy_id.empty() || config.policy_id.size() > 128 ||
      config.policy_id.find('\0') != std::string::npos || config.version == 0 ||
      config.observation_dimensions == 0 || config.observation_dimensions > MaximumDimensions ||
      config.max_batch == 0 || config.max_batch > MaximumBatch || config.max_model_bytes == 0 ||
      config.max_model_bytes > MaximumModelBytes || model_size == 0 ||
      model_size > config.max_model_bytes || config.actions.empty() ||
      config.actions.size() > MaximumDimensions)
    return false;
  std::unordered_set<std::uint32_t> ids;
  for (const auto &action : config.actions) {
    const auto &intent = action.character;
    if (action.action_id == 0 || !ids.insert(action.action_id).second ||
        !Direction(intent.desired_move_direction) || !Direction(intent.desired_facing) ||
        !std::isfinite(intent.desired_speed) || intent.desired_speed < 0 ||
        intent.desired_speed > 1000 || intent.movement_mode > CharacterMovementMode::Disabled)
      return false;
  }
  return true;
}
bool Matrix(const Ort::TypeInfo &type, std::size_t width) {
  if (type.GetONNXType() != ONNX_TYPE_TENSOR)
    return false;
  const auto tensor = type.GetTensorTypeAndShapeInfo();
  const auto shape = tensor.GetShape();
  return tensor.GetElementType() == ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT && shape.size() == 2 &&
         shape[0] == -1 && shape[1] == static_cast<std::int64_t>(width);
}
class CpuPolicy final : public IPolicyRuntime {
public:
  CpuPolicy(std::span<const std::byte> model, const OnnxPolicyConfig &config)
      : config_(config), model_(model.begin(), model.end()),
        environment_(ORT_LOGGING_LEVEL_FATAL, "nexora-policy"), session_(nullptr) {
    Ort::SessionOptions options;
    options.SetIntraOpNumThreads(1);
    options.SetInterOpNumThreads(1);
    options.SetExecutionMode(ExecutionMode::ORT_SEQUENTIAL);
    options.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_DISABLE_ALL);
    options.DisableMemPattern();
    options.DisableCpuMemArena();
    options.AppendExecutionProvider_CPU(0);
    session_ = Ort::Session(environment_, model_.data(), model_.size(), options);
    if (session_.GetInputCount() != 1 || session_.GetOutputCount() != 1 ||
        !Matrix(session_.GetInputTypeInfo(0), config_.observation_dimensions) ||
        !Matrix(session_.GetOutputTypeInfo(0), config_.actions.size()))
      throw std::invalid_argument("unsupported ONNX policy tensor contract");
    Ort::AllocatorWithDefaultOptions allocator;
    const auto input = session_.GetInputNameAllocated(0, allocator);
    const auto output = session_.GetOutputNameAllocated(0, allocator);
    if (!input || !output || !*input.get() || !*output.get())
      throw std::invalid_argument("missing ONNX policy tensor names");
    input_ = input.get();
    output_ = output.get();
  }
  const char *PolicyId() const noexcept override { return config_.policy_id.c_str(); }
  std::uint64_t PolicyVersion() const noexcept override { return config_.version; }
  PolicyEvaluationStatus Evaluate(std::span<const PolicyObservation> observations,
                                  std::vector<AIAction> &actions) override {
    if (observations.size() > config_.max_batch)
      return PolicyEvaluationStatus::Invalid;
    std::unordered_set<AgentId> ids;
    std::vector<float> values;
    values.reserve(observations.size() * config_.observation_dimensions);
    for (const auto &observation : observations) {
      if (observation.agent == 0 || !ids.insert(observation.agent).second ||
          observation.values.size() != config_.observation_dimensions)
        return PolicyEvaluationStatus::Invalid;
      for (const auto value : observation.values) {
        if (!std::isfinite(value))
          return PolicyEvaluationStatus::Invalid;
        values.push_back(value);
      }
    }
    std::vector<AIAction> candidate;
    candidate.reserve(observations.size());
    if (observations.empty()) {
      actions.swap(candidate);
      return PolicyEvaluationStatus::Ready;
    }
    try {
      const std::array<std::int64_t, 2> shape{
          static_cast<std::int64_t>(observations.size()),
          static_cast<std::int64_t>(config_.observation_dimensions)};
      auto memory = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
      auto input = Ort::Value::CreateTensor<float>(memory, values.data(), values.size(),
                                                   shape.data(), shape.size());
      const char *input_name = input_.c_str(), *output_name = output_.c_str();
      auto outputs =
          session_.Run(Ort::RunOptions{nullptr}, &input_name, &input, 1, &output_name, 1);
      if (outputs.size() != 1 || !outputs[0].IsTensor())
        return PolicyEvaluationStatus::Invalid;
      const auto type = outputs[0].GetTensorTypeAndShapeInfo();
      const std::vector<std::int64_t> expected{shape[0],
                                               static_cast<std::int64_t>(config_.actions.size())};
      if (type.GetElementType() != ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT ||
          type.GetShape() != expected)
        return PolicyEvaluationStatus::Invalid;
      const auto *scores = outputs[0].GetTensorData<float>();
      for (std::size_t row = 0; row < observations.size(); ++row) {
        std::size_t best = 0;
        const auto *score = scores + row * config_.actions.size();
        for (std::size_t column = 0; column < config_.actions.size(); ++column) {
          if (!std::isfinite(score[column]))
            return PolicyEvaluationStatus::Invalid;
          if (score[column] > score[best])
            best = column;
        }
        candidate.push_back(config_.actions[best]);
      }
    } catch (const Ort::Exception &) {
      return PolicyEvaluationStatus::Unavailable;
    }
    actions.swap(candidate);
    return PolicyEvaluationStatus::Ready;
  }

private:
  const OnnxPolicyConfig config_;
  const std::vector<std::byte> model_;
  Ort::Env environment_;
  Ort::Session session_;
  std::string input_, output_;
};
} // namespace

std::unique_ptr<IPolicyRuntime> CreateOnnxPolicyRuntime(std::span<const std::byte> model,
                                                        const OnnxPolicyConfig &config) {
  if (!Valid(config, model.size()))
    return {};
  try {
    return std::make_unique<CpuPolicy>(model, config);
  } catch (const Ort::Exception &) {
    return {};
  } catch (const std::invalid_argument &) {
    return {};
  }
}
} // namespace nexora::ai::inference
