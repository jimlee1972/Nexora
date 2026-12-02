#pragma once
#include "Nexora/Runtime/GameRenderComponents.h"

namespace nexora::runtime {
inline constexpr std::uint64_t kGameTilemapType = 0x454454494c450001ULL;
inline constexpr std::string_view kGameTilemapName = "editor.tilemap";
// The component contains the existing ND2T v1 wire. Runtime validates its envelope and
// dependency identity; optional TwoD admission validates the grid/chunk payload before use.
[[nodiscard]] inline std::optional<AssetUuid>
ReadGameTilemapReference(std::uint64_t type, std::string_view name,
                         std::span<const std::byte> bytes) {
  if (type != kGameTilemapType || name != kGameTilemapName || bytes.size() < 56 ||
      bytes.size() > 1024 * 1024 || render_wire::Read(bytes, 0, 4) != 0x5432444e ||
      render_wire::Read(bytes, 4, 4) != 1)
    return {};
  const auto count = render_wire::Read(bytes, 48, 4);
  if (count > 100000 || count * 20 > bytes.size() - 56)
    return {};
  const auto unloaded = render_wire::Read(bytes, static_cast<unsigned>(52 + count * 20), 4);
  if (unloaded > 100000 || bytes.size() != 56 + count * 20 + unloaded * 8)
    return {};
  const AssetUuid atlas{render_wire::Read(bytes, 8, 8), render_wire::Read(bytes, 16, 8)};
  return atlas == AssetUuid{} ? std::nullopt : std::optional{atlas};
}
} // namespace nexora::runtime
