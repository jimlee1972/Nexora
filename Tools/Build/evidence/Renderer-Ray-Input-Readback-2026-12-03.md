# Native ray input diagnostic evidence (2026-12-03)

✅ Original source `09febe5b38fa8130fe34e9ad7764ff1fd0af9e0d` failure and native log
inventories are verified by read-only [audit47150631218](https://github.com/jimlee1972/Nexora/actions/runs/47150631218).
The collector executes no native tests and preserves original [Build47127026154](https://github.com/jimlee1972/Nexora/actions/runs/47127026154)
**FAILURE**:21 successful jobs, one expected optional diagnostic skip, Windows and aggregate failed.
Exact source/job/hash/count and scope boundaries are retained in the [JSON record](Renderer-Ray-Input-Readback-2026-12-03.json).

| Original job | Complete registry | Result | Clean process scopes |
| --- | ---: | --- | ---: |
| Linux desktop144326575613 | 613 | 612 passed/one existing font skip | 10 |
| Linux Editor144326575598 | 301 | 301 passed/zero skips | 11 |
| Windows desktop144326575703 | 522 | 520 passed/one font skip/one failed | 0 Linux scopes |

Every reported Linux scope retains original0/exit0/leftovers0/survivors0. This does not qualify
the failed source for merge or certify archived native-state JSON/image inspection at this source.

The Windows failure is `renderer.ray_tracing_enhanced_barriers` #160 at0.49s, during the retained
old-scene rebuild oracle. TraceRays/8 triangles/ray0 expects distance2 (`0x40000000`) and observes
0.833333313 (`0x3f555555`). Adapter vendor5140/device140/software1/enhanced1 and opaque driver
2814751477629808 are original observations. The cause remains unclassified; earlier passing sources
and a software flag do not establish a driver defect or repair.

The new test-owned diagnostic implementation is **pending compiled/native validation**. Existing
CPU provenance and first GPU hit words remain authoritative. Only after a TraceRays mismatch does
the callback read one actual32-byte native input row among at most64 rays. It labels the result
`post-failure`; this is not proof of dispatch-time memory. Compute-only, canary/out-of-range and
incomplete provenance paths skip without reading unused buffers. A failed secondary diagnostic
cannot replace the original rejection. Matching comparisons perform no additional native reads.

`--input-readback-self-check` explicitly exercises the same reader on matching real native
workloads, comparing exact words including NaN inputs without injecting an oracle failure. An
unavailable code77 is not native acceptance. The manual native diagnostics workflow accepts
`native_suite=ray-input`: it requires the original four ray/feedback cases and both explicit
readback modes, plus positive actual native observation markers. Its default Editor seven cases,
original cooked-product case and two Windows cases remain unchanged. Local C++/CMake/native tests
are not executed; meaningful synthetic C++ guards are added for later manual Actions execution.

No production Renderer/RHI API, shader, submission, geometry, fence, lifetime, numeric tolerance or
original deadline changes. Shared-fence inspection remains an unproven candidate and is not patched
or claimed as this mismatch cause. Native/physical/clean-host/full Editor and ED-WF parent acceptance
remain open. A later final source still requires applicable successful manual CI/reviews before merge.
