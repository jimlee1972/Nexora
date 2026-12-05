# Runtime Timeline DSP playback validation

Native acceptance is pending; no compiled tests run locally. The manually dispatched cloud recipe
retains all328 previous required executions and adds three actual Timeline cases in both client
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
recipe, JUnit/no-skip, raw markers and independently checked hashes are required before acceptance.

Sample time is interval-end n/rate. Double ramps between float endpoint samples admit2e-6 scalar
partition error. No allocation claim includes output device IO or voice retirement; no benchmark,
physical audio quality, global/device clock, PCM seek or full multisystem Timeline/M9 claim is made.
