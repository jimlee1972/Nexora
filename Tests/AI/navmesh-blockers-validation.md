# Conservative NavMesh blockers — selected Linux native acceptance ✅

The [AI contract](../../Engine/AI/README.md#conservative-dynamic-availability-overlay) adds an owning,
bounded closed-AABB catalog over the existing streamed geometry. Intersecting entire faces and
off-mesh endpoint chords become unavailable. No carving, new cook domain, physics integration or
gameplay movement is implied. The host supplies radius/clearance expansion and movement authority.

`ai.navmesh_blockers` uses analytic geometry and actual existing graph/worker/file owners:

- Triangle/AABB overlap versus bounding-box-only false positives, an interior box with no source
  vertex inside, closed point contact, a strict positive subnormal height gap, sloped-plane
  separation/contact, stacked floors and large positive/negative world coordinates.
- A 3×3 real surface detour, current-generation forged blocked nodes rejected by every consumer,
  policy-aware paths, canonical reordered no-op, caller input ownership, invalid atomic rollback,
  64/65 admission, clear and unload/new-revision persistence.
- Original nonmanifold edges and invalid off-mesh endpoints rejected even under a full mask;
  exact straight-chord overlap versus chord-AABB false positives; dormant links reactivate with
  authored/per-agent action costs and endpoint geometry unchanged.
- A gated actual Core worker snapshot collects as Stale after overlay update; a fresh worker
  returns an active-face detour. Actual directory load jobs complete before overlay publication,
  then collect against the current catalog; reloaded geometry remains blocked until explicit clear.

```text
NAVMESH_BLOCKERS sat3d=1 closed=1 detour=1 atomic=1 link_chords=1 stale_jobs=1 streamed_epochs=1
```

The existing client `runtime.v2_m7_navmesh_cell_streaming` additionally checks unbound refusal,
overlay before actual file loads, selected geometry readiness despite blocked transit, unchanged
frame metrics, actual query staleness, rollback and reopened paths. Overlay clear cannot bypass
immediate demand retirement while the last two tiles are still physically resident.

```text
NAVMESH_BLOCKERS_RUNTIME ready_geometry=1 stale_query=1 retirement_gate=1
```

The selected manual Linux matrix now requires 72 client/33 headless cases per link mode, 210
executions, retaining the prior 206 requirements. Both modes must execute the new AI marker and
both clients the Runtime marker; source/recipe/exact-name JSON+JUnit, zero skips/failures/errors,
actual retained SDK identities and client stripping remain mandatory.

Native acceptance passed ✅ at exact source `550d395465fcef05b973b1a729c6099d7075226c` in
[manual Cloud Action 47327603679](https://github.com/jimlee1972/Nexora/actions/runs/47327603679): 72 client/33 headless per link mode, 210 required executions,
zero skips/failures/errors. All four passed the actual AI overlay proof marker and both clients
the actual Runtime marker. Downloaded JSON/JUnit independently verified exact source/recipe/test
names, new and retained proof markers, actual Recast/header/library and ONNX/FFmpeg/ICU/font
identities, linked codec/ICU versions and both client optional-module stripping checks.
[PR891](https://github.com/jimlee1972/Nexora/pull/891) merged as `9198ea853d71a896d0ed09d220fa8d63874604d1` with the identical tested tree.
The [durable receipt](../Hardening/navmesh-blockers-native-acceptance-2026-12-04.json) retains four
actual successful jobs and verified artifact/evidence/SDK hashes. Native GPU/2D matrices were
unselected; their historical acceptance scope is unchanged. No local native configure,
build, CTest, inference or fixture generation is performed. Physical/non-Linux devices, production
dynamic carving/avoidance/rollout and full V2-M7 remain open.
