# Advanced Sprite delivery

Requested 2026-12-02. Beads epic `nexora-06x` is the durable task source. This work is
independent of the concurrently validated ED-WF-05/08/09 workflow. Existing TwoD 9/11,
Editor 0/8, M6/M7 and physical-host verdicts do not change.

| Task | Delivery and acceptance | Status |
| --- | --- | --- |
| `nexora-06x.1` | Explicit nested SortingGroup extraction, bounded graph validation before callbacks, stable cross-Atlas transparency and group Y anchors; CPU, GPU packet and native pixel evidence | Linux extraction gates passed; delivery PR pending |
| `nexora-06x.5` | SortingGroup scene/pool attachment, persisted authoring and independently negotiated C/Zig capabilities in the actual Editor/Player | Open; extraction alone does not complete this feature |
| `nexora-06x.2` | Actual Sprite nine-slice and tiled rendering from source Border/PPU, target dimensions, partial tiles and bounded expansion; Pivot/flip/negative-scale/repack/emission and native pixels | C++ core Linux gates passed; filtered tiling/gameplay/authoring open |
| `nexora-06x.3` | Sprite masks/receivers with explicit ranges, nested/overlapping transparent composition and consistent three-backend/HUD/HD2D state | Open |
| `nexora-06x.4` | Bounded deterministic animation parameters/triggers, prioritized transitions, exit conditions, event semantics and versioned state; real source Clip/pool/gameplay integration | Open |

Each slice requires the Linux Development configure/build/full CTest gate. Public/linkage
changes additionally validate Shipping. Native evidence must name its actual backend and device;
Linux software Vulkan does not establish Windows/DX12/Metal or physical performance acceptance.
Record failures and prerequisite skips, preserve legacy API/wire compatibility and last-good
states, and update English/Traditional Chinese documents together. Routine CI remains manual.

The initial [SortingGroup contract](../../Engine/TwoD/SortingGroups.md) adds frame-local C++
extraction without touching ED-WF ownership, gameplay tables or persisted schemas. Its success
does not accept the full SortingGroup integration or the remaining advanced Sprite features.
UI 9-slice and Tilemap are existing separate capabilities and do not accept Sprite sliced/tiled
rendering. A rectangular scissor is not alpha Sprite masking. Animation state transitions must
not be described as skeletal blending.

Linux acceptance: [296/296, Shipping and native evidence](../../Engine/TwoD/evidence/SortingGroups-Linux-2026-12-02/acceptance.md).

The independently scoped `nexora-06x.2.1` implements [frame-local source drawing](../../Engine/TwoD/SpriteDrawing.md).
Nearest Tiled is explicit; filtered tiling is rejected pending its native sampling work.
Core validation does not close parent `.2` or accept C/Zig/Editor/persistence adoption.

✅ C++ core subtask `nexora-06x.2.1`: [297/297, Shipping and native pixel evidence](../../Engine/TwoD/evidence/SpriteDrawing-Linux-2026-12-02/acceptance.md). The parent sliced/tiled feature remains open; delivery PR/CI is pending.
