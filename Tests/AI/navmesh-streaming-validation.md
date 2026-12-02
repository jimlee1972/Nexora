# Cooked triangle NavMesh streaming: validation status

Implementation and static checks only. No configure/build/CTest, native fixture, filesystem source
execution or Action dispatch was run for this change. AGENTS.md requires an explicit user-requested
manual Build Action. Do not mark V2-M7 or production NavMesh streaming accepted from this document.

The new AI/Core-only profile loads actual cooked triangle bytes from a trusted directory through
Core jobs, publishes a bounded resident triangle/portal graph transactionally on the caller and
converts existing scheduled paths into surface corridors. Existing Runtime point-graph tests are
not acceptance for this new mesh. See the [contract](../../Engine/AI/README.md#cooked-triangle-navmesh-streaming-reference-manual-acceptance-pending).

Authored `ai.navmesh_streaming` cases, **not executed**:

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

Static checks performed:

- `clang-format --dry-run --Werror` for the five changed/new C++ files.
- `git diff --check`, complete tracked/addition diff inspection and changed-document local links.
- Root README unchanged; AI → Core closure unchanged; no new workflow triggers or dependencies.

Manual acceptance still required: compile and run `ai.navmesh_streaming`, `ai.navigation_jobs` and
`ai.v2_m7_navigation_crowd_policy` through the manually initiated current-source Build workflow,
plus applicable full regression/cross-platform checks. The new target links only Nexora::AI and
uses actual file/worker/geometry operations when run. There is no optional-backend skip masking
these new tests. No local build/CTest or Action dispatch is authorized by this evidence file.

Production limitations remain explicit: this is a bounded pre-cooked triangle reference, not Recast
cooking/Detour integration, arbitrary overlap validation, automatic partition demand/pinning,
dynamic-obstacle carving, off-mesh/funnel optimization, signed asset delivery, a hard wall-clock
budget or physical-device/fleet acceptance. Triangle centres model graph cost; paths need not be
geometrically shortest. Absolute coordinates and exact seams require a trusted consistent cooker.
