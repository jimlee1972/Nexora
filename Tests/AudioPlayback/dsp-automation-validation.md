# DSP graph automation validation

Manual native acceptance is pending. No local native configure/build/CTest executed. The current
recipe selects328 required executions:121 client/43 headless per linkage. Headless validates actual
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
ZIP/recipe/JUnit/SDK/proof identities require independent verification before acceptance. Structural/
filter automation, Timeline/global/device clocks, multi-input/convolution/spatial, physical quality,
realtime scheduling and full V2-M9 remain open. See the [contract](../../Engine/AudioPlayback/README.md#sample-accurate-graph-parameter-automation).
