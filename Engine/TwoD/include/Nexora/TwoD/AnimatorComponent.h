#pragma once
#include "Nexora/TwoD/AnimationStateMachine.h"
#include <functional>
namespace nexora::twod {
[[nodiscard]] NEXORA_2D_API std::vector<AssetId> AnimationGraphClips(const AnimationGraph &);
[[nodiscard]] NEXORA_2D_API Bytes EncodeAnimatorComponent(const AnimationGraph &);
// An optional resolver refreshes every embedded Clip before admission, retaining graph topology.
[[nodiscard]] NEXORA_2D_API std::optional<AnimationGraph>
DecodeAnimatorComponent(std::uint64_t type, std::string_view name, std::span<const std::byte>,
                        const std::function<std::shared_ptr<const Clip>(AssetId)> & = {});
} // namespace nexora::twod
