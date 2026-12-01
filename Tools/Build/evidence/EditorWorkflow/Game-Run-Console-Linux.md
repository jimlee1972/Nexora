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

The new unit and three unchanged Console compatibility cases pass **4/4 in 0.13s** after the
shutdown review fix. Its actual Linux child regression covers a process already AwaitingOwner and
a process that exits after a Running pre-close snapshot. The real `BuildProcess::Shutdown()` marks
both completions Stale. The owner drains before shutdown, then admits only the same captured/current
project/run tail without rewriting this outcome. Ordinary Stale, detached, cross-project, mismatched
and already-stale pre-close observations remain ignored; the exact tail is consumed once with zero
raw-byte/Console-record loss. This regression also passes in the complete gate (**0.10s**).

A fresh real Console capture on the shutdown fix passes **114.13s**: two actual saved ScriptProject
Build & Run gestures, actual scopes/operations 1/1 and 2/2, first normal window close (exit 0 /
Exited), second rendered Stop Game (Cancelled), exact retained child/Console byte equality,
23 unchanged authored hashes, Editor exit zero, no Vulkan validation errors and no scope leftovers.
The inspected 1280×720 Editor shows `GameRunOutput` with **8 visible / 14 retained / 0 dropped**;
**2687 raw bytes** are consumed with zero missing raw bytes. No authored state, records or outcomes
are injected. [Machine-readable evidence](Game-Run-Console-Linux.json) retains current and historical
source hashes, real receipts and the review-fix regression contract.

![Actual published-game output after the shutdown fix](Game-Run-Console-Output-Linux.png)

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

The prior source at reviewed head `cab0ba50` passed all 571 tests in 6609.81s. Review then found a
valid P2 shutdown-tail race: Shutdown can resolve an AwaitingOwner completion with `Poll(0)` and
mark it Stale before ordinary ingestion. That prior 1,232-file checksum cohort remains immutable
history and does not qualify this changed implementation. This consumer/owner fix preserves the
producer/coordinator, outcomes and existing native stability fixtures. Qualification uses 33 newly
frozen source inputs. The complete Linux configure/build/unfiltered CTest gate passes **571/571 in 6757.17s**,
zero failures/skips and no per-case retries. The fresh full-gate native case repeats the actual two
saved SDK builds, normal close/Stop, exact Console byte comparison and 23 unchanged authored hashes.
Earlier failed readiness cohorts remain separate.

The fresh full-gate Game Run Console case passes **102.37s**. Unchanged native regressions also
pass: 33 SDK replacements / 7 rejections / 34 live observations (**1974.09s**), 70 reimport
publications with half-frame clock and corrupt/missing last-good preservation (**355.83s**),
and interleaved 5 replacements / 13 publications (**354.19s**). Actual search acknowledgements
include 73/16 queries and one real clear per applicable case. All four native source process
scopes preserve exit zero with no leftover descendants or cleanup survivors.

```bash
cmake --preset linux-development
cmake --build --preset linux-development
ctest --preset linux-development
```

Broader M3-06/ED-WF05/08, privacy/all-producer, historical native stability and physical-platform
acceptance remain separate. Existing parent milestones and other actors' claims are unchanged.
