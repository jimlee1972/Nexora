# Runtime Timeline DSP playback validation

Selected Linux CPU reference accepted ✅ at `3dcd2344f5a23633e162e6edbd738917dd5edbbb` in
[manual Action 47469623193](https://github.com/jimlee1972/Nexora/actions/runs/47469623193):334 required executions, zero selected skips/failures/errors.
Both124-case clients ran the actual Timeline sampling/limits/runtime cases and all previous
regressions; both43-case headless profiles checked optional stripping. Four ZIP metadata digests,
exact source/recipe/JUnit/SDK/proof identities and46 selected hashes were independently verified,
including all14 Timeline inputs and nine actual three-source/no-reverse/stripping graphs.
[PR945](https://github.com/jimlee1972/Nexora/pull/945) merged as `e3690b328b31f914d4b4fa3efd4f0841eb6554a2` with identical tested tree.
The [source-bound receipt](../Hardening/audio-timeline-native-acceptance-2026-12-05.json) retains original successful jobs and hashes.
No compiled tests ran locally. The manually dispatched cloud recipe
retained all328 previous required executions and added three actual Timeline cases in both client
link modes:334 required executions across client/headless × Modular/Monolithic. Legacy
`runtime.v2_m9_timeline_ui_audio_media` was already selected and remains selected.

- `timeline_sampling`: pure/clamped finite curve lookup, extreme finite endpoints, copied source,
  real looping PCM through graph DSP, fractional/within-sample keys, held endpoints, nonintegral
  duration, scalar oracle, independent block partition comparison, simultaneous node/edge targets,
  loop/wrap/final partial interval,1024 variable-block C++ allocation probes with looping voices.
- `timeline_limits`:64 tracks/8192 keys/1024 per track,128-byte names,24h/rate caps, canonical and
  unique exact bindings, parameter ranges, lower limits, dense-key exact256 events and overflow
  retry, short-loop capacity and256 wraps; refused calls preserve audio/player state.
- `timeline_runtime`: actual varying PCM verifies control seek versus voice cursor, pause/completion,
  invalid shapes/rate/target kind/missing graph/closed output, consumed failed sink versus successful
  submission, no replay on reopen, reset/reestablishment and MixedFrames fork/swap/processor failure.

`build.audio_playback_profiles` inspects nine actual configured target/source graphs, including
three owning sources and the existing default/feature/presentation/headless/shipping stripping.
Current DSP/graph/automation graph markers follow the new source count; earlier accepted receipts
retain their original two-source evidence. `audio_timeline` records14 exact implementation/test/
profile hashes with separate actual CPU versus physical/full-M9 flags. Four current-source ZIPs,
recipe, JUnit/no-skip, raw markers and independently checked hashes were independently verified for this source.

Sample time is interval-end n/rate. Double ramps between float endpoint samples admit2e-6 scalar
partition error. No allocation claim includes output device IO or voice retirement; no benchmark,
physical audio quality, global/device clock, PCM seek or full multisystem Timeline/M9 claim is made.
