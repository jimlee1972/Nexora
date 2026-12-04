# Authored clip events — selected Linux native reference accepted ✅

The [Animation contract](../../Engine/Animation/README.md#bounded-authored-clip-events) adds an owning,
Foundation-only event track. MotionMatching and its explicit character owner consume only the actual
accepted selected interval. Records are returned data; gameplay still owns dispatch and effects.

`animation.v2_m8_clip_event_track` compares4,096 intervals against independent exhaustive16-cycle
enumeration of unsorted/co-timed/zero-time authored keys. It verifies exclusive start/inclusive end,
nextafter boundaries, nonbinary/extreme-duration fused seam timestamps with exact output-cap
pre-counts, loop seams and stable tie order, nonloop endpoint/clamp refusal, canonical
input order, signed zero, invalid/duplicate/zero IDs and bad times/durations. Exact4,096-key/output
limits and one-less quotas distinguish full acceptance from transactional overflow rejection. Empty
million-cycle input returns bounded empty data; one-event many-cycle input preflights output bounds.
Outputs survive track replacement/destruction; rejected builds preserve prior data.

```text
CLIP_EVENT_TRACK intervals=4096 independent=1 boundaries=1 canonical=1 quotas=1 empty_cycles=1 owning=1 transactional=1
```

`animation.v2_m8_motion_matching_events` drives actual owned compressed poses and root curves through
first/next loop intervals, zero bootstrap, paused ticks and a forced sample-time switch. New target
.5-to-.75 emits only its .75 key, skipping old clip and target prefix events. Nonloop endpoints emit
once after clock clamp. Clone retains immutable event assets beyond original teardown; returned
vectors stay owning. Per-update quota, unbuilt/mismatched-duration/mismatched-loop assets and invalid
zero/over-limit config refuse without consuming generation/tick/clock. Same-tick smaller-interval
retry emits the full original prefix, then the following interval; optional absent tracks stay empty.

```text
MOTION_MATCHING_EVENTS selected_interval=1 loops=1 switch_seek=1 clamp=1 no_bootstrap=1 quotas=1 atomic=1 clone=1 owned=1
```

`runtime.v2_m8_motion_matching_events` uses the actual character owner and wall collision. Accepted
shortened movement still returns authored interval data. Three unavailable-query streaming holds
clear copied prior packets and preserve clock; resumed and seam intervals emit once. Reset/new
binding and zero bootstrap never manufacture skipped events. Actual overflowing motor rejection
rolls back event/pose/root/actor/tick state; same-tick retry equals an untouched independent owner.
Per-update event overflow also preserves actual actor/clock state. Duplicate calls refuse, and old
outputs remain owning after all later updates and owner destruction.

```text
MOTION_MATCHING_CHARACTER_EVENTS actual_collision=1 holds=1 resume=1 switch=1 motor_rollback=1 quota_rollback=1 same_tick=1 owned=1
```

All four regular cloud profiles retain the existing eight configured Animation graphs and now
require all eight actual Animation sources, Foundation-only linkage and stripping. The existing
12-graph MotionMatching owner and1,000-tick analytic replay requirements remain mandatory.

```text
ANIMATION_EVENT_PROFILES graphs=8 sources=8 foundation_only=1 stripping=1
```

Client91/headless43 per link mode (268 total) passed ✅ at exact source `19de090384630f9ede3444e9e77bc8394ea17592` in [manual Cloud Action 47396559981](https://github.com/jimlee1972/Nexora/actions/runs/47396559981), zero selected skips/
failures/errors. Both clients produced all three actual event markers; all four profiles produced
eight-source/eight-profile Animation proofs while retaining12-graph owner/1,000-tick replay checks.
Four downloaded ZIP digests matched GitHub metadata and source/recipe/JUnit/SDK/stripping identities
were independently checked. [PR915](https://github.com/jimlee1972/Nexora/pull/915) merged as `4d32e086d17ed2da6a9b5a6bfb42f7c1925ded8d`
with its identical tested tree. The [durable receipt](../Hardening/clip-events-native-acceptance-2026-12-04.json) retains four actual
successful jobs,12 selected input hashes and native proof/SDK identities. No local native test is claimed. Production state/
graph/event dispatch/schema/cook/catalogs, reverse events, GPU gameplay authority, devices/quality
and full MotionMatching/V2-M8 gates remain open.
