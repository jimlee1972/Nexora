# Remote diagnostics reference: validation status

Status: implementation and static checks only. No CMake configure/build, CTest, native executable,
DTLS exchange, process measurement or GitHub Action was run for this change. AGENTS.md requires an
explicit user-requested manual Action before compiled/native acceptance; V2-M11 remains open.
Existing native transport acceptance is not evidence for this new adapter.

The change adds a mandatory-DTLS, fixed-peer Network adapter over unchanged Core diagnostics v1,
bounded fragmentation/retention, authenticated device registration and endpoint directory, terminal
session replacement, and Linux process CPU/RSS/IO sampling. See the [contract](../../Engine/Network/README.md#remote-diagnostics-reference-transport-manual-acceptance-pending).
No new package, feature option, module dependency, build trigger or packaging path is introduced.
Only the existing Network library source list and headless-compatible tests are extended.

Authored checks, **not executed**:

| CTest name | Intended evidence |
| --- | --- |
| `network.remote_diagnostics_collector` | Core schema truncation/trailing/duplicate rejection, 16-trace eviction, 256-record and 256-KiB limits, independent erase, aggregate overflow rejection, plugin attribution, actual Linux CPU/RSS availability and monotonicity; non-Linux explicit unavailable |
| `network.remote_diagnostics_dtls` | Real ephemeral sockets with runtime-generated PSK, no pre-auth queue, wrong-key denial, device/metric identity, 8-KiB fragmented resources, actual encrypted datagram loss/retry, bounded producer pressure, unchanged host counters, fresh-session isolation, authenticated directory expiration, malformed and expired record isolation |
| `network.remote_diagnostics_process` | Reuses the existing bounded Python subprocess harness to launch independent producer/collector executables, exchange ephemeral ports and a runtime PSK over stdin, carry IO/cook/GPU-upload *trace labels*, actual available host counters and explicit RSS MetricSample through Core correlation, then acknowledge reception in both directions |

The malformed-peer matrix sends independently constructed envelopes after a real DTLS/Connection
admission: device mismatch, excessive total, skipped ID, nonzero initial offset, short nonfinal
fragment, unknown kind, unsupported version, missing continuation timeout, invalid host flags,
forged metric device and trailing Core bytes. Partial record arrival
is observed before advancing the timeout clock. Inputs never publish a partially decoded trace.
GPU-upload events in the process fixture are synthetic protocol records; they are not GPU measurements.

The collector case always runs; DTLS cases skip with code 77 only when the build selected no backend.
An available but broken provider fails rather than reporting success. Native cases retain 45-second
CTest deadlines. The process runner bounds child startup/execution, reaps children on failure and
never passes a key through argv or disk. Manual validation must inspect skips: NONE cannot certify
authenticated transport. Existing session-epoch tests separately cover delayed prior-session wire
traffic; the new adapter test recreates full sessions and checks retained state isolation.

Static checks performed:

- `clang-format --dry-run --Werror` on the three new C++ files.
- `git diff --check` and inspection of the complete change, including untracked additions.
- Local Markdown target checks in changed documentation.

Runtime checks to request via the manual Build workflow at the exact commit SHA: compiled Network/Core
headless tests with OPENSSL enabled, the three new cases above, existing native/session-epoch cases,
and cross-platform compilation. The current workflow can select its supported test presets. Do not
run configure/build/CTest locally or dispatch an Action automatically from these instructions.

Acceptance still needed: actual manual CI, endpoint/key provisioning in a deployed host, multi-peer
fleet discovery, mobile/desktop adapters, target-host GPU/thermal observations, explicit Engine scope
export integration, cross-device clock synchronization and long-running retention/transport evidence.
