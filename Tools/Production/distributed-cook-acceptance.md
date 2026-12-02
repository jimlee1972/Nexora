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
