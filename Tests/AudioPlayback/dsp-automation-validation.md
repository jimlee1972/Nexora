# DSP graph automation validation

Selected Linux CPU reference accepted ✅ at `27a15ebe7efb2bfee3f74c882509aff729af441b` in
[manual Action 47466303712](https://github.com/jimlee1972/Nexora/actions/runs/47466303712):328 required executions, zero selected skips/failures/errors.
Both 121-case clients executed automation signal/limits/runtime and all prior serial/graph/mixer
regressions; both 43-case headless profiles checked optional stripping without claiming native DSP.
Four downloaded ZIP metadata digests, exact source/recipe/JUnit/SDK/proof identities and 41 selected
hashes were independently verified, including all 12 automation inputs and nine actual two-source/
no-reverse/optional-stripping graphs. [PR943](https://github.com/jimlee1972/Nexora/pull/943) merged
as `8f5299009eba6974f05747e9d871b108bac8bd7f` with identical tested tree. The [source-bound receipt](../Hardening/audio-dsp-automation-native-acceptance-2026-12-05.json)
retains original successful jobs and hashes. No local native configure/build/CTest executed.
The current recipe selects328 required executions:121 client/43 headless per linkage. Headless validates actual
nine two-source optional graphs without claiming native DSP computation.

Signal cases compare step, linear ramp, interrupted target and partition-local events with an
independent scalar reference. They require exact block partition and simultaneous distinct-event
permutation, signed routing×node gain, native linked compressor/limiter threshold samples, and
independent delay ring wet/feedback evolution. Cancel holds the last value and Reset restores authored
parameters/history.1024 frames compare independently calculated interrupted ramps while interposing
scalar/array/aligned C++ allocation. Old serial/graph signal and lifetime regressions remain required.

Admission cases exercise frame/order/duplicate/target/kind/range/enum/finite errors and an invalid final
event after an otherwise valid earlier event, preserving samples and an active prior ramp. Exactly256
events admit and257 reject. A full1048576-frame ramp runs in4096-frame blocks, reaches the exact target
and ends with no active ramp. Nonfinite source cannot consume valid controls; invalid queries return
no value. No callbacks/allocations, wall-time or realtime certification is inferred from these bounds.

Runtime cases feed actual PCM/voices/residency through AudioPlayback's existing mixer hook: invalid
batches refuse before cursor consumption, persistent ramps advance through a failed consumed sink
without replay/count on reopen, natural completion releases references, cancellation/reset/mode
replacement preserve authority and closed output never replays a staged event batch. Existing raw
processor/reload, graph and queue/residency tests remain selected.

Summaries retain graph/signal/limits/runtime proofs and12 automation input hashes. Four exact-source
ZIP/recipe/JUnit/SDK/proof identities were independently verified for this source. Structural/
filter automation, Timeline/global/device clocks, multi-input/convolution/spatial, physical quality,
realtime scheduling and full V2-M9 remain open. See the [contract](../../Engine/AudioPlayback/README.md#sample-accurate-graph-parameter-automation).
