# Shared-port fair entity view fanout validation

Status: ✅ Accepted at `1ea966e20842feab24e4f789f4593acc4c7d7ffa` in
[manual Action 47597817720](https://github.com/jimlee1972/Nexora/actions/runs/47597817720):846 regular+254 focused=1100 required executions,
zero selected skips/failures/errors. All four Linux profiles passed all four shared-port cases plus
all retained original unshared/legacy cases. Ten ZIP/JUnit/SDK/source/proof identities,328 canonical
hashes/126 domain inputs/five controls independently checked in the [source-bound receipt](../../Tests/Hardening/routed-fanout-native-acceptance-2026-12-06.json).
No local native execution. Physical/production/full replication remain open.

Four additional required cases run in all four Linux regular profiles:
`network.entity_view_fanout_routed_udp`, `_dtls`, `_udp_process`, `_dtls_process`.
Accepted1100 required executions:846 regular(288 client/135 headless per link mode)+254 focused.
Original fanout cases and every prior proof remain required. Eight14-source/Core-only/stripping/
no-reverse graphs remain unchanged. No new dependency, wire, C ABI or production owner API.

- Actual one bound server socket and two explicitly admitted DatagramRouter children, each with
  its own UDP/DTLS/Connection/RMC/peer policy owner. Both children report the same physical endpoint;
  two real client sockets remain distinct. Router Pump precedes peer clock/IO progression. Counts
  cap2 peers/8 packets per peer/16 aggregate packets/19200 payload bytes/4 consumed datagrams per Pump.
- Recipient0 holds decoder ACKs, filling its source window. Recipient1 completes the frozen-source
  cycle before release. Recipient0 then retries exact frozen input against actual ACK1; complete
  independently expected private/initial/quantized code/reconstruction,30KiB sparse exclusion and
  real per-link queue pressure/loss/MTU remain mandatory.
- After both complete, closing child0 releases exactly its route, keeps parent and child1 open,
  and child1 completes a fresh request/reply. Parent close invalidates child1 and retires exact
  peer/packet/payload counters. Cached IsOpen alone is insufficient.
- Three separate OS processes independently verify one shared server port and two distinct client
  ports, server completion and each client's full source progression. Fresh32-byte per-link PSKs
  travel through stdin only. Bounded startup, overall40s execution and cleanup remain unchanged.

Collector rejected missing proofs/selected skips/failures/errors. Independent verification bound
actual source/recipe/jobs/ten ZIP metadata digests/JUnit/raw logs/OpenSSL and328 canonical hashes,
including126 routed fanout inputs plus five acceptance controls. Final evidence needs three
sequential read-only audits at the final documentation head. Focused Windows/macOS scopes remain
separate from this owner's CPU/network execution. No local native builds/tests/packages.

Host owns numeric endpoint admission, authentication/session lifetimes, IO/clocks and World/source
publication. Automatic listener/DTLS cookies/key/PKI/NAT/discovery/migration, large-world capture,
global scheduling/reflection/codegen/reliable events/World hosting/physical/production/full replication
remain open.

The receive fixture drains older completed owning messages before applying newly ready messages
when a release control overtakes not-yet-queued fragments. A deterministic actual loopback/RMC
regression stages full source0, holds it, releases, then supplies source1 before a separate drain;
both complete independent references and source order must pass. No sleep-based ordering assumption
or weakened value oracle is used. This check precedes every native and process server sequence.
