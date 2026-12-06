# Delta native fixture follow-up (pre-native checkpoint)

This note preserves the pre-native staging observations. Final source-qualified delivery
status is recorded in the [Editor compiler-close evidence](../../Tools/Build/evidence/EditorWorkflow/Native-Compiler-Close-2026-12-04.md).

Original source `dd15b952a10e85360bf957eb63a6c424bc0a185c`,
[manual Build 47547600820](https://github.com/jimlee1972/Nexora/actions/runs/47547600820),
retains these actual failures. This follow-up does not qualify that source or the repair.

| Original job | Actual result | Failing cases |
| --- | --- | --- |
| [macOS mimalloc 145759839149](https://github.com/jimlee1972/Nexora/actions/runs/47547600820/job/145759839149) | 364 cases: 356 passed, 6 skipped, 2 failed | `network.delta_packet_dtls`, `network.delta_packet_dtls_process` |
| [Windows mimalloc 145759839101](https://github.com/jimlee1972/Nexora/actions/runs/47547600820/job/145759839101) | 373 cases: 362 passed, 8 skipped, 3 failed | `network.delta_packet_wire_process`, `network.delta_packet_dtls`, `network.delta_packet_dtls_process` |

The original DTLS diagnostics report `large duplex/native epoch barrier`,
`process large duplex/replication/epoch exchange` and `native connection remains live`.
The Windows independent wire process reports `independent decoder bytes: delta`.
These messages do not identify all underlying causes. Original failures remain unclassified;
no rerun, cancellation, timeout increase, selected skip or relaxed assertion replaces them.

## Bounded admission input (`nexora-6t0.4.12`)

The reference Host previously reconstructed the same large canonical message every time
ReliableMessageChannel refused admission. The queued index, source role and application epoch
remain fixed across refusal. Host now owns at most one pending encoded input and retries it
until Queue accepts. It then clears and releases that input, preserving the original caller
ownership check. The phase barrier still waits for the original twelve admitted messages;
epoch2 starts with no pending input from epoch1. Runtime channel capacities, two native TX slots,
socket loss injection, crypto, retransmission policy, data and all existing assertions stay intact.

On an exchange exception the fixture emits bounded scalar host/channel state and the number of
wire constructions, then rethrows the original exception. No keys, endpoints or payload bytes
are logged. This exposes progress without changing the ten-second deadline or success marker.
Repeated construction is a verified source inefficiency; its contribution to the observed DTLS
failures requires current-source native evidence.

## Exact Windows process bytes (`nexora-6t0.4.13`)

The native `--emit`/`--decode` process fixture now explicitly selects binary stdin/stdout on
Windows, checking both mode changes. The protocol requires exact encoded bytes and LF replies;
the CRT default text mode can translate LF/CRLF and treat incoming Ctrl-Z as EOF. Ordinary
model/limits modes are unchanged. The independent Python oracle, malformed/truncated input
set, exact byte comparisons and process deadlines remain unchanged. The original log does not
retain the differing decoder output bytes, so this correction does not retrospectively prove
the original failure cause. Windows native validation remains pending.

## Additional exact process protocols (`nexora-6t0.4.14`)

Integration review of main `589a6c28` found the same stream-mode contract in the newer
SnapshotStream and EntityView fixtures. Their independent Python subprocess tests send raw
binary controls/envelopes and compare exact LF replies. Windows `--emit-control`/
`--consume-control` and `--emit`/`--decode` modes respectively now check binary stdin/stdout;
ordinary model/limits modes are unchanged. All prior code tokens, allocation-failure controls,
native assertions, Python byte oracles, malformed inputs and deadlines remain. Two formatter-only
declaration wraps have no semantic change. These are two separately tracked process-stream
corrections, additional to the two delta fixture repairs. No new native failure is asserted from
this static finding; native acceptance remains pending.

## Delivery gate

The two delta fixture repairs and two additional process-stream corrections are tracked
separately from the eight existing C++ portability corrections. Each category requires exact
reviewed canonical source hashes in the cloud model guards. The prior
[Linux delta acceptance](delta-packet-validation.md) keeps its original source and scope.
Editor ED-WF-05/08/09, complete current-source native acceptance, document receipt audits,
physical/attachment/native 2x checks and parent milestones remain open where not independently
verified. PR #988 must pass the full current integration and review gates before automatic squash.

## Runtime compiler follow-up (`nexora-6t0.4.15` / `.16`)

Original source7db03b56/[manual47654247818](https://github.com/jimlee1972/Nexora/actions/runs/47654247818)
has new compile failures, separately from the original DD wire/DTLS failures:

- [macOS mimalloc146097124471](https://github.com/jimlee1972/Nexora/actions/runs/47654247818/job/146097124471)
  rejects five optional<Event> converting-assignment noexcept traits in SnapshotStream.cpp.
  Private publication now requires nonthrowing event move construction, assignment and destruction;
  five guards and six actual owning publication sites use the checked operation. The old receiver
  staging/admission/rollback, allocation controls and all other code tokens remain unchanged.
- [Windows mimalloc146097124434](https://github.com/jimlee1972/Nexora/actions/runs/47654247818/job/146097124434)
  reports C2220/C4805 at Replication.cpp1140 for bool/int bitwise operands. Explicit unsigned
  operands preserve the four exact policy flag bytes0,1,2,3 and the unchanged NFP1 hash operations.

Neither warning suppression nor dropped noexcept guarantees are used. The original compiler
conditions are observed directly; older DD runtime failure causes remain unclassified. The
original full continues without rerun/cancellation and cannot qualify this repair. These two
runtime source hashes require a separate reviewed override category and current-source native
acceptance, additional to eight prior portability and the two-plus-two fixture corrections.

✅ Focused source-bound compiler/transport scope only: [manual47657169029](https://github.com/jimlee1972/Nexora/actions/runs/47657169029) at `c0803d2a5c827caf984a1b8cf80bcfa553058de0` compiled SnapshotStream.cpp and Replication.cpp in six Linux/macOS/Windows Modular/Monolithic profiles. All six passed22 required Core/transport cases and50 unchanged UDP repeats each (432 total, no selected skips/failures). Six original job sources/upload identities/digests and proof markers were independently checked; artifact ZIP/JUnit bytes were not independently read. This proves the observed compiler corrections within that scope, without accepting the original failed7db producer, full event-model runtime, current-main Editor or parent milestones.
