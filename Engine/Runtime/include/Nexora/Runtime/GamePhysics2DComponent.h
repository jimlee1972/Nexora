#pragma once
#include "Nexora/Runtime/GameRenderComponents.h"
namespace nexora::runtime {
inline constexpr std::uint64_t kGameBody2DType = 0x4544424f44590002ULL;
inline constexpr std::string_view kGameBody2DName = "editor.physics2d.body";
// Runtime transports the independent NXB2 v1 wire. Optional Physics2D performs complete typed
// geometry admission before scene publication or module entry; no backend dependency is added here.
[[nodiscard]] inline bool IsGameBody2DComponent(std::uint64_t type, std::string_view name,
                                                std::span<const std::byte> bytes) {
  return type == kGameBody2DType && name == kGameBody2DName && bytes.size() >= 60 &&
         bytes.size() <= 65536 && render_wire::Read(bytes, 0, 4) == 0x3242584e &&
         render_wire::Read(bytes, 4, 4) == 1;
}
} // namespace nexora::runtime
