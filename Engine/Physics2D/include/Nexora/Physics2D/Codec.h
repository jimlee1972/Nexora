#pragma once
#include "Nexora/Physics2D/World.h"
#include <cstddef>
namespace nexora::physics2d {
// Portable NXB2 v1 component wire; independent of native Box2D layouts and gameplay strides.
[[nodiscard]] NEXORA_PHYSICS2D_API std::vector<std::byte> EncodeBody(const BodyDef &);
[[nodiscard]] NEXORA_PHYSICS2D_API std::optional<BodyDef> DecodeBody(std::span<const std::byte>);
} // namespace nexora::physics2d
