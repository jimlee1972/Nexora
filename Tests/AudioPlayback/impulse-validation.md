# WAV impulse asset validation

Native acceptance is pending. Run only the user-authorized manual cloud-integration Action; no local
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
