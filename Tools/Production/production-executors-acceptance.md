# CPU HLOD and Slang executor reference acceptance

Cloud Linux, 2026-12-02. This extends the raw-cook coordinator with real CPU merged geometry and
optional self-contained Slang compute SPIR-V. Full Runtime ingestion, mesh simplification/baking,
shader include/module/reflection pipelines, other stages/targets, heterogeneous platform parity,
fleet deployment and production HTTPS/SLOs remain open. V2-M10 is not accepted by this slice.

`build.hlod_mesh_workers` establishes:

- Actual independent CLI workers consume immutable mesh JSON, transform positions, apply normalized
  inverse-transpose normals under nonuniform scale, preserve outward winding under reflection,
  group material submeshes and emit complete merged geometry with bounds. Input reordering produces
  identical artifact bytes. Different materials retain separate draw groups.
- The local `NexoraTool.py hlod` command emits the same geometry without a service. Duplicate IDs,
  singular transforms, invalid/degenerate indices, zero/non-finite normals/positions, unsupported
  attributes, excessive integer components and mesh budgets reject.
- Legacy raw-only queues migrate their executor index; old clients still lease raw work only.
  Different executor fingerprints never consume a job attempt, and completed jobs deduplicate.
- Child stdout/stderr overflow and deadlines kill/reap execution. On Linux, killing an actual
  worker parent terminates its running child using a kernel parent-death signal installed by a
  fresh single-threaded launcher before exec.

`build.shader_compile_workers` establishes with the actual Slang2026.18 SDK:

- Two independent coordinator roots and CLI workers compile the same source with the configured
  compiler and produce identical SPIR-V bytes. This forces both workers to execute, avoiding a
  cache hit being mistaken for independent compilation.
- Artifact instructions have valid word counts/framing, a compute entry point, integer types,
  descriptor decorations and function code. Source/SDK/platform fingerprints select compatible
  workers before leasing. Missing compilers, mismatched fingerprints, invalid compute sources,
  imports/includes and job-supplied flags reject.
- Raw/HLOD children have 2 s limits; Slang has 10 s, bounded output pipes and fixed arguments. The
  SDK and executor deployment are trusted and immutable while active. This is not a hostile-input
  compiler sandbox or an OS memory quota.

The shader test explicitly skips without Slang; otherwise compiler errors fail. It optionally
runs `spirv-val` when available. The Cloud evidence here uses real compilation and instruction
checks; an external spirv-val and GPU execution were not available/run in this environment.
Production publication validates byte digests plus SPIR-V header size/alignment/magic, not full
SPIR-V semantic correctness. Host supervisors still own abrupt-child cleanup outside Linux.

Validation:

| Commands | Result |
| --- | --- |
| `cmake --preset linux-development` | PASS |
| `cmake --build --preset linux-development` | PASS |
| `CTEST_PARALLEL_LEVEL=4 ctest --preset linux-development` | PASS: 291 registered, 273 passed, 18 environment skips, zero failures |
| `python3 Tools/Production/TestProductionExecutors.py hlod` | PASS |
| `python3 Tools/Production/TestProductionExecutors.py shader` | PASS with real Slang2026.18, no shader skip |
| Existing distributed-cook, Shared DDC and production-tool direct suites | PASS |
| Python byte compilation, changed Markdown links and `git diff --check` | PASS |

Environment: Python3.12.14, GCC14.2, CMake4.5.1, Ninja1.13.2, task-local Clang/X11/Vulkan and writable
XDG_STATE_HOME. The official Linux x86_64 Slang2026.18 archive was extracted outside the repository
with tar data filtering; no SDK binaries, presets, workflow triggers or native linkage changes are
committed. The 18 skips are unrelated unavailable display/Vulkan checks and the optional font tool.
Windows/macOS executor/file-lock/parent-lifetime behavior requires its own applicable evidence.
