#pragma once
#include "Nexora/Runtime/Runtime.h"
#include "Nexora/TwoD/Assets.h"
namespace nexora::twod {
enum class SpriteMaskInteraction : std::uint32_t { None, Inside, Outside };
struct SpriteMaskReceiver final {
  SpriteMaskInteraction interaction{};
  runtime::Id root{}; // Zero inherits the nearest ancestor mask; pool instances have no ancestors.
  bool operator==(const SpriteMaskReceiver &) const = default;
};
struct SpriteMaskSettings final {
  AssetId source;
  float cutoff{.5F}, opacity{1};
  bool soft{}, exclude{}, enabled{true}, flipX{}, flipY{};
  bool operator==(const SpriteMaskSettings &) const = default;
};
struct SpriteMaskInstance final {
  runtime::Id id{}, parent{};
  SpriteMaskSettings settings;
  runtime::TransformMatrix matrix{runtime::ToMatrix({})};
};
struct SpriteMaskMember final {
  std::uint64_t instance{};
  runtime::Id root{};
  SpriteMaskInteraction interaction{};
};
struct SpriteMasks final {
  std::span<const SpriteMaskInstance> masks;
  std::span<const SpriteMaskMember> members;
};
struct SceneSpriteMasks final {
  std::vector<SpriteMaskInstance> masks;
  std::vector<SpriteMaskMember> members;
  [[nodiscard]] SpriteMasks View() const noexcept { return {masks, members}; }
};
[[nodiscard]] NEXORA_2D_API bool ValidateSpriteMaskSettings(const SpriteMaskSettings &) noexcept;
[[nodiscard]] NEXORA_2D_API Bytes EncodeMaskComponent(const SpriteMaskSettings &);
[[nodiscard]] NEXORA_2D_API std::optional<SpriteMaskSettings>
DecodeMaskComponent(std::uint64_t type, std::string_view name, std::span<const std::byte>);
[[nodiscard]] NEXORA_2D_API Bytes EncodeMaskReceiverComponent(const SpriteMaskReceiver &);
[[nodiscard]] NEXORA_2D_API std::optional<SpriteMaskReceiver>
DecodeMaskReceiverComponent(std::uint64_t type, std::string_view name, std::span<const std::byte>);
} // namespace nexora::twod
