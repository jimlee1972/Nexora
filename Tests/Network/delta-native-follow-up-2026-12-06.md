# Delta native fixture follow-up (acceptance pending)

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

## Delivery gate

These two fixture repairs are separate from the eight existing C++ portability corrections.
They require separately reviewed canonical source hashes in the cloud model guards. The prior
[Linux delta acceptance](delta-packet-validation.md) keeps its original source and scope.
Editor ED-WF-05/08/09, complete current-source native acceptance, document receipt audits,
physical/attachment/native 2x checks and parent milestones remain open where not independently
verified. PR #988 must pass the full current integration and review gates before automatic squash.
