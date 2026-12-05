# WAV impulse asset validation

Selected Linux CPU reference accepted ✅ at `52207bddefc6cd3cb9f0daa67ae5cd1931bccc66` in
[manual Action 47481636611](https://github.com/jimlee1972/Nexora/actions/runs/47481636611):364 required executions, zero selected skips/failures/errors.
Both139-case clients executed all three impulse cases and prior regressions; both43-case headless
profiles checked stripping. Four ZIP metadata digests, source/recipe/JUnit/SDK/proof identities and71
selected hashes (19 IR inputs) independently verified. [PR955](https://github.com/jimlee1972/Nexora/pull/955)
merged as `41368ed31647c8fd8d9e2c26edc4ec60575ec928` with an identical tested tree. The [source-bound receipt](../Hardening/audio-impulse-native-acceptance-2026-12-05.json)
retains original successful jobs and hashes. Run only the user-authorized manual cloud-integration Action; no local
native/configure execution. The selected matrix retains all prior tests and adds three client cases:

- `audio_playback.impulse_decode`: shared allocation-free metadata1024 replay, PCM16/float32 mono/
  stereo scalar coefficients, owning source lifetime, actual FFT tail, normalized GameplayAudio
  compatibility, unknown padded chunks and data-before-fmt.
- `audio_playback.impulse_limits`: malformed RIFF/chunks/duplicate empty sections/alignment, NaN/Inf/
  coefficient bounds, exact65536 stereo frames, rate/frame/channel/encoded/wet/URI bounds, conservative
  pure shared sizing, Core memory/package/host range reads, path traversal and cancellation.
- `audio_playback.impulse_jobs`: real gated Core worker with no owner IO, copied URI/options and worker-
  read generation, common latest/cancel/capacity/history, explicit owning result publication, file
  unmount before apply, actual PCM fade and IR tail, consumed-sink failure/no-replay, distinct failed
  read/decode diagnostics preserving live audio, queue destruction and stopped-pool behavior.

`build.audio_playback_profiles` verifies nine actual configured enabled/default/OFF/Monolithic/
Shipping/headless graphs: eight optional sources, explicit Core dependency, one shared Runtime WAV
source whenever Runtime exists, no reverse edge and stripping. Module count remains42. Cloud recipe
selects139 client and43 headless tests per link mode,364 executions total. Collector and independent
ZIP verifier check exact source/recipe/JUnit names, strict native proof fields,19 IR input hashes,
all prior proofs and SDK identities. No selected skip/failure/error is accepted.

Whole bounded IR loading is distinct from progressive long-IR streaming, room sends/HRTF, latency/
realtime scheduling, physical audible quality and full V2-M9, which remain open.
