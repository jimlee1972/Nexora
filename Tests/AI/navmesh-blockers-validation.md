# Conservative NavMesh blockers — native acceptance pending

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
actual retained SDK identities and client stripping remain mandatory. Native acceptance is pending
the current-source manual Action; static checks are not native proof. No local native configure,
build, CTest, inference or fixture generation is performed. Physical/non-Linux devices, production
dynamic carving/avoidance/rollout and full V2-M7 remain open.
