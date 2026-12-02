# Navigation Core job integration acceptance

Scope: the renderer-free AI query scheduler's explicit Core JobSystem adapter. This is not
production NavMesh streaming, GPU/device acceptance, or V2-M7 milestone acceptance.

## Contract

- `Dispatch` owns a topology snapshot per batch and shares it between worker jobs. Workers retain
  the optional immutable/thread-safe cost provider and their result storage, never the scheduler.
- The budget bounds both outstanding work and jobs started per monotonically increasing dispatch
  tick. Repeating dispatch/collect in one tick cannot replenish the budget. Queued requests retain
  existing priority/age ordering. A zero budget pauses dispatch while allowing cancellation cleanup.
- All scheduler operations remain caller-thread-only. `Collect` polls terminal job handles and
  publishes owned results without waiting. `DrainResults` transfers the published results.
- Cancellation and per-agent replacement suppress queued or running results. Running path searches
  are not forcibly interrupted. Cancellation precedes generation rejection, then worker failure.
  Stale, cancelled and failed results contain no path. A failed job does not fail other queries.
- Source worlds and schedulers may die before jobs finish; the pool remains caller-owned. The owner
  must complete pool work before unloading AI code. Use a new scheduler for a new world lifetime.
- Failed job submission retains the request for retry. Synchronous `Process` rejects outstanding
  async work. The scheduler is noncopyable; its C++ layout changed, so consumers must rebuild.
  No stable C ABI or module dependency direction changes.

## Test evidence

`ai.navigation_jobs` uses promises and bounded waits rather than timing sleeps. It checks dispatch
priority, queued and running cancellation, coalescing, topology mutation, stale results, failure
isolation, stopped-pool retry, zero budgets, repeated-tick and outstanding-work limits, tick rollback,
synchronous/async mixing rejection, per-world isolation, and scheduler/source lifetime independence.
A four-worker run completes 5,000 queries under a 32-query dispatch/outstanding budget, checking every
returned path and the final completion count.

Validation on 2026-12-02:

| Command | Result |
| --- | --- |
| `cmake --preset linux-development` | PASS |
| `cmake --build --preset linux-development` | PASS |
| `ctest --preset linux-development` (`CTEST_PARALLEL_LEVEL=4`) | PASS: 288 registered, 270 passed, 18 skipped, 0 failed |
| `cmake --preset linux-shipping` | PASS |
| `cmake --build --preset linux-shipping` | PASS, including the monolithic AI library |
| `clang-format --dry-run --Werror` on touched C++ files | PASS |
| `git diff --check` and changed Markdown link resolution | PASS |

The implementation and tests also passed an independent GCC 14.2 build with C++20 and
`-Wall -Wextra -Wpedantic -Werror`. Skips cover native Vulkan/display checks unavailable in this
environment and the optional font-bake tool; they do not certify hardware or font-tool acceptance.
The first full test run exposed missing Clang and an unwritable default log directory. After the
task-local environment fixes below, the complete suite was rerun successfully without test changes.

## Environment

Linux Cloud, GCC 14.2, Clang 19.1.7, CMake 4.5.1, Ninja 1.13.2, clang-format 23.1.5. CMake/Ninja/clang-format are
installed in a task-local Python environment. Debian X11 development headers and the Vulkan loader
and Clang are extracted into a task-local sysroot because the base environment lacks them. The preset build
uses `CMAKE_INCLUDE_PATH`, `CMAKE_LIBRARY_PATH` and `LD_LIBRARY_PATH` pointing to that sysroot.
`XDG_STATE_HOME` points to a writable task directory for diagnostic logs; the default user home is
read-only in this Cloud sandbox.
No tracked presets, system configuration, or CI behavior is changed.

Windows, macOS, Android, iOS and physical-device validation have not run.
