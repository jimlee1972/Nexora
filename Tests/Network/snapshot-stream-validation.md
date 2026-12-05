# Remote-confirmed bounded snapshot stream

Selected Linux cloud reference accepted ✅ at `ffd9544717323ab848d1a64f9c85210173429ddf` in
[manual Action 47549747184](https://github.com/jimlee1972/Nexora/actions/runs/47549747184):520 regular(196 client/64 headless per link mode) plus254 focused
(52 native*4+23 macOS CPU/offline Metal*2),774 required executions, zero selected skips/failures/errors.
All four Linux profiles passed actual remote ACK/foreign/delta/eviction/full request/recovery/abandon/
late controls/epoch ownership, exact slot/byte/field caps, allocation-failure sweeps, independent
Python/native process bytes and real UDP/DTLS/two-process duplex cases. Eight configured graphs
prove14 Network sources/stripping/no reverse edges. Ten artifact identities and242 canonical hashes
(36 stream inputs), plus five controls and configured OpenSSL manifest/file/header identities,
independently verified in the [source-bound receipt](../Hardening/snapshot-stream-native-acceptance-2026-12-05.json).
Focused Windows/macOS scopes are separate; physical and production/full networking remain open.

## Scope and ownership

SnapshotReplicationStream explicitly composes one exclusive borrowed ReliableMessageChannel and
one copied exact schema. Submit owns canonical content; only a received NRA1 naming a pending TX
record selects an acknowledged delta baseline. ACK means decoded and retained, before game-state
consumption. Missing/evicted RX baselines admit NRR1 without publication and require a newer full
Submit. Both controls use independent12-byte magic+uint64 identity bytes and the channel epoch.
They introduce protocol state and require the host's transport/peer trust policy.

TX and RX each retain at most8 snapshots/128KiB canonical bytes; TX includes its ACKed baseline.
One additional owning ready snapshot is separate. Full wire<=64KiB/256 fields, canonical snapshot
wire minus43 bytes, copied schema names<=64 bytes. Lower limits require2..8 TX slots,1..8 RX slots
and enough byte budget for two maximum wire sizes. All throwing staging precedes external channel
admission. Failure preserves prior state and IDs; host retains/retries complete messages on
Backpressure after draining output/pumping sends. No hidden worker, polling, clock or retry exists.

Explicit abandonment releases only unacknowledged records, preserves the last ID/ACKed baseline,
and forces a newer full Submit. Already queued bytes may still arrive; retired ACKs do not revive
baselines. Host resets the borrowed channel first, then the owner to the same strictly newer epoch.
Reconnect/owner replacement requires a fresh coordinated channel epoch before reuse. Taken
results own bytes through source changes/reset/teardown; IDs never wrap. Serialized content
budgets exclude schema/input/channel/staging/capacity/allocator overhead and do not bound hard RSS.

## Actual references required

- network.snapshot_stream uses real portable Connection/ReliableMessageChannel pairs, independent
  NRA1/NRR1 bytes and decoded NDP1 baseline IDs. It withholds confirmations, evicts a one-entry RX
  baseline, refuses publication, requests/recovers full state, exercises foreign add/remove/type/
  content/container changes, abandonment/late controls, duplex independence and epoch2.
- network.snapshot_stream_limits checks exact8 slots/128KiB canonical TX/RX and256 fields, RX
  eviction, invalid identities/schema/required data, copied schema lifetime, one ready result and
  retained-message retry, full ACK-channel backpressure with no publication, constructor limits
  terminal ID refusal, and every TX/RX allocation failure through actual data/ACK admission, with
  same-owner recovery and no partial ledger/output/channel publication.
- network.snapshot_stream_wire_process independently constructs NRA1/NRR1 little-endian bytes in
  Python and compares actual emitted controls and separate native owners' pending/retired/future/
  zero/truncated/trailing/magic behavior with bounded process execution.
- UDP and DTLS native cases compose actual sockets, Connection, channel and stream in both
  directions, with native queue backpressure, socket loss/retries and MTU checks. Two sparse frames
  deliberately use the same ACKed baseline; one-entry RX eviction requests explicit full recovery.
  Subsequent foreign changes, abandoned queued data and late ACKs complete before a host control
  barrier coordinates epoch2 and rejects an old frame.
- UDP and DTLS two-process cases execute the same stream-owner assertions in independent peers,
  with fresh DTLS PSKs over stdin. Socket loss injection belongs to the preceding native cases.

The existing build.network_integration_profiles also emits actual eight-configuration14-Network-
source/Shipping/headless/disabled/no-reverse dependency proofs. The strict collector requires every
new case/proof without skips and retains configured OpenSSL imported-manifest/file/header identity,
all prior regular references and focused platform/SDK/shader regressions. Final acceptance must
bind original source/recipe/jobs/ZIP/JUnit/proofs and canonical source hashes.

Entity/world/interest/dormancy integration, game-state commit acknowledgments, autonomous retry/
congestion/NAT/PKI/production hosting, other platforms and physical/full V2 networking stay open.
