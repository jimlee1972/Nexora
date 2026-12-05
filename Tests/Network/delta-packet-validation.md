# Bounded replication delta packets

Implementation pending authorized manual cloud acceptance. No compiled/native/physical acceptance
is claimed by the implementation or test registration. The regular recipe requires seven new cases
in each Linux client/headless MONOLITHIC/MODULAR profile, alongside existing regressions and focused
native GPU/offline Metal scopes. No new module, SDK or stable C ABI is introduced.

## Data contract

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
