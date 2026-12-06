#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#if defined(__clang__)
#define NEXORA_GENERATED_TEXT_REFLECT [[clang::annotate("nexora:reflect")]]
#else
#define NEXORA_GENERATED_TEXT_REFLECT
#endif
struct NEXORA_GENERATED_TEXT_REFLECT GeneratedTextAvatar final {
  bool active{};
  std::string private_label, initial_label, label;
};
struct NEXORA_GENERATED_TEXT_REFLECT GeneratedTextAction final {
  std::vector<std::byte> body;
  std::uint64_t sequence{};
  bool enabled{};
  std::string text;
};
struct NEXORA_GENERATED_TEXT_REFLECT GeneratedEmptyText final {
  std::string text;
};
#undef NEXORA_GENERATED_TEXT_REFLECT
