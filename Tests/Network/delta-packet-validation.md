# Bounded replication delta packets

Selected Linux cloud reference accepted ✅ at `3e8df5bcb2472fe96dc0cb2bc2a943f17960b7a8` in
[manual Action 47545953427](https://github.com/jimlee1972/Nexora/actions/runs/47545953427):492 regular(189 client/57 headless per link mode) plus254 focused
(52 native*4+23 macOS CPU/offline Metal*2),746 required executions, zero selected skips/failures/errors.
All four Linux profiles passed independent byte/process/limits/ownership, real UDP/DTLS and
two-process duplex/foreign updates/sparse/full/baseline expiry/recovery/epoch cases. Ten artifact
identities and234 canonical hashes(27 delta inputs), plus five controls, independently verified in
the [source-bound receipt](../Hardening/delta-packet-native-acceptance-2026-12-05.json). Configured OpenSSL imported-manifest/file
identities and copied header bytes/hash are verified per regular artifact. Focused Windows/macOS
regressions have separate scope; physical and production/full networking remain open.

## Data contract

Current integration follow-up: [native fixture repairs and original failures](delta-native-follow-up-2026-12-06.md).
The pending source retains one encoded admission input under backpressure and explicitly uses
binary Windows wire-process streams. Current-source native acceptance remains pending; the
original source-bound Linux result above is unchanged.

EncodeDelta preserves changed foreign data with its existing full fallback; unchanged foreign
values keep the legacy schema bitset. The optional NDP1 envelope is38 little-endian bytes:magic4,
schema ID4, version2, hash8, snapshot ID8, baseline ID8 and payload length4. Inner NDLT is unchanged.
The exact schema, nonzero snapshot and distinct nonzero sparse baseline are required. Full packets
bind baseline0 and their embedded ID. This profile does not negotiate schemas or provide integrity.

The complete envelope is capped at65536 bytes; schema/full-TLV fields at256. Lower positive limits
are allowed. Structural/schema/identity/required-field/padding/extent checks happen before payload
allocation. Errors and allocation exceptions preserve the prior owning output, including aliased
input. DecodeDelta applies separately with a caller-owned baseline; it can allocate copies beyond
the wire bound. Helpers neither ACK nor route, drive a Connection, own a world or schedule work.

## Required actual references

- network.delta_packet compares independently written exact legacy NDLT and NDP1 metadata/hash
  bytes, source ownership and self-aliasing, foreign addition/deletion/type/content/order/container
  changes and a large twelve-packet sequence. A two-entry real BaselineStore expires the requested
  old baseline, verifies unchanged output on refusal, then applies explicit full recovery.
- network.delta_packet_limits checks every full-packet truncation, malformed outer/inner metadata,
  flags, lengths, IDs, required deletion, padding and transactional output, exact65536-byte and
  256-field boundaries, one-over refusals, invalid schema and configurable lower maxima.
- network.delta_packet_wire_process independently computes the FNV schema hash and writes exact
  full/sparse/foreign bytes in Python. Separate native encoder/decoder processes must agree with
  these bytes and reject independently constructed malformed/truncated inputs within time limits.
- network.delta_packet_udp and network.delta_packet_dtls compose real native sockets, Connection,
  ReliableMessageChannel, NDP1 and two-entry baselines. Both directions apply large known/unknown
  updates, sparse changes and explicit missing-baseline/full recovery; a host control channel
  coordinates epoch2 and independent fresh baselines. Injected socket loss, two native TX slots,
  backpressure, actual reliable retransmission and wire MTU limits must pass.
- network.delta_packet_udp_process and network.delta_packet_dtls_process execute the same host
  assertions in two independent processes, with fresh DTLS PSKs sent only over stdin. They prove
  duplex payloads, refusal/recovery, backpressure and epoch reset; socket loss injection is scoped
  to the preceding in-process native tests.

The collector requires all seven actual proof markers, rejects skips/failures/errors, preserves
the actual headless dependency gate and records configured OpenSSL imported-target/file identities
and copied header bytes. Acceptance must bind the original source, recipe, artifact identities,
JUnit sets, proof values and canonical source hashes. Focused Windows/macOS regression scopes are
separate from these Linux network tests.

Automatic remote acknowledgments, interest/dormancy/entity lifecycle ownership, congestion/NAT/PKI,
production hosting, cross-platform/physical acceptance and full V2 networking remain open.
