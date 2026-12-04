# Native UDP / DTLS reference acceptance

This scope provides a caller-driven, owned-socket Linux reference backend. It does not certify
non-Linux devices, multi-client listeners, key provisioning, PKI, NAT/discovery/migration,
production deployment or physics prediction.

- `network.native_udp`: nonblocking IPv4 sockets, ephemeral address discovery, provider lifetime,
  no implicit DNS, empty datagrams, bind/size bounds, close/rebind, reliable loss/reordering,
  receive-gap reservation, queue backpressure, deferred handshake/disconnect control, protocol/build
  rejection, reliable reconnect, heartbeat liveness, peer timeout, wrong-peer and malformed framing.
  Positive close delivery disables the preceding periodic drop injector; a separately forced lost
  best-effort close preserves the peer before, then reclaims it exactly at the configured timeout.
- `network.native_ipv6`: IPv6-only sockets and reliable transport with expanded/compressed numeric
  peer normalization. Explicit skip if loopback IPv6 is unavailable.
- `network.native_dtls`: mutual OpenSSL DTLS 1.2 PSK authentication; deliberately dropped first
  ClientHello; real elapsed-time retransmission; ciphertext opacity; corrupted-record rejection;
  valid record decryption followed by replay rejection; 1,024-byte record boundary; close notify;
  wrong-key failure and timeout. No backend means explicit fail-closed factory assertion and skip.
- `network.native_udp_process` / `network.native_dtls_process`: two independently spawned native
  processes bind ephemeral ports, negotiate protocol/build identity, exchange a maximum-size
  reliable application packet and disconnect. PSKs are freshly generated and passed over stdin;
  they are never placed in command lines, fixtures, logs or assertions.
- Existing portable Network tests retain their 4,096-input malformed corpus, deterministic packet
  simulation, 10,000 logical reconnects and server/replication/prediction/replay contracts.

DTLS uses OpenSSL's PSK-AES128-GCM-SHA256 cipher, without forward secrecy. The application provisions
one high-entropy key per peer and owns its original key copy. The adapter erases its owned copy on
destruction. Fixed-peer BIO queues, pending application writes, transport windows and per-advance
work are bounded. There is no DNS, worker thread, external service or plaintext downgrade.

- `network.session_epoch_portable`, `network.session_epoch_udp` and `network.session_epoch_dtls`:
  hold old unreliable/unreliable-sequenced packets across reconnect; replay old admission and teardown
  controls; preserve populated active inboxes and sequence counters; reject malformed/wrong-version
  user packets; prevent old Hello/Confirm resurrection even after recreating Connection objects.
  Portable coverage also drops each admission stage, rejects missing/throwing entropy, reports wire
  incompatibility, and expires queued late Confirm/Accept before processing them.

Connection wire version 2 adds a 34-byte nonce-pair header and four-stage challenge admission;
maximum native application payload is now 962 bytes. Both peers must upgrade. Public nonce salts
and the library-wide non-wrapping counter provide freshness, not peer authentication. Host-provided
sources must preserve freshness across process/library lifetimes. DTLS remains the authentication
boundary. Full host/listener/key lifecycle, platform and physics gates remain open.

Validation on 2026-12-02:

| Commands | Result |
| --- | --- |
| `cmake --preset linux-development` / `cmake --build --preset linux-development` | PASS |
| `ctest --preset linux-development` with `CTEST_PARALLEL_LEVEL=4` | PASS: 295 registered, 277 passed, 18 skipped, 0 failed |
| `cmake --preset linux-shipping` / `cmake --build --preset linux-shipping` | PASS |
| `cmake --preset linux-headless -DNEXORA_NETWORK_DTLS_BACKEND=OPENSSL` / `cmake --build --preset linux-headless` | PASS |
| `ctest --preset linux-headless` with `CTEST_PARALLEL_LEVEL=2` | PASS: 33/33, no skips |
| NONE headless target and native test commands below | PASS: 5 passed, 3 DTLS cases explicitly skipped |
| `ldd build/network-no-dtls/Engine/Network/libNexoraNetwork.so` | No SSL/Crypto dependency |
| Touched C++ clang-format, Python byte compilation, changed Markdown links and `git diff --check` | PASS |
| `ctest --test-dir build/linux-development -R '^network.native_udp$' --repeat until-fail:20 --output-on-failure` | PASS: delivered-close and deliberately lost-close recovery |
| GCC syntax check of the actual DTLS source with injected Windows-style `min/max` macros | PASS after parenthesizing the two standard algorithm calls; hosted MSVC revalidation remains required |

```bash
cmake -S . -B build/network-no-dtls -G Ninja -DCMAKE_BUILD_TYPE=Development -DNEXORA_HEADLESS=ON -DNEXORA_NETWORK_DTLS_BACKEND=NONE
cmake --build build/network-no-dtls --target NexoraNativeNetworkTests NexoraSessionEpochTests
ctest --test-dir build/network-no-dtls -R '^network\.(native_|session_)' --output-on-failure
```

The 18 Development skips cover unavailable native display/Vulkan checks and the optional font-bake
tool. Native IPv4, IPv6, DTLS and both cross-process tests passed in Development and explicit
OpenSSL Headless. NONE runs assert unavailable-backend rejection before reporting DTLS skipped.
Non-Linux execution and physical-device acceptance have not run in this Cloud environment.

Environment: Linux Cloud, GCC 14.2, OpenSSL 3.5.7, CMake 4.5.1, Ninja 1.13.2 and clang-format 23.1.5.
The task-local build environment supplies X11/Vulkan/Clang and writable XDG_STATE_HOME for unrelated
full-suite requirements. DTLS is linked privately to installed OpenSSL, declared in module metadata;
NONE and cross-compiling AUTO do not select it. Headless builds retain the renderer-free closure.
No tracked presets or CI workflow files are modified.


The [focused native liveness cloud gate](native-udp-liveness-cloud-validation.md) now preserves the
original macOS failure and current paced fix, adds observed positive bounded ping/pong and exact
silent/lost-close timeout proofs, and requires Linux/macOS mimalloc/OpenSSL link modes with50 UDP
repetitions per profile. This bounded extension passed ✅ at `b011230e` in
[manual Cloud Action 47369751363](https://github.com/jimlee1972/Nexora/actions/runs/47369751363),516 required executions with zero selected skips/failures/errors.
It adds measured Linux/macOS headless reference acceptance to the historical Linux-only table above;
Windows, physical-device, full production and full V2 gates remain open. Diagnostic closure outcomes
are recorded separately and never promoted into accepted native test counts.


The [Windows cloud extension](native-windows-cloud-validation.md) now binds executables to actual
CTest commands and SDK library identities to imported targets, adding explicit MSVC/mimalloc/
OpenSSL runtime evidence. Six Linux/macOS/Windows link-mode profiles (414 focused) plus240 regular
executions passed ✅ at `e6c28004` in [manual Cloud Action 47374483409](https://github.com/jimlee1972/Nexora/actions/runs/47374483409):654 required executions,
zero selected skips/failures/errors, including138 actual Windows executions with selected SDK/
runtime and configured CTest command binding. The historical Linux/macOS evidence remains intact; physical-device and
full production/V2 acceptance remain open.


The [bounded shared-port router](datagram-router-validation.md) now composes explicitly admitted
per-peer sockets with existing UDP/DTLS and Connection policy, adding actual three-peer IPv4/IPv6
and independent four-process plain/encrypted exchanges. Its252 regular+432 focused executions are
passed ✅ at `c98e9d54` in [manual Cloud Action 47384498945](https://github.com/jimlee1972/Nexora/actions/runs/47384498945):684 required executions,
zero selected skips/failures/errors. The [source-bound receipt](../Hardening/datagram-router-native-acceptance-2026-12-04.json) retains
all ten successful jobs, all three router proof markers, actual SDK/source/CTest/log identities.
This does not claim automatic/cookie listener or production key/NAT/PKI acceptance.
