# Leased raw-cook worker reference acceptance

This document records the initial raw-cook slice at commit3b13386f. Later CPU HLOD and Slang
extensions have [separate evidence](production-executors-acceptance.md).

Cloud Linux, 2026-12-02. This scope connects the existing raw importer to real independent worker
processes through the authenticated Shared DDC service. It does not certify shader/HLOD executors,
fleet deployment, external HTTPS hosting/SLOs, multi-tenant authorization or complete V2-M10.

`build.distributed_cook_workers` and the final direct invocation establish:

- Two independently spawned CLI workers lease and execute different cook jobs through the actual
  `NexoraTool.py _worker` subprocess. Outputs match the existing importer contract and hashes.
- Concurrent identical submissions deduplicate; sixteen concurrent lease requests admit one live
  attempt. Repeat successful completion is idempotent, while changed results cannot overwrite it.
- A genuinely crashed lease-holder process is retried after lease expiry. Three actual importer
  crashes exhaust the configured attempt budget and produce a terminal failure.
- A real coordinator process restart preserves completed work and artifacts, expires its active
  leases and rejects results from the previous lifetime. An exclusive OS lock rejects a second
  coordinator using the same root.
- Manual-clock boundaries reject completion after expiry even before another worker requests a
  lease. Old attempts cannot publish after reassignment or cancellation. Eight concurrent
  cancel/complete races each produce either one committed artifact with complete state or a
  cancelled job without an artifact.
- Storage quota rejection leaves the job running with no result artifact. Existing-key collisions
  preserve both the original artifact and the uncompleted job. Registry saturation rejects admission.
- Unsupported executors, inconsistent derivation IDs, arbitrary command fields, absent/oversized
  snapshots, malformed/duplicate JSON, bad authentication, chunked framing and oversized requests
  reject explicitly. Returned digests and input snapshots are verified before use/publication.

Completion and immutable artifact insertion use one SQLite transaction after lease validation.
No network executor runs while holding the write transaction. Workers are trusted producers in a
single authenticated build namespace; hashes protect bytes and do not prove output semantics.
The default executor is deliberately limited to `(cook, raw, 1)` and one input of at most 1 MiB.
The original local import/cook commandlets continue working without the coordinator.

| Commands | Result |
| --- | --- |
| `cmake --preset linux-development` | PASS |
| `cmake --build --preset linux-development` | PASS |
| `CTEST_PARALLEL_LEVEL=4 ctest --preset linux-development` | PASS: 289 registered, 271 passed, 18 environment skips, zero failures |
| `python3 Tools/Production/TestDistributedBuild.py` | PASS, including final strict-expiry, storage-collision and real importer-crash cases |
| `python3 Tools/Production/TestSharedDdc.py` | PASS |
| `python3 Tools/Production/TestNexoraTool.py` | PASS |
| Python byte compilation for all touched production/test scripts | PASS |
| Changed Markdown links and `git diff --check` | PASS |

The full gate is based on main33aeba3f plus the existing Shared DDC implementation in PR827. Its
18 skips concern native display/Vulkan checks and the optional font-bake tool. Neither production
tool service test skips cases. Linux Cloud uses Python3.12.14, GCC14.2, CMake4.5.1 and task-local
Clang/X11/Vulkan plus writable XDG_STATE_HOME. No native linkage, new external dependencies,
tracked preset overrides or workflow triggers change. Windows/macOS file-lock and worker execution
still require hosted CI; this Linux evidence does not claim they ran. Terminal-record retention
administration and actual shader/HLOD tool adapters remain open.

## Preserved Windows failure and diagnostic retention (2026-12-04)

Source `85fa76a44435d2609f4f6b721c40c58d6aa7de30`, original manual
[Build47254790752](https://github.com/jimlee1972/Nexora/actions/runs/47254790752), attempt1,
Windows mimalloc job144779441705:313 registered=304 passed+8 skipped+1 failed, zero not-run.
`build.distributed_cook_workers` fails after20.79 s at the original independent-worker exit
assertion (then line176), with Python3.15.2. The old driver did not emit its captured actual exit
or stdout/stderr, and cleanup removed the fixture. Cause remains **unclassified** (`nexora-6a5`);
there is no evidence to attribute it to the allocator, Python, lease expiry or executor. Tools/Production
was byte-identical to fully passing source3ab3. Decoded retained job-log SHA-256:
`49957c6d6193f5a6c73b54270409aa0708914b48f0dcc6599756797602f1fd78`
(240,181 persisted UTF-8 bytes; this hashes decoded text, not GitHub's transport bytes).

This source is **not qualified for merge**, regardless of other passing jobs. The original run,
inputs/oracles/deadlines and failure remain intact; no original native rerun/cancellation is used.
The new test-only [retention contract](README.md#leased-raw-cook-workers) adds bounded redacted
postmortems and an independent wrong-credential control. Local11 pure mock/SQLite guards pass.
Actual hosted Windows control acceptance is recorded below; final-source full CI and PR858 delivery
remain pending.
A later pass proves only its own source/conditions and does not classify this original failure,
close separate readiness issue `nexora-y99`, or close any full Editor/V2 milestone.

Initial diagnostic source `2b8ab9344108036fd9f84c182bdbc9301c19e853`, manual
[run47261900248](https://github.com/jimlee1972/Nexora/actions/runs/47261900248), attempt1,
job144803119616: the original positive worker fixture passes and actual wrong-token control
observes401/exit1, preserves the original assertion, and verifies two retained JSON files after
fixture deletion. The run nevertheless **fails**: the new pure guard's own SQLite writer context
commits without closing its handle, producing Windows `PermissionError` during temporary-directory
cleanup. This is a classified defect in the added mock fixture, not evidence about the older85fa
worker failure. The fixture now uses `closing` around its transaction and explicitly unlinks the
database after snapshot checks. At this failed source, corrected-source hosted acceptance remained
pending; the initial failed diagnostic attempt is retained without rerun/cancellation.

✅ Corrected diagnostic source `888159ca9b76778e8199809ab5c8b18311fc743a`, manual
[run47262131760](https://github.com/jimlee1972/Nexora/actions/runs/47262131760), attempt1,
job144803887656: original positive worker fixture,11 pure guards and independent real wrong-token
retention control all pass on Windows/Python3.15.2. Four unrelated native suites are intentionally
not selected. The control observes401/exit1 and the unchanged exit assertion, then reads/hashes
both525-byte fixture and679-byte worker reports **after** temporary-directory removal. All bounded
content/source/run/redaction assertions pass in the hosted runner. Uploaded ZIP15807970294 is
1,187 bytes, SHA-256 `53940582f6fb0a6410856de35c38812343e2dc441ebf80374417e4483ea8707c`,
matching the upload log and actual artifact metadata. This computer inspected the decoded log and
metadata; it did not download the ZIP. [Machine-readable source-bound proof](distributed-worker-failure-evidence.json)
records both JSON hashes and the initial failed diagnostic attempt. This validates diagnostic
retention only; final integrated-source full CI/delivery and the older85fa failure's cause remain open.
