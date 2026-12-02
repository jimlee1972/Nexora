#pragma once
#include "Nexora/Runtime/GameRenderComponents.h"
namespace nexora::runtime {
inline constexpr std::uint64_t kGameSpriteMaskType = 0x45444d41534b0001ULL;
inline constexpr std::string_view kGameSpriteMaskName = "editor.sprite.mask";
inline constexpr std::uint64_t kGameMaskReceiverType = 0x45444d41534b0002ULL;
inline constexpr std::string_view kGameMaskReceiverName = "editor.sprite.mask-receiver";
struct GameSpriteMask final {
  AssetUuid source;
  float cutoff{.5F}, opacity{1};
  std::uint32_t flags{4}; // soft=1, exclude=2, enabled=4, flip X=8, flip Y=16
};
struct GameMaskReceiver final {
  Id root{};
  std::uint32_t interaction{};
};
[[nodiscard]] inline std::optional<GameSpriteMask>
ReadGameSpriteMask(std::uint64_t type, std::string_view name, std::span<const std::byte> bytes) {
  if (type != kGameSpriteMaskType || name != kGameSpriteMaskName || bytes.size() != 29 ||
      bytes[0] != std::byte{1})
    return {};
  GameSpriteMask value{
      {render_wire::Read(bytes, 1, 8), render_wire::Read(bytes, 9, 8)},
      std::bit_cast<float>(static_cast<std::uint32_t>(render_wire::Read(bytes, 17, 4))),
      std::bit_cast<float>(static_cast<std::uint32_t>(render_wire::Read(bytes, 21, 4))),
      static_cast<std::uint32_t>(render_wire::Read(bytes, 25, 4))};
  if (value.source == AssetUuid{} || value.flags > 31 || !std::isfinite(value.cutoff) ||
      !std::isfinite(value.opacity) || value.cutoff < 0 || value.cutoff > 1 || value.opacity < 0 ||
      value.opacity > 1)
    return {};
  return value;
}
[[nodiscard]] inline ByteBuffer EncodeGameSpriteMask(const GameSpriteMask &value) {
  ByteBuffer bytes{std::byte{1}};
  render_wire::Write(bytes, value.source.high, 8);
  render_wire::Write(bytes, value.source.low, 8);
  render_wire::Write(bytes, std::bit_cast<std::uint32_t>(value.cutoff), 4);
  render_wire::Write(bytes, std::bit_cast<std::uint32_t>(value.opacity), 4);
  render_wire::Write(bytes, value.flags, 4);
  return ReadGameSpriteMask(kGameSpriteMaskType, kGameSpriteMaskName, bytes) ? bytes : ByteBuffer{};
}
[[nodiscard]] inline std::optional<GameMaskReceiver>
ReadGameMaskReceiver(std::uint64_t type, std::string_view name, std::span<const std::byte> bytes) {
  if (type != kGameMaskReceiverType || name != kGameMaskReceiverName || bytes.size() != 13 ||
      bytes[0] != std::byte{1})
    return {};
  GameMaskReceiver value{render_wire::Read(bytes, 1, 8),
                         static_cast<std::uint32_t>(render_wire::Read(bytes, 9, 4))};
  return value.interaction > 2 || (!value.interaction && value.root) ? std::nullopt
                                                                     : std::optional(value);
}
[[nodiscard]] inline ByteBuffer EncodeGameMaskReceiver(const GameMaskReceiver &value) {
  ByteBuffer bytes{std::byte{1}};
  render_wire::Write(bytes, value.root, 8);
  render_wire::Write(bytes, value.interaction, 4);
  return ReadGameMaskReceiver(kGameMaskReceiverType, kGameMaskReceiverName, bytes) ? bytes
                                                                                   : ByteBuffer{};
}
} // namespace nexora::runtime
