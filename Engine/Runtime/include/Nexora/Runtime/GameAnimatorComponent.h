#pragma once
#include "Nexora/Runtime/GameRenderComponents.h"
#include <algorithm>
namespace nexora::runtime {
inline constexpr std::uint64_t kGameAnimator2DType = 0x4544414e494d0001ULL;
inline constexpr std::string_view kGameAnimator2DName = "editor.sprite.animator";
struct GameAnimator2DView final {
  std::vector<AssetUuid> clips;
  std::span<const std::byte> graph;
};
// Runtime validates the bounded transport/dependency envelope. Optional TwoD validates graphs.
[[nodiscard]] inline std::optional<GameAnimator2DView>
ReadGameAnimator2D(std::uint64_t type, std::string_view name, std::span<const std::byte> bytes) {
  if (type != kGameAnimator2DType || name != kGameAnimator2DName || bytes.size() < 44 ||
      bytes.size() > 1024 * 1024 || render_wire::Read(bytes, 0, 4) != 0x4341324e ||
      render_wire::Read(bytes, 4, 4) != 1)
    return {};
  const auto count = render_wire::Read(bytes, 8, 4);
  if (!count || count > 256 || count * 16 > bytes.size() - 16)
    return {};
  const auto offset = static_cast<unsigned>(12 + count * 16);
  const auto size = render_wire::Read(bytes, offset, 4);
  if (size != bytes.size() - offset - 4 || size < 28)
    return {};
  GameAnimator2DView value;
  for (unsigned i = 0; i < count; ++i) {
    const AssetUuid id{render_wire::Read(bytes, 12 + i * 16, 8),
                       render_wire::Read(bytes, 20 + i * 16, 8)};
    if (id == AssetUuid{} || (!value.clips.empty() && !(value.clips.back().high < id.high ||
                                                        (value.clips.back().high == id.high &&
                                                         value.clips.back().low < id.low))))
      return {};
    value.clips.push_back(id);
  }
  value.graph = bytes.subspan(offset + 4);
  if (render_wire::Read(value.graph, 0, 4) != 0x4741324e ||
      render_wire::Read(value.graph, 4, 4) != 1)
    return {};
  return value;
}
[[nodiscard]] inline ByteBuffer EncodeGameAnimator2D(std::vector<AssetUuid> clips,
                                                     std::span<const std::byte> graph) {
  const auto less = [](AssetUuid a, AssetUuid b) {
    return a.high != b.high ? a.high < b.high : a.low < b.low;
  };
  std::ranges::sort(clips, less);
  clips.erase(std::unique(clips.begin(), clips.end()), clips.end());
  if (clips.empty() || clips.size() > 256 || graph.size() > 1024 * 1024 - 16 - clips.size() * 16)
    return {};
  ByteBuffer bytes;
  render_wire::Write(bytes, 0x4341324e, 4);
  render_wire::Write(bytes, 1, 4);
  render_wire::Write(bytes, clips.size(), 4);
  for (auto id : clips) {
    render_wire::Write(bytes, id.high, 8);
    render_wire::Write(bytes, id.low, 8);
  }
  render_wire::Write(bytes, graph.size(), 4);
  bytes.insert(bytes.end(), graph.begin(), graph.end());
  return ReadGameAnimator2D(kGameAnimator2DType, kGameAnimator2DName, bytes) ? bytes : ByteBuffer{};
}
} // namespace nexora::runtime
