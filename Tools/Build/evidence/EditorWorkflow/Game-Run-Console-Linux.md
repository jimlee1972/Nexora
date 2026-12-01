# ✅ Published Game Run output — Linux qualification

Task `nexora-gu7.14.4` starts from merged `f581412d` (PR #814). The complete Linux inventory
now registers **571 tests**. This scope adds only a private current-owner consumer of existing
`GameRunCoordinator` / `BuildProcessSnapshot` output; producer/process/coordinator, old Build Console,
old native stability harnesses, public ABI, module graph and linkage remain unchanged.

`GameRunOutput` carries Info records with captured project generation and actual process scope/
operation. Existing `Game Run` terminal messages remain separate. Each poll consumes at most
16 KiB raw bytes, each escaped record at most 16 KiB; terminal and shutdown drains consume at most
the producer's 256 KiB retained tail. All records own ASCII-escaped bytes. The consumer retains
numeric context/cursors/counters only and projects no command, environment or unused metadata.
Exact missed raw bytes are distinct from Console record drops; partial/cumulative/repeated/stale/
foreign/unsafe snapshots and operation replacement have independent unit coverage.

The new unit and three unchanged Console compatibility cases pass **4/4 in 0.10s**. This is
preliminary coverage, not a replacement for actual native Build & Run or the full gate.

The corrected native CTest passes **101.85s**, and a separate actual Console capture passes
**121.60s**. Both send two real Build & Run gestures from saved SDK settings. The first game closes
through its real window (exit 0 / Exited); the second stops through the rendered Stop Game control
(Cancelled). Positive actual scopes/operations are 1/1 and 2/2. Decoded Console records exactly equal
each actual retained child byte stream, including the normal-close final report/Stop/Destroy tail.
All 23 authored hashes stay unchanged, Play stays stopped, the Editor closes normally and no Vulkan
validation error is observed. Native normal-close reports confirm presented frames, scene/sprite
draws, loaded gameplay with updates, two visible sprites and a drained host.

The inspected 1280×720 Editor capture shows the ordinary Console filtered to `GameRunOutput`, with
**9 visible / 15 retained / 0 dropped** records and actual project/run provenance. Its consumer
accounts for **2685 raw bytes**, zero missing raw bytes and zero Console record drops. This is a real
rendered Editor; no records, authored state or process outcomes are injected.

![Actual published-game output in the Editor Console](Game-Run-Console-Output-Linux.png)

Three failed new-fixture readiness cohorts remain failed and checksum-retained:

| Cohort | Time | Observed failure | New-fixture correction |
| --- | --- | --- | --- |
| First | 122.81s | Waited for Windows-only `player_ready` on Linux; actual SDK game was already running | Observe actual Linux client pixels and normal-close report |
| Second | 45.92s | `X_GetImage` BadMatch: default 1280×720 read exceeded the real 960×640 Game client | Query actual client dimensions |
| Third | 115.38s | Second Game occluded the Editor; keyboard focus alone did not place pointer input on the Editor | Raise the real Editor window before focusing |

Original source/project/logs and process-scope receipts are retained for each failure. The first
and third leave no descendants; the second supervisor drains its three leftovers and preserves
failure, with zero survivors. Corrections affect only the new fixture. The same 120s combined
build/render and 360s whole-case limits remain; no existing native fixture, Player implementation,
process coordinator, outcome, or rendered assertion is changed. Source freezing covers 33 consumer,
producer and compatibility inputs. [Machine-readable evidence](Game-Run-Console-Linux.json)
retains the native receipts, failure summaries and exact source/image hashes.

The complete Linux configure/build/unfiltered CTest gate passes **571/571 in 6609.81s**,
zero failures/skips and no per-case retries. The fresh full-gate native case repeats the actual two
saved SDK builds, normal close/Stop, exact Console byte comparison and 23 unchanged authored hashes.
Earlier failed readiness cohorts remain separate.

The fresh Game Run Console case passes **162.08s**. Unchanged native regressions also pass:
33 SDK replacements / 7 rejections / 34 live observations (**1790.18s**), 70 reimport publications
with half-frame clock and corrupt/missing last-good preservation (**369.27s**), and interleaved
5 replacements / 13 publications (**331.55s**). Actual search acknowledgements include 73/16
queries and one real clear per applicable case. All four native source process scopes preserve
exit zero with no leftover descendants or cleanup survivors.

```bash
cmake --preset linux-development
cmake --build --preset linux-development
ctest --preset linux-development
```

Broader M3-06/ED-WF05/08, privacy/all-producer, historical native stability and physical-platform
acceptance remain separate. Existing parent milestones and other actors' claims are unchanged.
