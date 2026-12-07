#pragma once

#include "Nexora/AI/SelfPlayJobs.h"

namespace nexora::ai {
inline constexpr std::size_t SelfPlayExperienceHeaderBytes = 96;
inline constexpr std::size_t SelfPlayExperienceMaximumBytes = 8U * 1024U * 1024U;
struct SelfPlayRecordingConfig final {
  bool enabled{false};
  std::size_t maximum_experience_bytes{2U * 1024U * 1024U};
};
struct SelfPlayExperience final {
  SelfPlayJobOperation operation{SelfPlayJobOperation::Reset};
  SelfPlayWorldId world{};
  std::uint64_t epoch{}, seed{}, policy_version{}, environment_source_tick{};
  std::string policy_id;
  std::optional<std::uint64_t> observation_source_tick, policy_source_tick;
  std::vector<PolicyObservation> before;
  std::vector<AIAction> actions;
  SelfPlayFrame after;
  bool truncated{};
};

// NXSP v1: fixed96-byte LE header, opaque non-NUL policy ID, explicit rows/actions, whole-record
// CRC32. Stateless framing only: the host owns session/schema/agent-lifecycle/reward meaning and
// transport authentication. Source clocks must satisfy observation < policy < environment for
// steps; reset has neither prior clock.
[[nodiscard]] NEXORA_AI_API std::optional<std::size_t>
SelfPlayExperienceEncodedSize(const SelfPlayExperience &experience) noexcept;
// Invalid/over-limit input returns nullopt without publication; standard allocation exceptions
// propagate.
[[nodiscard]] NEXORA_AI_API std::optional<std::vector<std::byte>>
EncodeSelfPlayExperience(const SelfPlayExperience &experience,
                         std::size_t maximum_bytes = 2U * 1024U * 1024U);
// A complete bounded allocation-free validation pass precedes all output allocation.
// The borrowed packet must stay immutable for this synchronous call. Returned storage is owning.
[[nodiscard]] NEXORA_AI_API std::optional<SelfPlayExperience>
DecodeSelfPlayExperience(std::span<const std::byte> bytes,
                         std::size_t maximum_bytes = 2U * 1024U * 1024U);
} // namespace nexora::ai
