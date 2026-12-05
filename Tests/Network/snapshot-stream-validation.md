# Remote-confirmed bounded snapshot stream

Implementation pending authorized manual cloud acceptance. Seven new cases are required in all
four Linux client/headless link profiles:196 client/64 headless per link mode,520 regular+254 focused,
774 required executions expected. No native result is inferred from registration. Existing GPU/
offline Metal regressions are separate. Physical and full production networking remain open.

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
Taken results own bytes through source changes/reset/teardown; IDs never wrap. Serialized content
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
