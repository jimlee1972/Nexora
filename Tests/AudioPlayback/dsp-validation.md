# Prepared audio DSP validation

Selected Linux CPU reference accepted ✅ at `a6c051ff93e6c39aec58cc841a41d6fd019cc4d1` in
[manual Action 47461003127](https://github.com/jimlee1972/Nexora/actions/runs/47461003127):316 required executions, zero selected skips/failures/errors.
Both 115-case clients executed signal/limits/runtime DSP and prior mixer/text/animation regressions;
both 43-case headless profiles verified optional stripping without claiming native DSP execution.
Four downloaded ZIP metadata digests, exact source/recipe/JUnit/SDK/proof identities and 39 selected
hashes were independently verified, including all ten DSP inputs and nine actual two-source/
no-reverse/optional-stripping graphs. [PR939](https://github.com/jimlee1972/Nexora/pull/939) merged
as `61410e2e24bc1ea4d3121de98a629329c548532d` with identical tested tree. The [source-bound receipt](../Hardening/audio-prepared-dsp-native-acceptance-2026-12-05.json)
retains original successful jobs and hashes. No local native/audio-device execution has run.
The selected current cloud recipe requires316 executions:115 client and43 headless per
Modular/Monolithic link mode; headless verifies optional source stripping and does not execute DSP.

The signal case compares actual low/high-pass and peaking EQ impulse/step/wave samples to an
independent direct-form-I recurrence, and settled tone amplitudes to complex transfer magnitudes.
It checks analytic linked compressor attack/release/envelope gain, instantaneous limiter stereo ratio,
feedback-delay echoes, exact Reset, variable block partition/source lifetime and1024 prepared calls
with scalar/array/aligned C++ allocation interposition. Only this prepared processing path is claimed
allocation-free, not native libraries, graph preparation, asset/voice reclamation or the Pump owner loop.

Limits cover20 malformed node configurations, invalid rates/public bounds,32/33-node admission,
exact16MiB aggregate delay storage and one-frame excess, maximum4096-frame blocks, extreme finite
overdrive, empty/odd/oversized/nonfinite input and no partial sample/state publication. Runtime cases
use actual AudioEngine voices/residency/buses and GameplayAudio PCM, showing preclip attenuation of
an over-unity sum, clear/reset, tails after asset references retire, failed consumed sink blocks and
no replay on reopen. Real reload forks/swaps prove borrowed hooks remain output-owned; false/NaN
processors never reach the sink. Full earlier gameplay/mixer/queue/residency cases remain required.

Nine configured optional/source/Presentation/Shipping/headless graphs must retain exactly two
AudioPlayback sources and no Runtime reverse edge. Summaries retain graph/signal/limits/runtime
markers and ten DSP source hashes. Four downloaded ZIP/source/recipe/JUnit/SDK/proof identities were
independently verified for this source. No physical audibility/quality/driver, hard realtime,
branching/send/automation/spatial/HRTF or complete V2-M9 gate is inferred. See the
[module contract](../../Engine/AudioPlayback/README.md#prepared-stereo-dsp-chains).

The current [DSP routing graph reference](dsp-graph-validation.md) passed322 required executions at
`eddb21c5` in manual Action47463745918, rerunning the serial DSP/mixer/reload/queue/residency cases
with the shared prepared kernel and unchanged two-source optional graph. This historical receipt
keeps its original source/scope; physical quality, general authoring/automation/spatialization and
full V2-M9 remain open.

The current [graph automation reference](dsp-automation-validation.md) passed328 required executions
at `27a15ebe` in manual Action47466303712, rerunning these serial/graph/mixer/reload cases with
sample-accurate events and persistent ramps. This historical receipt keeps its original source/scope;
filter/structural/Timeline/device automation, physical/realtime and full V2-M9 remain open.
