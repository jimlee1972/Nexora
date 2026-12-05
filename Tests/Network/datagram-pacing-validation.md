# Optional native datagram Data pacing

Selected Linux cloud reference accepted ✅ at `0c80e7b71e3a7bca3502270c14e7e5e21f579499` in
[manual Action 47553533669](https://github.com/jimlee1972/Nexora/actions/runs/47553533669):548 regular(203 client/71 headless per link mode) plus254 focused
(52 native*4+23 macOS CPU/offline Metal*2),802 required executions, zero selected skips/failures/errors.
All four Linux profiles passed actual independent schedule/golden/fractional/retry/control/blocked/
clock/MAX/bounds/work references, Python big-integer separate-process schedules and real paced
UDP/DTLS/two-process snapshot recovery/epochs. Actual plaintext Data witnesses passed every
contiguous interval at128KiB/s and2048-byte burst. Eight configured14-source/stripping/no-reverse
graphs retained. Ten artifact identities and248 canonical hashes(42 pacing inputs), plus five
controls and configured OpenSSL manifest/file/header identities, independently verified in the
[source-bound receipt](../Hardening/datagram-pacing-native-acceptance-2026-12-05.json). Focused Windows/macOS scopes are
separate; physical/platform/production/adaptive-congestion/full networking remain open.

## Contract

The default0/0 options preserve unpaced behavior. Enabled settings require1..16MiB/s and1024..1MiB
burst. Successful socket acceptance of the entire NXD Data (28-byte envelope included) charges a
shared first-send/retransmission bucket; blocked writes or token waiting never consume attempts or
change retry timestamps. First eligible Data waits before later smaller Data. The bucket starts
full at backend readiness, uses exact1/1000-byte integer credit and safely caps huge elapsed refill
before multiplication. Clamped backward/repeated times create no credit. Per-advance packet work,
queue caps, actual retry/liveness policy and caller-thread ownership are unchanged.

Low-level ACK/Ping/Pong/Close and DTLS handshake/record/IP overhead are separate. Connection-level
handshakes and replication ACKs inside Data are charged. This shapes Data, with no total-egress/
adaptive congestion/peer fairness/deadline guarantee. Hosts configure compatible clocks, rates and
timeouts. No thread, sleep, wall clock or queue is introduced. Extended options require a C++ rebuild;
stable C ABI, wire formats, module/SDK dependencies and14 Network sources remain unchanged.

## Required actual references

- network.datagram_pacing uses an actual native-transport factory over an independent fake socket.
  Exact NXD bytes, default-disabled equivalence, burst timing, smaller-packet FIFO, fractional low
  rates, shared retransmission credit, blocked writes/attempts and unpaced ACK/heartbeat/close pass.
- network.datagram_pacing_limits checks invalid/half-enabled bounds and consumed socket ownership,
  exact16MiB/s/1MiB caps,1byte/s minimum, not-ready backend, backward/repeated/MAX clocks, capped
  idle credit and the independent existing per-advance packet work limit.
- network.datagram_pacing_wire_process compares actual emitted schedules to independent Python
  exact timestamps/sizes/IDs. Big integers verify every burst+elapsed*rate interval including
  UINT64_MAX; separate native processes validate lower/upper/invalid option pairs.
- UDP and DTLS native cases pace real Connection/ReliableMessageChannel/SnapshotReplicationStream
  duplex traffic at128KiB/s with2048-byte burst, retaining large foreign fields, ACKed sparse
  baselines, eviction/NRR/full recovery, abandonment/late ACKs and coordinated epochs. Socket loss,
  native queue backpressure, reliable retries and actual encrypted/UDP MTU limits remain required.
  A witness above DTLS records every successful plaintext Data write; every contiguous interval
  must obey burst+elapsed*rate. It measures selected logical transport bytes, not encrypted/IP rate.
- UDP/DTLS two-process cases execute the same protocol and witness assertions in independent
  peers with fresh stdin-only PSKs. Socket loss injection belongs to the preceding native cases.

The collector rejects every selected skip/failure/error, requires actual proof markers in all four
profiles, retains the eight configured14-source/headless/stripping/no-reverse graphs and configured
OpenSSL manifest/file/copied-header identity, and preserves all existing regression gates. Final
evidence must bind the original source, recipes, jobs, ZIPs, JUnit, proof values and source hashes.

Adaptive congestion, total-egress scheduling, production hosting/NAT/PKI, other-platform/physical
acceptance and full V2 networking remain open.
