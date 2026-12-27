# Advanced Sprite and 2D integration delivery

Requested 2026-12-02. Beads epic `nexora-06x` covers all six requested areas, including full
rigid-body physics (the earlier deferral is superseded). This work is independent of concurrent
ED-WF-05/08/09 verification. TwoD 9/11, Editor 0/8 and physical M6/M7 verdicts retain their scope.

| Task | Implemented scope | Acceptance |
| --- | --- | --- |
| `nexora-06x.1` / `.5` | Nested SortingGroup ordering, independent scene component, persistence, Inspector, C/Zig entity/pool controls, clone/reload/unload | ✅ Implemented; Linux acceptance passed; manual CI tracked in PR #841 |
| `nexora-06x.2` | Source Sliced/Tiled geometry, nearest/linear per-slice sampling, partial tiles, persistence, Inspector, C/Zig | ✅ Implemented; Linux acceptance passed; manual CI tracked in PR #841 |
| `nexora-06x.3` | Independent mask writers/receivers, hierarchy scopes, exclusions, soft/hard alpha and transparent/HDR composition, persistence, Inspector, C/Zig pools | ✅ Implemented; Linux acceptance passed; manual CI tracked in PR #841 |
| `nexora-06x.4` | Typed parameters/triggers, prioritized transitions/exit conditions, events, state snapshots, automatic fixed ticks and live Clip dependencies for entities/pools | ✅ Implemented; Linux acceptance passed; manual CI tracked in PR #841 |
| `nexora-06x.6` | Main-project configured Play/Player Tilemap ownership, cook dependencies, Inspector, mutable C/Zig services, transforms/chunks/collision | ✅ Implemented; Linux acceptance passed; manual CI tracked in PR #841 |
| `nexora-06x.7` | Box2D rigid bodies, shapes/material/filter/sensor/CCD/sleep, forces, eight joint kinds, casts/events, scene/pool/Tilemap integration and guarded C/Zig | ✅ Implemented; Linux acceptance passed; manual CI tracked in PR #841 |

[Ownership, formats, limits and controls](../../Engine/TwoD/AdvancedIntegration.md) describe the
integrated contract. The [Physics2D contract](../../Engine/Physics2D/README.md) records backend
ownership and numerical reload limits. Each slice requires full Linux Development configure,
build and CTest, plus Shipping for linkage changes. Native acceptance names its actual device;
software Vulkan does not establish physical GPU performance, DX12 or Metal execution.

Historical accepted core evidence remains available for [SortingGroup extraction](../../Engine/TwoD/evidence/SortingGroups-Linux-2026-12-02/acceptance.md)
and [nearest Sprite drawing](../../Engine/TwoD/evidence/SpriteDrawing-Linux-2026-12-02/acceptance.md).
Those earlier scopes are superseded by this integration, and do not alone close the six features.
UI nine-slice is separate from Sprite Sliced/Tiled. Scissor rectangles are separate from alpha
masks. Sprite state transitions do not imply skeletal blending. Delivery validation remains pending
until actual applicable checks pass; no unrelated milestone is promoted.

[Linux acceptance and recovery receipts](../../Engine/TwoD/evidence/Advanced2D-Linux-2026-12-02/acceptance.md) cover all six implementations. [PR #841](https://github.com/jimlee1972/Nexora/pull/841) tracked the manual CI and acceptance evidence for that version. For later versions, record results against the tested commit SHA. Run compiled and native validation only through manually initiated Actions at the user’s request. Acceptance requires the applicable checks to pass.
