# Adaptive reliable datagram cloud validation

Status: implementation and static review complete; compiled/native cloud acceptance pending.
No physical device acceptance is claimed.

Seven new selected cases run in each Linux client/headless static/shared profile. Existing pacing,
snapshot, message, codec, transport and other foundation regressions remain selected. Expected
required total:830 (576 regular:210 client and78 headless per link mode;254 focused executions).
Focused Windows/macOS jobs have their own existing scopes and do not execute the new transport.

- Actual fake socket first sends, exact legacy/golden bytes, ACK-driven packet window, slow start,
  additive growth, fixed-point RTT/variance, oldest-only timeout, selective ACK timer preservation,
  Karn exclusion, exponential backoff/cap, old-flight drain and fresh recovery growth.
- Exact64-flight boundary, matching versus unsent/malformed/wrong-peer ACKs, copied configuration,
  socket ownership on refusal, blocked first/retry sends, byte-pacing composition, zero/backward/
  UINT64_MAX clocks, minimum granularity, close and retained statistics.
- A separate Python process compares exact native wire events and every exposed state field for
  four timelines against independent values; rational weighted means and arbitrary-precision
  integers check RTT rounding, backoff and clock bounds. Invalid configuration is refused.
- Real paced UDP and authenticated DTLS duplex snapshot streams retain baseline ACK, sparse/foreign
  fields, NRR/full recovery, abandon/late ACK, backpressure and epoch assertions. Deterministic
  below-DTLS loss exercises accepted retries and Karn sample exclusion. Two actual OS peers also
  validate the typed bounded window/RTT feedback and all prior stream assertions.
- Above-DTLS Data witnesses retain every-contiguous-interval rate/burst checks at128KiB/s and2048
  burst bytes. Native loopback uses initial window1/maximum4/threshold4, retry20ms and RTO10..100ms;
  portable cases separately cover the complete1..60000ms range and maximum64-packet window.

The collector rejects selected skips/failures/errors and missing actual proofs; retains configured
OpenSSL manifest/file/copied-header identities, eight configured14-source/stripping/no-reverse
module graphs and all prior gates. Independent receipt verification must bind source, recipes,
job identities, ten ZIP artifacts, JUnit, actual proof values and254 canonical hashes(48 adaptive
inputs), plus five controls. Final documentation must receive three read-only evidence audits.

Total-egress scheduling, fast retransmit/ECN, production/NAT/PKI, other-platform/physical acceptance
and full V2 networking remain open.
