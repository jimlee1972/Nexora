# Selected Motion Matching root rotation validation

Native cloud validation passed ✅ at `0cb5e90c` in [manual Action 47683816580](https://github.com/jimlee1972/Nexora/actions/runs/47683816580): 1,604 required executions (1,200 regular + 374 focused + 30 Monolithic faults), 13 successful selected jobs, zero selected skips/failures/errors. Thirteen source-bound ZIPs, all new/retained exact proof maps, recipes, JUnit/registries/logs, SDK/compiler identities and 437 canonical hashes (91 selected-rotation inputs) were independently verified. See the [source-bound receipt](../../Tests/Hardening/matched-rotation-native-acceptance-2026-12-06.json). No local configure/build/CTest/codegen/native execution was used.

The optional existing MotionMatching/Runtime bridge gains default-OFF `extract_root_rotation`,
`UpdateOriented` metadata and `MotionMatchingCharacterRuntime::TickOriented`. Bind derives owned,
immutable RootRotationTracks from the same compressed poses and translation-defined durations.
Only the selected incoming interval contributes a clip-local right delta. Visual root rotation is
identity before transition/history/palette evaluation. Character gameplay consumes the delta once
into a finite unit host quaternion, independently of explicit translation yaw and actual collision.
No selected prefix, outgoing gameplay blend, zero/hold backlog or repeated nonloop endpoint applies.

Bind/Reset retain tick fences and require a ready zero-time bootstrap. Character Tick stages the
existing one playback clone, motor, actor, quaternion and owning optional/visible outputs before
publication. Refusal/allocation failure permits a same-tick retry. Holds ignore query, preserve
sample clocks/history and host quaternion bits, and clear outgoing root/event/search metadata.
The default config and old signatures retain visual-root behavior; cross-style calls refuse.
ObservedCharacterRuntime rejects the oriented config because it has no host-orientation input.

The public C++ config/frame and nested frame/owner layouts grow: rebuild all C++ consumers together.
The stable C ABI, NPS1/NXMF1 packets, source-stamp algorithms, Animation/math and module dependencies
are unchanged. Existing stamps already cover compressed root quaternion bytes; BindBaked still
requires matching sources. Root extraction adds existing 4,096-key/duration/cycle bounds only to
explicit oriented mode. Caller-authored query feature axes/layout/quality remain assertions.

## Accepted native evidence

- `runtime.v2_m8_matched_rotation`: 2,048 actual character/pure-runtime/motor-control replays with
  active interrupted transitions, full palettes, loops/clamps/endpoint-once, forced tag switches,
  no-prefix/zero/hold, real wall collision, independent clone/history/reset/rebind fences, owning
  output and authoring/baker/owner teardown, real source-matched loaded NXMF1 and legacy guards.
- `runtime.v2_m8_matched_rotation_limits`: counted exhaustive Bind/pure/character allocation
  interception, whole-state rollback and full-frame same-tick retry, query/unit/style/source guards,
  actual motor overflow, event quota, hold query bypass and 4,096 actual root keys. Actual DLL/dylib
  allocation interposition is not claimed; this case is selected in regular Linux link modes and
  the three existing Monolithic host profiles.
- `runtime.v2_m8_matched_rotation_process`: 1,024 producer inputs/11,264 observations checked by an
  independent Python scalar tag/cost search and raw little-endian NPS1 decoder. Rotation matrices,
  integer cycle products and fractional Rodrigues interpolation establish expected local-right
  motion without importing production quaternion products. Full child/root palettes, events,
  explicit-yaw/external-velocity actual motor positions and mirrored nonuniform World matrices
  are checked. The fixture explicitly publishes accepted actor/q through the existing World API;
  MotionMatching does not gain a transactional World publication method.

Manual `cloud-integration.yml` with existing `gpu_skinning=true` selects four regular Linux profiles
(395 client +205 headless per link mode: 1,200), six focused profiles (72 each Linux/Windows native
software,43 each macOS C++/offline Metal: 374) and three Monolithic fault profiles (10 each: 30).
Total: 1,604 required executions in 13 jobs. Previous required cases and exact proof maps remain.
All artifacts must match one immutable source, recipes, native registry/JUnit/logs and actual
compiler/SDK identities, with zero selected skips/failures/errors, before source acceptance/merge; these checks passed for this source.

No Metal device, physical quality/performance, GPU matching, observed oriented feature feedback,
transactional MotionMatching World publisher, production catalog/training or full V2-M8/GFX/parent
completion follows from this scoped CPU integration. Physical acceptance remains skipped by request.
