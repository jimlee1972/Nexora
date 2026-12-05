# Prepared DSP graph validation

Manual native acceptance is pending. No local native configure/build/CTest executed. The current
recipe requires322 executions:118 client and43 headless per Modular/Monolithic link mode. Headless
executes the nine actual optional/stripping graphs, without claiming native DSP processing.

Signal cases compare dry/wet fanout through one shared feedback delay against an independent scalar
ring, verify a diamond retains over-unity double branches until downstream gain, and signed routing
cancellation. They require exact authored-order permutation, variable block partition, reset/source
lifetime replay and serial graph equivalence with the original chain/kernel.1024 scalar frames compare
actual graph output to an independent oracle while interposing scalar/array/aligned C++ allocations.
Only prepared processing is claimed allocation-free, not the full Pump or native scheduler.

Limits exercise reserved/duplicate IDs, unknown/reversed/duplicate/self edges, cycles including delay,
input/output reachability and orphaned nodes, invalid processors/gains/rates/public quotas. A constructed
32-node128-edge graph admits exactly2228224 logical scratch bytes and4096 stereo frames; node33,
edge129, one-byte scratch deficit and16MiB-plus-one-delay-frame reject. Explicit zero-node bypass
uses131072 bytes. Odd/empty/oversized/nonfinite input preserves all samples and node history.

Runtime cases use actual PCM/event/bus/residency through the existing GameplayAudio preclip hook:
invalid graph preserves an installed chain; invalid chain preserves graph/voices; valid graph recovers
an over-unity diamond sum; dry/wet tails survive voice release, failed consumed sink and reopen without
replay. Reset/Clear and graph↔chain replacement retain authority and retire the previous prepared mode.
All earlier serial DSP/mixer/reload/queue/residency cases remain required.

Summaries retain graph/signal/limits/runtime proofs and11 graph input hashes, including the shared
kernel and original tests. Four ZIP/source/recipe/JUnit/SDK/proof identities require independent
verification before acceptance. General DSP authoring/automation/multi-input/convolution/spatial,
physical sound/quality, hard realtime and full V2-M9 remain open. See the
[module contract](../../Engine/AudioPlayback/README.md#prepared-branching-and-mixing-graphs).
