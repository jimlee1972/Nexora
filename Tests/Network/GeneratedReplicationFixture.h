#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>
#if defined(__clang__)
#define NEXORA_REPLICATION_FIXTURE_REFLECT [[clang::annotate("nexora:reflect")]]
#else
#define NEXORA_REPLICATION_FIXTURE_REFLECT
#endif
struct NEXORA_REPLICATION_FIXTURE_REFLECT GeneratedAvatar final {
  std::int64_t position{};
  std::uint64_t tick{};
  std::vector<std::byte> label;
};
struct NEXORA_REPLICATION_FIXTURE_REFLECT GeneratedAction final {
  std::vector<std::byte> body;
  std::uint64_t sequence{};
  std::int64_t strength{};
};
#undef NEXORA_REPLICATION_FIXTURE_REFLECT
