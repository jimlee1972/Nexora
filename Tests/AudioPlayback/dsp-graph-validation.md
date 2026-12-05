# Prepared DSP graph validation

Selected Linux CPU reference accepted ✅ at `eddb21c564fe82f627639d05be6038dd4deaa40b` in
[manual Action 47463745918](https://github.com/jimlee1972/Nexora/actions/runs/47463745918):322 required executions, zero selected skips/failures/errors.
Both 118-case clients executed native graph signal/limits/runtime and all prior serial DSP/mixer
regressions; both 43-case headless profiles checked optional stripping without claiming native DSP.
Four downloaded ZIP metadata digests, exact source/recipe/JUnit/SDK/proof identities and 40 selected
hashes were independently verified, including all 11 graph inputs and nine actual two-source/
no-reverse/optional-stripping graphs. [PR941](https://github.com/jimlee1972/Nexora/pull/941) merged
as `34a323e32518fa082cf35dadcfccbe2370e360d1` with identical tested tree. The [source-bound receipt](../Hardening/audio-dsp-graph-native-acceptance-2026-12-05.json)
retains original successful jobs and hashes. No local native configure/build/CTest executed.
The current recipe requires322 executions:118 client and43 headless per Modular/Monolithic link mode. Headless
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
kernel and original tests. Four ZIP/source/recipe/JUnit/SDK/proof identities were independently
verified for this source. General DSP authoring/automation/multi-input/convolution/spatial,
physical sound/quality, hard realtime and full V2-M9 remain open. See the
[module contract](../../Engine/AudioPlayback/README.md#prepared-branching-and-mixing-graphs).

The current [graph automation reference](dsp-automation-validation.md) passed328 required executions
at `27a15ebe` in manual Action47466303712, rerunning these serial/graph/mixer/reload cases with
sample-accurate events and persistent ramps. This historical receipt keeps its original source/scope;
filter/structural/Timeline/device automation, physical/realtime and full V2-M9 remain open.
