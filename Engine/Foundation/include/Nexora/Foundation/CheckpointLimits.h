#pragma once
#include <cstddef>

namespace nexora::foundation {
// Independent caps for the native World (including migration data) and the
// optional Sprite block. Nested records also fit in their enclosing section.
inline constexpr std::size_t kCheckpointSectionBytes = 64u << 20;
} // namespace nexora::foundation
