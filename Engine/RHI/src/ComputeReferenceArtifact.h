#pragma once
#include "Nexora/RHI/Types.h"
#include <stdexcept>
namespace nexora::rhi::detail {
inline const char *ComputeReferenceEnvironment(ComputeShaderVariant variant, Backend backend) {
  const unsigned program =
      variant == ComputeShaderVariant::RayReference               ? 0
      : variant == ComputeShaderVariant::SamplerFeedbackReference ? 1
      : variant == ComputeShaderVariant::LinearBlendSkinning      ? 5
      : variant == ComputeShaderVariant::CompressedPoseSampling   ? 6
      : variant == ComputeShaderVariant::PoseHierarchyPalette     ? 7
      : variant == ComputeShaderVariant::PoseMaskedBlend          ? 8
      : variant == ComputeShaderVariant::PoseMaskedAdditive       ? 9
      : IsModernComputeReference(variant)
          ? 2 + static_cast<unsigned>(variant) -
                static_cast<unsigned>(ComputeShaderVariant::LongVectorReference)
          : throw std::invalid_argument("invalid compute reference recipe");
  const unsigned api = backend == Backend::Direct3D12 ? 0
                       : backend == Backend::Vulkan   ? 1
                       : backend == Backend::Metal
                           ? 2
                           : throw std::invalid_argument("invalid compute reference backend");
  static constexpr const char *names[][3]{
      {"NEXORA_SLANG_RAY_REFERENCE_DXIL_PATH", "NEXORA_SLANG_RAY_REFERENCE_SPIRV_PATH",
       "NEXORA_SLANG_RAY_REFERENCE_METAL_PATH"},
      {"NEXORA_SLANG_FEEDBACK_REFERENCE_DXIL_PATH", "NEXORA_SLANG_FEEDBACK_REFERENCE_SPIRV_PATH",
       "NEXORA_SLANG_FEEDBACK_REFERENCE_METAL_PATH"},
      {"NEXORA_SLANG_LONG_VECTOR_REFERENCE_DXIL_PATH",
       "NEXORA_SLANG_LONG_VECTOR_REFERENCE_SPIRV_PATH",
       "NEXORA_SLANG_LONG_VECTOR_REFERENCE_METAL_PATH"},
      {"NEXORA_SLANG_LINEAR_ALGEBRA_REFERENCE_DXIL_PATH",
       "NEXORA_SLANG_LINEAR_ALGEBRA_REFERENCE_SPIRV_PATH",
       "NEXORA_SLANG_LINEAR_ALGEBRA_REFERENCE_METAL_PATH"},
      {"NEXORA_SLANG_GROUP_SHARED_REFERENCE_DXIL_PATH",
       "NEXORA_SLANG_GROUP_SHARED_REFERENCE_SPIRV_PATH",
       "NEXORA_SLANG_GROUP_SHARED_REFERENCE_METAL_PATH"},
      {"NEXORA_SLANG_SKINNING_DXIL_PATH", "NEXORA_SLANG_SKINNING_SPIRV_PATH",
       "NEXORA_SLANG_SKINNING_METAL_PATH"},
      {"NEXORA_SLANG_POSE_SAMPLING_DXIL_PATH", "NEXORA_SLANG_POSE_SAMPLING_SPIRV_PATH",
       "NEXORA_SLANG_POSE_SAMPLING_METAL_PATH"},
      {"NEXORA_SLANG_POSE_PALETTE_DXIL_PATH", "NEXORA_SLANG_POSE_PALETTE_SPIRV_PATH",
       "NEXORA_SLANG_POSE_PALETTE_METAL_PATH"},
      {"NEXORA_SLANG_POSE_BLEND_DXIL_PATH", "NEXORA_SLANG_POSE_BLEND_SPIRV_PATH",
       "NEXORA_SLANG_POSE_BLEND_METAL_PATH"},
      {"NEXORA_SLANG_POSE_ADDITIVE_DXIL_PATH", "NEXORA_SLANG_POSE_ADDITIVE_SPIRV_PATH",
       "NEXORA_SLANG_POSE_ADDITIVE_METAL_PATH"}};
  return names[program][api];
}
} // namespace nexora::rhi::detail
