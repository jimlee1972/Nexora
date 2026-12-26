# Continuous headless integration evidence

This Linux-only reference exercises the already-merged AI/Core/Network closure with no Runtime,
Renderer, RHI, Window, Editor, 2D or Showcase target. It adds no new module or dependency. It is
now covered by a passing short native integration smoke in the four selected Linux profiles on
main `6401bd55`; see [actual evidence](../../Tests/Hardening/cloud-native-acceptance-2026-12-03.md).
The standalone 60-second and 24h profiles have not run. The [original harness notes](../../Tests/Hardening/headless-soak-validation.md)
record the earlier preparation state. V2-M12 and the five complete reference projects remain unaccepted.

## Actual workload

`NexoraHeadlessSoak` keeps one process, one four-worker Core pool, a persistent 128-node/two-region
navigation world, an eight-query scheduler and persistent entity maps. Every cycle submits eight
queries, cancels one before dispatch and one before collection, and retires all eight results.
Every 16 cycles a resident region and its 64 nodes are unloaded/reloaded after snapshot dispatch;
the six remaining results must be Stale instead of publishing old paths. Otherwise six complete
128-node paths must reference the current generation. This exercises owned graph snapshots;
this harness retains its existing point graph. Cooked tile/Runtime-cell admission has separate
[native acceptance](../../Tests/Runtime/navmesh-cell-streaming-validation.md).

Each cycle also allocates 32 authoritative/client mappings, sends an actual reliable DTLS request
between two nonblocking native UDP sockets, validates one exact response and retires all mappings.
Every 32 cycles the mapping session resets and then the socket/DTLS/Connection pair is recreated.
Server generations must reject old IDs. Keys are generated at runtime and never enter evidence,
argv or files. The two peers live in the same process; the prerequisite native DTLS process test
separately checks independent processes. No injected loss/replay or fake bandwidth is claimed here.

Cycle timing uses real steady time with a 50-ms target interval; operations have bounded completion
checks, and the parent enforces a 30-s progress deadline. There is no fast-forwarded 24h clock.
Core CPU/navigation and network events are actual measured scopes. A diagnostic aggregator resets
after 16 traces; actual RSS is correlated through its owning wire record and plugin attribution.
GPU time is unobserved, not device evidence. Linux /proc RSS, CLOCK_PROCESS_CPUTIME_ID, FD count and
thread count are sampled from this native process. Mapping and trace limits are checked in the
workload before publishing their counts. The final sample occurs after worker/socket drain.

## One process and two clocks

`RunHeadlessSoak.py` explicitly launches one supplied binary, checks clean immutable Git HEAD and
binary SHA256 before/after, and records its PID, kernel process-start ticks, boot ID and compiled
build-ID prefix. The parent independently checks initial identity against /proc and timestamps
every native checkpoint with its own monotonic clock. Native elapsed must equal native monotonic
minus the original start, observer time must follow it within two seconds, sequence/counters must
remain monotonic and sample gaps may never exceed 30 seconds. A restart, merged short traces,
missing terminal record, changed source/binary or truncated output cannot pass.

Both native and observer elapsed must reach the requested duration. The native process runs two
extra seconds to account for startup/output latency; evidence reports the actual elapsed time.
Only a `soak24h` request of exactly 86,400 seconds may return `continuous_24h=true`; smoke can never
be promoted by relabeling its final JSON. There is no resume or repeat-and-add-duration mode.

A run owns new metadata/JSONL/summary/stderr files under a unique run/attempt directory; it never
appends to or overwrites a previous run. Native lines cap at 16 KiB, trace at 32 MiB and stderr at
64 KiB. The supervisor kills/reaps failed or stalled children and preserves partial failed evidence.
Native DTLS unavailable may explicitly skip before any start record; broken configured DTLS fails.

After warmup `min(300s, requested/4)`, gates require RSS no more than baseline +64 MiB, FD count
no more than baseline +8 and threads no more than baseline +4. A bounded 2,048-checkpoint rolling
regression checks post-warmup RSS trend ≤1 MiB/hour once a window spans ten minutes. These are
observable envelopes for this exact workload, not a mathematical proof that every engine allocation
is leak-free. Counts/trends/identity remain in the summary for review. Allocation, OpenSSL caches,
measurement overhead and host pressure can cause a real gate failure that must be investigated;
do not enlarge thresholds merely to mark a run accepted.

`ValidateHeadlessSoak.py` independently streams stored JSONL through the same strict rules,
recomputes its digest and requires metadata/summary agreement. Synthetic tampering fixtures are
parser tests only and never written as native acceptance artifacts. Artifacts are not cryptographic
attestations against a malicious runner owner; the host, source, binary and artifact provenance must
be trusted. An incomplete evidence directory cannot be collected as passed.

## Explicit manual execution

The [Headless Integration and Continuous Soak Action](../../.github/workflows/headless-soak.yml)
has only `workflow_dispatch`; do not start it without an explicit user request under AGENTS.md.
The workflow prepares paths before configuring, requires OPENSSL, builds headless-only targets,
and runs nine no-skip prerequisite tests before launching the continuous process. Modular or
Monolithic can be selected. `smoke` runs 60 actual seconds on a hosted Linux runner and uploads its
four bounded files. CTest's `hardening.headless_integration_smoke` requests three seconds (plus the
two-second observation margin), with a separate synthetic `hardening.soak_evidence_contract` gate.
Neither short case certifies 24h.

`soak24h` requires an existing long-lived, dedicated self-hosted **cloud Linux x64** runner with
label `nexora-soak`, CMake/Ninja/compiler/OpenSSL/Python/Git prerequisites and a persistent
`NEXORA_SOAK_ROOT` environment variable. The root must already exist, be absolute/non-symlink,
owned by the runner account and mode 0700, outside temporary/workspace cleanup. The action creates
an owner-only `nexora-headless-soak/<run_id>a<attempt>` directory and runs one process under a
26-hour job timeout. It neither provisions/bills a VM nor installs self-hosted system packages.
The label/root must route follow-up collection to that same persistent host/storage.

GitHub [Actions limits](https://docs.github.com/en/actions/reference/limits) distinguish the six-hour
hosted-job limit from the longer self-hosted limit. The [workflow syntax documentation](https://docs.github.com/en/actions/reference/workflows-and-actions/workflow-syntax#jobsjob_idtimeout-minutes)
also notes that GITHUB_TOKEN expires after at most 24 hours. Therefore the long run relies on local
protected evidence, not a post-24h artifact upload/credential. A later explicitly manual `collect`
job uses fresh credentials, checks out the original 40-character `source_sha`, validates the original
`evidence_id`, and uploads only the four known evidence files. It never reruns, resumes or stitches
tests. Job/host cancellation before complete evidence fails; starting again requires a new attempt.

Runner availability is **not verified**: the read-only repository runner-list API returned HTTP 403
(`Resource not accessible by integration`). No runner configuration or paid resource was changed.
A repository administrator must provide/confirm the labeled persistent runner before a 24h request
can execute. Existing authorization for commits and pushes does not authorize starting builds or the soak.

This [combined candidate](CloudIntegration.md) contains pinned PR831–836 sources. The continuous
harness still exercises the AI/Core/Network workload above, while a separate actual NavMesh-to-DTLS-
diagnostics test joins the new source/collector APIs. Its long-run prerequisite Action now requires
nine no-skip tests including that cross-component case. Combined native acceptance and DDC/LiveOps/
text/media long-run profiles remain separate. Complete Runtime reference projects, GPU streaming,
mobile heat and deployment gates stay open even if the headless AI/DTLS profile eventually passes
for 24 hours.
