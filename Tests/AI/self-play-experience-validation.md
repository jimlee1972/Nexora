# Owning self-play experience validation

✅ Status: selected Linux experience handoff accepted in authorized manual cloud acceptance. No local configure/compiler/
build/CTest or model generation is run. Physical acceptance is deferred; full V2-M7 remains open.

The opt-in recorder produces one owning reset/step event per world and applies consumer backpressure.
Completed result staging separates native execution from fallible data publication; later-tick retries
preserve the old snapshot and source clocks without replaying a callback. See the
[ownership/threading/error contract](../../Engine/AI/README.md#owning-self-play-experience-delivery).
The appended recording config requires C++ consumers to rebuild. Default OFF behavior, existing
snapshot/stats layouts, old enum ordinals and stable C ABI are retained.

## NXSP v1 layout

All integers are unsigned little-endian. IEEE float32/float64 values are explicit bit encodings.
The fixed96-byte header is followed by policy ID bytes, before rows, actions and after rows.

| Offset | Width | Field |
| --- | --- | --- |
| 0 | 4 | ASCII NXSP magic |
| 4 | 2 | Version1 |
| 6 | 2 | Flags: bit0 Step, bit1 Done, bit2 Truncated; all others zero |
| 8 | 4 | Exact total byte length, including header |
| 12 | 4 | IEEE CRC32 over the whole packet with bytes12–15 treated as zero |
| 16 | 8 | World ID, nonzero within its owner/session |
| 24 | 8 | Episode epoch, nonzero |
| 32 | 8 | Seed, full64-bit value |
| 40 | 8 | Policy version, nonzero |
| 48 | 8 | Resulting frame step0 for Reset,1–1,000,000 for Step |
| 56 | 8 | Resulting environment submission source tick |
| 64 | 8 | Prior observation's environment submission source tick; zero/absent for Reset |
| 72 | 8 | Policy decision input source tick; zero/absent for Reset |
| 80 | 4 | Policy ID byte count1–128 |
| 84 | 4 | Before/action row count0–1024 |
| 88 | 4 | After/reward row count0–1024 |
| 92 | 4 | Reserved zero |

Policy IDs are opaque non-NUL bytes. Each before row is agent u64, dimension u32 and1–256 finite
float32 values. Each action is68 bytes: action ID u32, movement mode u8, three reserved zero bytes,
flags u32, then seven finite float64 values (move x/y/z, nonnegative speed, facing x/y/z). Known modes
are Grounded/Airborne/Disabled. Action ID0 is allowed by the common action contract. Each after row
is agent u64, dimension u32, values, then one finite float64 reward. IDs are nonzero and unique within
each list; before/after lists may describe different agents. No row sorting or reward reassignment
is performed. Counts must consume the packet exactly. No C++ struct padding is present.

Reset has step0, no before/actions or prior clocks, and no Truncated flag. Step has nonempty ordered
before/actions and observation < policy < environment. Nonterminal after data is nonempty; Done may
have zero rows/rewards. Done and Truncated cannot both be set. The published quota defaults to2MiB,
with an absolute8MiB limit. Metadata/rows/actions/CRC/extent are completely preflighted without output
allocation before decoding; valid results then allocate owning storage. The caller keeps input
immutable throughout. Invalid packets return nullopt; allocation exceptions may propagate. CRC is
corruption detection, not authentication/session/replay protection or cross-record sequence validation.
The host owns agent lifecycle, reward/schema/learner meaning, session namespace and secure transport.

## Accepted cloud evidence

- `ai.self_play_experience`:256 three-world cohorts/3840 reset+step records compare recorded versus
  default snapshots/phase/work counters and full synchronous bridge controls, exact before/action/
  after/reward tuples, cached policy identity/version, three source clocks, owning retirement and
  bit-preserving codec roundtrip, with no extra jobs or simulation replay.
- `ai.self_play_experience_limits`: independent slow consumers, one-slot backpressure, other-world
  progress, retained terminal data, ready/queued/staged cancellation, worker take refusal, exhaustive
  counted prepared reset/step publication allocation failures, private collected-result retention,
  old snapshot preservation/later-tick delivery/no callback replay, quota/config errors, empty Done
  reset, poisoned malformed decoder preflight, CRC/header/reserved/extent/source-order/action/finite
  checks, finite IEEE negative-zero/subnormal/max values, actual1024 rows/256 dimensions/128-byte policy
  and2,199,776-byte boundary with MAX metadata and variable agent sets.
- `ai.self_play_experience_process`: actual recorded-coordinator producer and independent Python
  scalar SplitMix/argmax/environment/phase/backpressure/source-time/LE/CRC oracle compare256 cohorts
  and3414 exact packets, including explicit Done and Truncated outcomes. A separate native decoder
  consumes independently created canonical positives (opaque policy bytes, IEEE bits, action ID0,
  all movement modes, MAX clocks, changing agent sets and empty terminal frames) plus malformed
  semantic/framing matrices and exact-extent negatives. No engine code is imported by the oracle.
- `ai.self_play_experience_onnx`:32 three-world cohorts/96 real CPU ONNX sessions/384 steps export
  actual applied policy actions and before/after/reward data with scalar/synchronous controls,
  default-mode equivalence, clocks, ownership, codec and all action columns.

The retained eight actual configured ONNX graph profiles additionally require the experience codec
source, Core-only dependency, optional inference and headless boundaries. Real fixture generation and
these configuration/native tests run only in the manual Action. All old cases/proofs stay required.

The13 successful selected jobs cover1706 cases:1272 regular (419 client+217 headless per link mode),398
retained focused and36 retained Monolithic faults. New cases execute only in four Linux regular
profiles; other host/GPU/offline Metal/fault scopes retain their prior boundaries. A source-bound
receipt and four frozen original-job/registry/raw-log audits gate accepted documentation. This is
owning data delivery/framing, with no trainer, I/O, transport, learner quality, production/distributed
service, physical/non-Linux new API, Shipping trainer stripping or full-milestone acceptance.

## Source-bound acceptance

Selected Linux experience acceptance passed ✅ at `0416c3d1460ce92f1fc380285b6d6fe7faf55ede` in manual
[run 47721889445](https://github.com/jimlee1972/Nexora/actions/runs/47721889445):1,706 required executions
(1,272 regular +398 retained focused +36 retained Monolithic faults),13 selected successful jobs.
All13 ZIP/source/recipe/JUnit/registry/raw-log/SDK/compiler identities and old/new proofs were
independently verified. The [receipt](../../Tests/Hardening/self-play-experience-native-acceptance-2026-12-07.json) retains468 canonical source hashes,32 domain inputs
and five controls, plus the prior orchestration receipt by exact hash. The four new cases passed in
all four Linux regular profiles. C++ consumers must rebuild for the appended config; the exact
default pipeline/snapshot-stats-phase layouts and stable C ABI remain as scoped above.
Retained other host/GPU/offline Metal/fault scopes, physical/non-Linux new API, production/distributed
training, Shipping trainer stripping and full V2-M7 remain separate gates.

Four frozen read-only audit groups verify original successful source/run/jobs, exact required
registries and raw-log SHA256 digests for the final documentation revision. They do not rebuild or broaden
the original native scope.
