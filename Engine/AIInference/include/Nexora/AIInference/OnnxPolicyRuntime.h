#pragma once

#include "Nexora/AI/AI.h"
#include "Nexora/AIInference/Api.h"

namespace nexora::ai::inference {

struct OnnxPolicyConfig final {
  std::string policy_id;
  std::uint64_t version{};
  std::size_t observation_dimensions{};
  std::size_t max_batch{128};
  std::size_t max_model_bytes{64U * 1024U * 1024U};
  // Output column order; the first highest finite score wins, including exact ties.
  std::vector<AIAction> actions;
};

// Owns copied config/model bytes and a real CPU ONNX session. Identity/model remain immutable.
// Requires one float32 [dynamic_batch, dimensions] input and one float32 [dynamic_batch, actions]
// output. No custom execution providers, callbacks, filesystem reads or gameplay writes are added.
// Model graphs must be admitted by the host; internal graph work/memory is model-dependent.
// Invalid admission/provider errors return null; standard allocation exceptions may propagate.
[[nodiscard]] NEXORA_AI_INFERENCE_API std::unique_ptr<IPolicyRuntime>
CreateOnnxPolicyRuntime(std::span<const std::byte> model, const OnnxPolicyConfig &config);
} // namespace nexora::ai::inference
