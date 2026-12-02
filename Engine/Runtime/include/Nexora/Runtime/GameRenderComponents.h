#pragma once
#include "Nexora/Runtime/ProjectPackage.h"
#include <bit>
#include <cmath>

namespace nexora::runtime {
// Versioned authoring wires. Runtime transports these without depending on TwoD.
inline constexpr std::uint64_t kGameSpriteRenderType = 0x4544535052540002ULL;
inline constexpr std::string_view kGameSpriteRenderName = "editor.sprite.render";
inline constexpr std::uint64_t kGameSortingGroupType = 0x4544535052540003ULL;
inline constexpr std::string_view kGameSortingGroupName = "editor.sprite.sorting-group";
struct GameSpriteRender final {
  std::uint32_t mode{};
  float width{1}, height{1};
  Id group{}; // authored entity ID, remapped by the admitting scene instance
  bool operator==(const GameSpriteRender &) const = default;
};
struct GameSortingGroup final {
  std::int32_t layer{}, order{};
  bool sort_y{};
  bool operator==(const GameSortingGroup &) const = default;
};
namespace render_wire {
inline void Write(ByteBuffer &bytes, std::uint64_t value, unsigned count) {
  for (unsigned i = 0; i < count; ++i)
    bytes.push_back(std::byte(value >> (8 * i)));
}
inline std::uint64_t Read(std::span<const std::byte> bytes, unsigned offset, unsigned count) {
  std::uint64_t value{};
  for (unsigned i = 0; i < count; ++i)
    value |= std::uint64_t(std::to_integer<unsigned char>(bytes[offset + i])) << (8 * i);
  return value;
}
} // namespace render_wire
inline bool ValidateGameSpriteRender(const GameSpriteRender &value) {
  return value.mode <= 2 && std::isfinite(value.width) && std::isfinite(value.height) &&
         value.width > 0 && value.height > 0 && value.width <= 1000000 && value.height <= 1000000;
}
[[nodiscard]] inline ByteBuffer EncodeGameSpriteRender(const GameSpriteRender &value) {
  if (!ValidateGameSpriteRender(value))
    return {};
  ByteBuffer bytes{std::byte{1}};
  render_wire::Write(bytes, value.mode, 4);
  render_wire::Write(bytes, std::bit_cast<std::uint32_t>(value.width), 4);
  render_wire::Write(bytes, std::bit_cast<std::uint32_t>(value.height), 4);
  render_wire::Write(bytes, value.group, 8);
  return bytes;
}
[[nodiscard]] inline std::optional<GameSpriteRender>
ReadGameSpriteRender(std::uint64_t type, std::string_view name, std::span<const std::byte> bytes) {
  if (type != kGameSpriteRenderType || name != kGameSpriteRenderName || bytes.size() != 21 ||
      bytes[0] != std::byte{1})
    return {};
  const GameSpriteRender value{
      static_cast<std::uint32_t>(render_wire::Read(bytes, 1, 4)),
      std::bit_cast<float>(static_cast<std::uint32_t>(render_wire::Read(bytes, 5, 4))),
      std::bit_cast<float>(static_cast<std::uint32_t>(render_wire::Read(bytes, 9, 4))),
      render_wire::Read(bytes, 13, 8)};
  return ValidateGameSpriteRender(value) ? std::optional{value} : std::nullopt;
}
[[nodiscard]] inline ByteBuffer EncodeGameSortingGroup(const GameSortingGroup &value) {
  ByteBuffer bytes{std::byte{1}};
  render_wire::Write(bytes, std::bit_cast<std::uint32_t>(value.layer), 4);
  render_wire::Write(bytes, std::bit_cast<std::uint32_t>(value.order), 4);
  bytes.push_back(std::byte(value.sort_y));
  return bytes;
}
[[nodiscard]] inline std::optional<GameSortingGroup>
ReadGameSortingGroup(std::uint64_t type, std::string_view name, std::span<const std::byte> bytes) {
  if (type != kGameSortingGroupType || name != kGameSortingGroupName || bytes.size() != 10 ||
      bytes[0] != std::byte{1} || std::to_integer<unsigned char>(bytes[9]) > 1)
    return {};
  return GameSortingGroup{
      std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(render_wire::Read(bytes, 1, 4))),
      std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(render_wire::Read(bytes, 5, 4))),
      bytes[9] != std::byte{0}};
}
} // namespace nexora::runtime
