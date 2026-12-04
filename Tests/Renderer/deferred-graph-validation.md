# Owned deferred RenderGraph completion — selected cloud reference accepted ✅

The explicit ExecuteDeferred API returns a move-only owner for the final submitted cohort and all
graph-created textures. Ordinary Execute remains synchronous. The portable model records through
the real Validation backend while delaying reported completion; it does not claim GPU execution.

The model forces four callbacks to overlap, verifies compiled submission order, and waits exactly
once for a predecessor cohort before dependent callbacks. Graph destruction leaves eight images
owned and four final commands pending; early Collect does not wait or destroy. Move construction,
move assignment with two pending prefixes, nonblocking status completion, failed explicit wait/
collection retry, successful destructor drain and failed-drain quarantine verify exact lifetimes.
Injected graph-ordered callback, pre-accept and post-accept errors join callbacks and preserve safe
accepted command/transient cleanup. Cancellation before recording, between cohorts and after final
acceptance keeps the established no-unsubmitted-work/finish-accepted-cohort policy. Default/invalid/
unsupported/empty paths distinguish admission from silent fallback.65 actual recording workers
exercise a64-command cohort followed by a singleton, without exceeding native ownership capacity.

```text
GRAPH_OWNED_MODEL cohorts=1 prefix_wait=1 pending_owner=1 graph_teardown=1 collect=1 move=1 retry=1 destructor=1 quarantine=1 errors=1 cancellation=1 default_sync=1 cap64=1
```

The native graphics case runs ordinary serial, owned serial and owned parallel graphs on actual
Vulkan/lavapipe or DX12/WARP. Each graph records24 lists,48 actual triangle draws in two scopes
per list,12 imported outputs and24 graph-owned images. A second write wave validates real
texture dependencies. Abandoned native probes verify every transient remains valid after graph
teardown; Wait/Collect retire commands and invalidate all24 images. Every imported pixel in both
owned modes matches the nonempty synchronous reference (24,576 compared bytes). It checks default
synchronous waits versus zero synchronous Submit wait requests in both owning modes; it does not
claim uploads/readbacks/destructors never wait or that a fast software GPU must still be pending.

```text
GRAPH_OWNED_NATIVE lists=72 draws=144 compared_bytes=24576 owned_serial=1 owned_parallel=1 actual_pixels=1 graph_teardown=1 transient_release=1 no_submit_wait=1 default_sync=1
```

A separate actual owned GPU-Driven graph executes Compute, same-state WAW recompute and Indirect
Draw. The existing independent CPU oracle verifies frustum/distance/LOD/Hi-Z culling, compaction,
classification, instances and indirect arguments. Eight buffer barriers/five logical handoffs,
two dispatches, one indirect draw, no production readback and three collected owning submissions
are required. This uses the existing single native queue; logical handoffs do not prove native
queue-family separation. Existing default parallel recording and graph-buffer tests stay mandatory.

```text
GRAPH_OWNED_GPU_DRIVEN passes=3 dispatches=2 indirect=1 cpu_oracle=1 raw_waw=1 logical_handoff=1 no_production_readback=1 no_submit_wait=1
```

The manual matrix selects client95/headless43 per link mode (276 regular),24 cases per four actual
Vulkan/DX12 profiles (96), and10 per two macOS C++/ObjC++/actual offline Metal profiles (20):392 total.
All required source/recipe/JUnit/SDK/shader/native/model identities remain strict, with no selected
skip allowed. Prior skinning/pose/synchronized native output guards and RHI64-list proof remain
mandatory. All392 selected executions passed ✅ at `0669544afd255446d17c23c421ece26cce7dc4df` in
[manual Cloud Action 47415352226](https://github.com/jimlee1972/Nexora/actions/runs/47415352226), zero selected skips/failures/errors. Ten downloaded ZIP digests
matched GitHub metadata and independently verified exact source/recipe/JUnit/SDK/shader/native/model
identities. [PR919](https://github.com/jimlee1972/Nexora/pull/919) merged as `7d7f78f55da52ea83b7b216ac16318140078db94` with its identical
tested tree. The [durable receipt](../Hardening/deferred-rendergraph-native-acceptance-2026-12-04.json) retains ten successful jobs and17
selected input hashes. No local configure/build/CTest is claimed. Physical,
Metal-device, performance, full parallel/multi-native-queue/aliasing and full graphics gates stay open.
