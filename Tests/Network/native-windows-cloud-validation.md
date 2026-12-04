# Native Windows networking cloud acceptance — pending

The [prior Linux/macOS liveness gate](native-udp-liveness-cloud-validation.md) accepted516 required
executions and retained the actual macOS unpaced-clock diagnostic. This extension adds actual
Windows Modular/Monolithic references with MSVC, mimalloc2.1.9 and the full hosted-runner OpenSSL3
SDK. Production transport and all original heartbeat/protocol/crypto/lifetime assertions remain
unchanged. Original5ms heartbeat/25ms timeout/100ticks/current1ms pacing are preserved.

The manual focused matrix now contains six headless profiles across Linux/macOS/Windows. Each
requires the same19 Core/Network cases, including real IPv4/IPv6, DTLS, independent processes,
logical session replay isolation, authenticated diagnostics and actual allocator behavior, plus50
additional original UDP repetitions. IPv6/DTLS or any other required skip is a failure. All414
focused plus240 regular executions (654 total) are pending. Unpaced50-attempt diagnostics remain
separate measurements and never count as passing native tests.

Windows runner provisioning is verified in the official [installer source](https://github.com/actions/runner-images/blob/main/images/windows/scripts/build/Install-OpenSSL.ps1):
full SDK at ProgramFiles/OpenSSL, with headers/libraries and SSL/Crypto DLLs in bin. The workflow
requires the header and exactly two OpenSSL3 runtime DLLs, records actual CLI version/DLL SHA256/
byte sizes, and places that SDK bin first in subsequent process PATH. It does not install a new
package or launch a GUI. Native tests use real Winsock and authenticated OpenSSL sockets.

The network module emits ignored build-tree `NativeDtlsSdk-<configuration>.json` only when its
actual OpenSSL backend is selected. File generation resolves SSL/Crypto imported target files and
header include location for the actual configuration, including Windows import-library layout.
No SDK types, new module dependency, public ABI or runtime behavior are introduced. The gate hashes
the selected files/header and retains the manifest, source/binary/SDK identities and actual compile
flags. Windows runtime DLL identities are rechecked against that selected SDK, not just PATH text.

The executable is derived from the configured network.native_udp CTest command, must reside below
the configured build root and retain exactly --udp-unit. This handles Windows' existing shared bin
layout/EXE suffix without assuming Unix per-target directories. An optional --exe override must
match the configured binary exactly. This same binding is revalidated on all six host/link profiles.
Returned test records retain original commands and registry binding; native binary identity must
remain unchanged through all executions. All51 JUnit/log pairs per profile are retained and must
have exact names, no skips/errors and real bounded ping/pong plus24/25ms silent/lost-close proofs.
Windows source/recipe identities are independently derived from exact Git LF bytes using the
runner's deterministic CRLF checkout policy. Linux/macOS use exact LF bytes.

Physical-device/network-quality/performance, hosted production deployment, listeners/key/PKI/NAT,
physics prediction and full V2-M5/M6/M12 gates remain open. Host reference acceptance never certifies
those broader production capabilities.
