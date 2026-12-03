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

The test-owned diagnostic is implemented; final integrated-source full CI remains pending. Existing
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
are not executed locally; compiled synthetic C++ guards run only in manual Actions.

✅ Focused manual [run47158565788](https://github.com/jimlee1972/Nexora/actions/runs/47158565788)
compiles source `4ece7e1143c228dfba1b875622eac0a30d494061` and passes all six selected cases,
zero skips/failures,2.53s. Original ray modes pass0.74/0.49s; new readback modes pass0.50/0.51s;
feedback cases pass0.20/0.06s with native feedback capability disabled, not physical feedback acceptance.
Both input modes actually observe30 matching native rows each, indices0/6/8/63,32 bytes each,
including NaN `0x7fc00000`, non-unit direction and final offset2016. Software adapter5140/140 is
observed; no physical-GPU claim. CPU-only guards also pass in compiled ray cases. No oracle failure
is injected or reproduced, so actual post-failure native collection remains unobserved. The two
Editor jobs are intentionally skipped only for this explicit ray scope. Artifact15752871537,
12,266 bytes, digest `d0fcd21d32b88295fd851d9b583d00201b13aefea6a79a0afd8a290e7ca315ef`
and the decoded job-log snapshot hash are bound in JSON; archive-byte inspection is not inferred.

✅ Full manual [Build47159508141](https://github.com/jimlee1972/Nexora/actions/runs/47159508141)
at source `2ab2ab0494b6abd987d6f75b75753521279aff47` succeeds:23 jobs passed and one expected
optional diagnostic job skipped. Read-only [audit47183756548](https://github.com/jimlee1972/Nexora/actions/runs/47183756548)
passes23 parser guards and verifies the original complete inventories without rerunning native tests:

| Original source2ab2 job | Complete registry | Result | Clean process scopes |
| --- | ---: | --- | ---: |
| Linux desktop144443712904 | 613 | 612 passed/one font skip | 10 |
| Linux Editor144443712626 | 301 | 301 passed/zero skips | 11 |
| Windows144443712790 | 524 | 523 passed/one font skip | 0 Linux scopes |
| macOS144443713065 | 493 | 492 passed/one font skip | 0 Linux scopes |

All Linux original/leftovers/survivors/exit values are zero. Both original Windows ray cases and
both actual input probes pass, with30 matching native rows per probe. All four cloud profiles
pass86 required cases/zero skips at the old recipe; ASan/TSan and three mimalloc jobs pass.
These observations are bound only to2ab2 and prior mainf91c. The later mainbd69 integrates
PR855/857 Runtime navigation and a new88-case cloud recipe. Its combined diagnostic source still
requires fresh applicable manual CI/reviews before merge; old-source passes do not certify it.
No post-failure native reproduction, root-cause repair, archived-image inspection or physical
acceptance is inferred from either successful cohort. Exact job/source/hash data is retained in JSON.

✅ The later integrated sourcee01 passes full manual
[Build47185374084](https://github.com/jimlee1972/Nexora/actions/runs/47185374084):23 successful jobs,
one expected optional skip. [Read-only audit47205324628](https://github.com/jimlee1972/Nexora/actions/runs/47205324628)
verifies Linux614=613 passed/font skip, Editor301/301, Windows525=524 passed/font skip and10/11
clean Linux scopes. macOS494=493 passed/font skip, all four new cloud profiles88/zero skips,
ASan/TSan and three mimalloc jobs pass. Original ray cases and both actual input probes pass;
each probe reports30 matching native rows. Original post-failure native collection remains
unreproduced and the old mismatch cause remains unclassified.

Own [PR856](https://github.com/jimlee1972/Nexora/pull/856) is squash-merged as
`dc80d30f770545738bde10791cd0dbf449075033` after25 final-head checks, fresh main/head/rule/review
and thread guards. Delivered tree96d848b3 equals qualifiede01. Only the finite diagnostic child
is complete; parent cause, image/native2x/physical and full Editor gates remain open. Later reader
integration requires its own applicable current-source CI and inspections.

No production Renderer/RHI API, shader, submission, geometry, fence, lifetime, numeric tolerance or
original deadline changes. Shared-fence inspection remains an unproven candidate and is not patched
or claimed as this mismatch cause. Native/physical/clean-host/full Editor and ED-WF parent acceptance
remain open. A later final source still requires applicable successful manual CI/reviews before merge.
