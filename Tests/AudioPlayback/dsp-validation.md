# Prepared audio DSP validation

Manual native acceptance is pending. No local native configure/build/CTest or audio-device execution
has run. The selected current cloud recipe requires316 executions:115 client and43 headless per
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
markers and ten DSP source hashes. Four downloaded ZIP/source/recipe/JUnit/SDK/proof identities require
independent verification before acceptance. No physical audibility/quality/driver, hard realtime,
branching/send/automation/spatial/HRTF or complete V2-M9 gate is inferred. See the
[module contract](../../Engine/AudioPlayback/README.md#prepared-stereo-dsp-chains).
