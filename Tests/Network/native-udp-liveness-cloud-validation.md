# Native UDP liveness cloud acceptance — selected cloud reference accepted ✅

The original manual [Build46894753044](https://github.com/jimlee1972/Nexora/actions/runs/46894753044)
at `be81a2c8f894934e2b4bcdeddfeec3b0bc68eb9c` failed macOS mimalloc
[job143508423769](https://github.com/jimlee1972/Nexora/actions/runs/46894753044/job/143508423769):
`network.native_udp` failed after0.12s with `idle peers exchange bounded heartbeat traffic`.
The original decoded log was retrieved again; neighboring IPv6/DTLS/process successes do not close
this failure. The fixture then advanced100 synthetic milliseconds without a kernel scheduling turn.
Existing source fix `7f9b1615899e4b3a187337868a982ff48b9f38be` added the current1ms turn between ticks,
retaining the original5ms heartbeat,25ms timeout and100ticks. This task does not increase that wait,
change transport deadlines or weaken the original assertion. Production transport is unchanged.

The fixture now records actual native sends through the existing transparent FaultSocket wrapper,
with all faults disabled: each direction must emit1..19 ping and pong controls, exactly28-byte
NXD1 control frames, and no application packets. The original both-open assertion still runs each
tick. The silent peer must be alive at24ms and closed at25ms; deliberately dropped Close likewise
must preserve at24ms and reclaim at25ms. No increase to original test/transport waits is made.

```text
NATIVE_UDP_IDLE heartbeat_ms=5 timeout_ms=25 ticks=100 pace_ms=1 ping_a=<1..19> pong_a=<1..19> ping_b=<1..19> pong_b=<1..19> silent24=1 silent25=1 lostclose24=1 lostclose25=1 application_packets=0
```

Manual `native-network.yml` builds isolated headless Linux/macOS Modular/Monolithic profiles with
actual mimalloc v2.1.9 and explicitly required OpenSSL3, excluding Editor/2D/Showcase/RHI/Runtime.
Each profile runs19 exact cases: all18 Network portable/native IPv4/IPv6/DTLS/process/session/
diagnostics contracts and Core runtime allocator checks. IPv6 or DTLS skip is a failure in this
focused gate. It then invokes the unchanged network.native_udp case50 additional times, each with
its own exact one-case JUnit report/log and complete heartbeat proof. Per profile69 executions,
four profiles276. Four regular Linux cloud profiles retain240 requirements; combined516 passed ✅ at exact source `b011230e136c84bd93d8e0733f5811a3f017e17e` in
[manual Cloud Action 47369751363](https://github.com/jimlee1972/Nexora/actions/runs/47369751363), zero selected skips/failures/errors. Four actual mimalloc/OpenSSL
profiles each passed19 required cases plus50 exact UDP repeats; all51 original UDP executions per
profile retained the same deadlines/pacing and bounded-control proofs. Eight artifacts independently
verified exact source/recipes/test registries/JUnit/log hashes/SDK/source identities and GitHub ZIP
SHA256 metadata, retaining earlier codec/nav/ONNX/ICU/Recast/GPU-packet/stripping requirements.
Actual macOS unpaced diagnostics reproduced `Monolithic:8/50 closures; Modular:1/50 closures` while keeping their failures outside accepted
native test counts. Measured ticks/elapsed times remain in the [durable receipt](../Hardening/native-network-macos-liveness-acceptance-2026-12-04.json).
The fixture advanced its synthetic timeout before native kernel traffic could be delivered; the
existing pacing fix is now directly measured and accepted on macOS. [PR907](https://github.com/jimlee1972/Nexora/pull/907)
merged as `93c23276e9b289a5e6fdc800a32eb5467073c784` with the identical tested tree. Production transport is unchanged.

A separate bounded `--idle-unpaced-probe` diagnostic replays50 old-style unpaced100-tick experiments
on actual native sockets and records closure tick/real elapsed microseconds. Observed closure is
reported rather than accepted as a native test; diagnostics never count toward the276/516 passing
executions. This measures whether the accelerated old fixture reproduces on each current cloud
runner; absence of reproduction on one host is not proof about the original macOS failure.

Every profile records exact source/recipe/binary identity, five actual source hashes, selected
compile commands proving mimalloc/OpenSSL routes, SDK header/library and mimalloc tag/commit hashes,
headless target closure, all51 exact JUnit/log pairs and measured diagnostic JSON. Source and binary
must remain unchanged; skipped/failed/errored required cases refuse acceptance. The applicable
regular regressions and independent original-job audits are required before own PR merging.

Windows, physical devices, long-term/real-world network quality, listener/key/PKI/NAT lifecycle,
physics prediction, hosted production and full V2-M5/M6/M12 gates remain open.
