# Bounded reliable application messages

Selected Linux cloud reference accepted ✅ at `9b333c98210fc635eac0fa04a34597b7c3ab453a` in
[manual Action 47542259366](https://github.com/jimlee1972/Nexora/actions/runs/47542259366):464 regular(182 client/50 headless per link mode) plus254 focused
(52 native*4+23 macOS CPU/offline Metal*2),718 required executions, zero selected skips/failures/errors.
All four Linux profiles passed actual golden71-fragment/capacity/clock/reconnect/ownership,
native UDP/DTLS loss/backpressure/large replication/epoch2 and independent two-process cases.
Ten artifact identities and229 canonical hashes(25 message inputs), plus five control hashes,
independently verified in the [source-bound receipt](../Hardening/message-channel-native-acceptance-2026-12-05.json). Each regular artifact
retains verified configured OpenSSL imported-manifest/file identities and copied header bytes/hash.
Native GPU/offline Metal regressions are separate. No local native, physical or full V2-M5 claim.

## Framing, budgets and lifecycle

ReliableMessageChannel is an explicit caller-thread owner over a borrowed Connection and one
exclusively routed reliable ordered channel. It does not drive/poll the Connection, open sockets,
own a worker or route unrelated packets. Host dispatches each Packet to Consume, calls Advance
with a nondecreasing nonwrapping millisecond clock, and calls bounded PumpSends. Underlying transport
and host queues are additional to this owner's budgets. Backpressure retains the caller Packet;
retry it before later packets on that ordered channel after draining owning ready messages.

The new NXR1 application envelope is28 canonical little-endian bytes: four magic/version bytes,
uint64 epoch, uint64 nonzero message ID, uint32 total bytes, uint32 fragment offset. At most934
content bytes plus28 envelope plus34 existing Connection bytes fit the996-byte native transport
packet payload. Nonfinal fragments have exactly934 bytes; offsets align to934 and form a contiguous
prefix. Empty messages use one header-only packet. Message bytes are0..65536; lower positive maxima
are configurable. At most8 queued messages and128KiB complete TX bodies; RX shares8 slots/128KiB
between ready bodies and one partial message's full declared reservation. Byte budgets must admit
one maximum-sized message. Native buffers, vector/deque capacity, input/candidate copies and allocator
overhead are additional. This is bounded logical content, not a hard RSS or throughput guarantee.

Queue copies content and allocates before advancing IDs; refusals preserve input/queue/IDs. PumpSends
admits at most32 fragments by default(1..64), retaining the entire TX charge through the final
fragment's Connection admission. Admission is not remote acknowledgment or application consumption.
Consume rejects malformed sizes/magic/order/overlap, inconsistent totals, missing prefixes and future
IDs without changing retained content. Identical existing prefixes and already-retired IDs are
ignored; duplicates never renew a deadline. Completion allocates its output slot before changing
a retained prefix, then moves owning data with no partial publication. Allocation failures propagate
before channel publication; callers own underlying Connection exceptions and external scheduling.

Advance expires one assembly at the fixed first-fragment deadline(default5000ms;1..60000ms), releases
its reservation and advances the expected ID. Late fragments are ignored; the next message can
start. Invalid/backward clocks preserve state. Subtracted elapsed time avoids deadline-addition
overflow; a clock at UINT64_MAX cannot advance further and needs a fresh coordinated epoch/owner.
Only Advance changes time; Consume requires an initialized channel clock and live Connection.

Reset requires a strictly newer nonzero coordinated application epoch and clears all queued/ready/
partial content, IDs, clock and expiry statistics. It leaves the borrowed Connection untouched.
Hosts must coordinate a fresh epoch on reconnect or owner replacement; packet epochs do not negotiate
automatically. Earlier or future mismatched epochs cannot allocate/publish. IDs never wrap; exhaustion
refuses further sends/publication until a new epoch. UINT64_MAX epoch needs a fresh session/namespace
after exhaustion. Taken messages own content through source mutation/reset/owner teardown. All calls
and destruction are externally serialized. Existing Connection wire2, native sockets, diagnostics
envelope, module dependency direction and stable C ABI are unchanged; public C++ clients rebuild.

## Required actual references

network.message_channel uses real portable Connection handshakes and a refusing transport adapter.
It compares all71 maximum-message fragments against independently written exact little-endian
envelopes/bytes, actual native MTU ceilings and complete reservations; checks copied input, bounded
admission, header-only zero messages, prefix/completed duplicates, unrelated routing, real Connection
disconnect/reconnect plus application epoch reset and owning output after destruction.

network.message_channel_limits checks malformed/truncated/trailing/oversized/zero-ID/offset framing,
future/gapped IDs, conflicting duplicates and changed totals, then completes exact old content.
It exercises128KiB ready/partial/TX quotas,8 empty-message RX/TX slots, retained-packet retries,
fixed deadline/duplicate flood/backward/MAX clocks, terminal epoch and invalid constructor bounds.

network.message_channel_udp and network.message_channel_dtls exchange real bidirectional64KiB,
empty,2049-byte and canonical large replication snapshots (50000 known/5000 unknown field bytes),
with two native queued packets/four receive slots, injected socket loss and actual reliable retries.
An explicitly routed host control channel coordinates epoch2 before new data; old-epoch frames are
injected over that same Connection and rejected, then fresh large/empty messages arrive. UDP/DTLS
two-process cases run the same byte/replication/epoch/backpressure assertions in independent peers,
using fresh PSKs sent only over stdin. Required DTLS support cannot count a skip as success.

The regular collector records actual configured OpenSSL imported-target manifest, SSL/Crypto file
hashes and a copied/hash-verified opensslv.h in each artifact. These identify selected SDK files;
they do not certify deployment key management, PKI, NAT/congestion/fairness, arbitrary delivery
deadlines, hostile process isolation, console/mobile/physical devices or production/full networking.
