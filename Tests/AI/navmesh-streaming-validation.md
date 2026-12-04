# Cooked triangle NavMesh streaming: validation status

✅ `ai.navmesh_streaming` and `ai.navigation_jobs` passed all four selected Linux profiles in
[manual Build 47156396622](https://github.com/jimlee1972/Nexora/actions/runs/47156396622) at
`fb26d3b811f4eb7d89092f08e8670796a27ada26`. Downloaded source/recipe summaries and exact JUnit
sets were independently checked without skipped/failed/error cases; see the
[88-case receipt](../Hardening/navmesh-cell-native-acceptance-2026-12-04.json).
This accepts the bounded cooked reference, not full V2-M7 or production NavMesh streaming.

The new AI/Core-only profile loads actual cooked triangle bytes from a trusted directory through
Core jobs, publishes a bounded resident triangle/portal graph transactionally on the caller and
converts existing scheduled paths into surface corridors. Existing Runtime point-graph tests are
not acceptance for this new mesh. See the [contract](../../Engine/AI/README.md#cooked-triangle-navmesh-streaming-reference).

Native `ai.navmesh_streaming` cases executed in the selected matrix:

- Canonical wire round trip; every truncated prefix; trailing/version/reserved/count rejection;
  invalid coordinates, slope, winding, repeated/invalid vertex indices and ID/vertex profile caps.
- Actual triangle geometry and common-edge portals, cross-tile corridor with sampled segment
  interiors, vertical snap cap, duplicate/nonmanifold atomic rejection, old-revision rejection,
  equal-count replacement generation, stale corridor denial, unload/reload, exact-seam gap isolation
  and explicit 32-tile quota without eviction.
- Complete reachable-region routing for same-tile islands via another region, and invalid bulk graph
  replacement preserving the previous graph and generation.
- Real temporary cooked files, bounded/cancellable reads, missing root/file and wrong tile revision,
  oversize rejection before allocation, eight-load admission, retry after stopped-pool failure,
  two submissions per monotonic tick and two terminal publications per Collect call.
- Sixty-four unconsumed terminal results stop admission; draining reopens it without losing work.
- Worker exceptions isolated as Failed; explicit cancellation after decode but before collection
  wins; a nonblocking gated source/unload denies late resurrection; coalesced requests publish only
  the latest; destruction while a worker owns a read does not retain the streamer.
- Existing scheduler's owned snapshot is held behind a real worker gate, a same-size tile replacement
  advances generation, and completion is suppressed as Stale. A new query then resolves against the
  current mesh. Gates use bounded futures and RAII release rather than timing-based sleeps.

Original implementation static checks:

- `clang-format --dry-run --Werror` for the five changed/new C++ files.
- `git diff --check`, complete tracked/addition diff inspection and changed-document local links.
- Root README unchanged; AI → Core closure unchanged; no new workflow triggers or dependencies.

The target links only Nexora::AI and runs actual file/worker/geometry operations without an
optional-backend skip. General cross-platform regression is separate from this selected Linux
receipt. Native runs continue to require explicitly requested manual Actions; no local
configure/build/CTest was run. The higher-level optional
[Runtime cell owner](../Runtime/navmesh-cell-streaming-validation.md) adds bounded residency/pin
admission without introducing a Runtime dependency into AI.

Production limitations remain explicit: this is a bounded pre-cooked triangle reference, not Recast
cooking/Detour integration, arbitrary overlap validation, complete production partition integration,
dynamic-obstacle carving, production off-mesh authoring/action integration, signed asset delivery, a hard wall-clock
budget or physical-device/fleet acceptance. Triangle centres model graph cost; paths need not be
geometrically shortest. Absolute coordinates and exact seams require a trusted consistent cooker.

The explicit [surface-preserving funnel](navmesh-funnel-validation.md) adds corridor smoothing
without changing the original midpoint API. ✅ Its new analytic cases passed all four selected Linux
profiles and the Runtime consumer passed both clients. The historical88-case receipt retains its
original source/recipe; the new178-case receipt is linked from funnel validation.


The separate [typed off-mesh route](navmesh-offmesh-validation.md) composes the resident triangle
streamer, bounded link catalog and existing query snapshots. ✅ Its graph/action/snapshot cases passed
all four selected Linux profiles; both clients passed actual Runtime file/residency handoffs.
Historical streaming receipts retain their own source and acceptance scope.
