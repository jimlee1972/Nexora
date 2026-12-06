#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>
#if defined(__clang__)
#define NEXORA_GENERATED_QUANTIZED_REFLECT [[clang::annotate("nexora:reflect")]]
#else
#define NEXORA_GENERATED_QUANTIZED_REFLECT
#endif
struct NEXORA_GENERATED_QUANTIZED_REFLECT GeneratedQuantizedMotion final {
  std::array<float, 3> position{};
  float phase{};
  double time{};
  std::vector<std::byte> label;
};
struct NEXORA_GENERATED_QUANTIZED_REFLECT GeneratedQuantizedAction final {
  std::vector<std::byte> body;
  std::uint64_t sequence{};
  float intensity{};
  double stamp{};
  std::array<float, 3> impulse{};
};
#undef NEXORA_GENERATED_QUANTIZED_REFLECT
