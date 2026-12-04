#pragma once
#include "Nexora/AI/NavMeshStreaming.h"

namespace nexora::ai::detail {
// Validated finite input only. Conservative closed SAT test: uncertain projected separation
// remains overlap. Degenerate (a,b,b) also tests a straight off-mesh chord.
bool NavMeshBlockerIntersects(const NavMeshBlocker &box, Vec3 a, Vec3 b, Vec3 c) noexcept;
} // namespace nexora::ai::detail
