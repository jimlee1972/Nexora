# Native UDP / DTLS reference acceptance

This scope provides a caller-driven, owned-socket Linux reference backend. It does not certify
non-Linux devices, multi-client listeners, key provisioning, PKI, NAT/discovery/migration,
production deployment, application session epochs or physics prediction.

- `network.native_udp`: nonblocking IPv4 sockets, ephemeral address discovery, provider lifetime,
  no implicit DNS, empty datagrams, bind/size bounds, close/rebind, reliable loss/reordering,
  receive-gap reservation, queue backpressure, deferred handshake/disconnect control, protocol/build
  rejection, reliable reconnect, heartbeat liveness, peer timeout, wrong-peer and malformed framing.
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

Local Connection reset does not invalidate an unseen delayed unreliable datagram from a previous
logical session on the same physical channel. Distinct sessions require a fresh transport/DTLS
channel or application epoch tagging; the native reconnect test covers reliable traffic. Session
stamping remains a follow-up gate, rather than claiming full production networking acceptance.

Validation on 2026-12-02:

| Commands | Result |
| --- | --- |
| `cmake --preset linux-development` / `cmake --build --preset linux-development` | PASS |
| `ctest --preset linux-development` with `CTEST_PARALLEL_LEVEL=4` | PASS: 292 registered, 274 passed, 18 skipped, 0 failed |
| `cmake --preset linux-shipping` / `cmake --build --preset linux-shipping` | PASS |
| `cmake --preset linux-headless -DNEXORA_NETWORK_DTLS_BACKEND=OPENSSL` / `cmake --build --preset linux-headless` | PASS |
| `ctest --preset linux-headless` with `CTEST_PARALLEL_LEVEL=2` | PASS: 30/30, no skips |
| NONE headless target and native test commands below | PASS: 3 passed, 2 DTLS cases explicitly skipped |
| `ldd build/network-no-dtls/Engine/Network/libNexoraNetwork.so` | No SSL/Crypto dependency |
| Touched C++ clang-format, Python byte compilation, changed Markdown links and `git diff --check` | PASS |

```bash
cmake -S . -B build/network-no-dtls -G Ninja -DCMAKE_BUILD_TYPE=Development -DNEXORA_HEADLESS=ON -DNEXORA_NETWORK_DTLS_BACKEND=NONE
cmake --build build/network-no-dtls --target NexoraNativeNetworkTests
ctest --test-dir build/network-no-dtls -R '^network.native_' --output-on-failure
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
