# Gameplay audio service

✅ `nexora/gameplay_audio.h` and `Bindings/Zig/audio.zig` provide a versioned,
optional owner-thread service for music/SFX playback, looping, pause, voice gain,
master/music/SFX bus gains, playing queries and stop-all. Asset/voice IDs are opaque
64-bit values; zero is invalid. Hosts copy PCM or decode RIFF/WAVE PCM16/float32
mono/stereo through `GameplayAudio`; gameplay never retains sample pointers.
Zig may register its own `@embedFile` WAV bytes through `registerWave(asset, bytes)`;
no game-specific C++ registration is required. Registration copies decoded samples
before returning; bytes remain owned by the caller. The encoded payload limit is
64 MiB. `removeAsset` releases registration without invalidating active voices.
Replacing/removing an asset leaves already playing voices on their original data.
Voice IDs are monotonic and never reused within a host instance, including after
completion. Exhaustion fails instead of aliasing an old voice. The API table and
context are borrowed until the owning `GameplayAudio` is destroyed; gameplay must
stop using them before host destruction. Calls and callbacks are serialized by the
host on one owner thread, including hot reload and shutdown.

For replay comparisons `ReplayFingerprint()` includes decoded sample content,
sorted registrations, active and retired generations, voice slots and IDs,
cursors, render/send coefficients and bus gains. The first probe scans each
immutable PCM generation and caches its fingerprint. Later probes reuse that
value. This synchronous owner-thread operation may allocate. It never invokes
a sink or changes playback. A foreign thread gets no value. Output device
buffers, mixed-frame telemetry and external processor histories are excluded.
This allows checking a voice retained across a source replacement even when
a checkpoint could no longer reconstruct it from the current source.

A full `GameplayAudio::Checkpoint` encodes each distinct live PCM generation
once, including removed or replaced samples held by voices. The little-endian
`NXA1` block contains registrations, slot order, voice and next IDs, raw
fractional cursors, loop and pause flags, bus and render gains, playback rate,
downmix, dry and auxiliary sends, residency peak and mixed-frame count.
`RestoreCheckpoint` checks sample bounds, routing, generation references,
rate, slot capacity and the destination's residency budgets before publishing
in place. It needs an available output for active slots. The entire block
fits in 129 MiB. Neither operation opens a device or calls the sink. Borrowed
API contexts, native output queues and processor histories stay with the
destination. An invalid block leaves the current mixer unchanged.

The C++ owner may use `CapturePlayback` and `RestorePlayback` for ordinary
music and SFX voices on current registrations with default render and send
coefficients. These operations may allocate and must run outside the device
callback. Capture fails for a retired sample generation or unsupported routing.
The host restores matching PCM assets and bus gains before applying playback
to a fresh mixer at the same output rate. Voice IDs, slot order, next ID,
source-frame cursors, gains, loop and pause flags survive. Active voices require
an output sink. Validation precedes publication and never submits samples.
`VoiceCursor` returns the fractional source-frame position, wrapped for loops.
The output, mixed-frame count and processor state belong to the destination.
The C and Zig interfaces are unchanged. Native checkpoint acceptance is pending.

The fixed-capacity mixer uses nearest-neighbor sample-rate conversion, mono-to-stereo
expansion, per-voice/bus gain and output clipping. `Pump(1..4096)` allocates no mixing
buffer and invokes no gameplay callback. A nonlooping voice retires on sample
completion; pause preserves position. Hosts call `stop_all` when replacing gameplay
or starting another session. Asset registration/voice retirement can allocate/free
host storage and must not run on a realtime device callback. Device submission is
synchronous and can block; `Pump` belongs to an application-controlled owner loop,
not a realtime audio thread. This is a basic mixer, not the planned realtime DSP
or streaming audio runtime.

A host may install a synchronous stereo float sink, or call `OpenDefaultOutput`
for Linux ALSA (`libasound.so.2`, dynamically loaded, no ALSA development package
required). Only a successfully configured sink permits playback. Missing library,
missing device, rejected format and write/recovery failures report unavailable
output; a failed write disables the output until the host configures it again.
Device-write failure consumes the mixed block rather than replaying it.
`MixedFrames()` is a C++ mixed-consumption diagnostic: it advances after voice mixing even if the
processor or sink subsequently fails. Missing output/invalid shapes/uint64 counter overflow refuse
before consumption. Close/reopen preserves the count; a reload fork starts at zero, and reload swaps
keep the count with each output owner. It is not a physical device or global A/V clock; C ABI tables
and output/processor ownership stay unchanged. The optional AudioPlayback Timeline consumer uses
only the same-call mixed delta to commit its own parameter cursor, including consumed failure.

Linux loads the configured default device through `snd_config_update_r` and
`snd_pcm_open_lconf`, with a private configuration tree and file-update record for
each output generation. System defaults, user configuration hooks and `ALSA_CONFIG_PATH`
remain ALSA's responsibility. Reopen reads a fresh snapshot; an active generation retains
its tree until its PCM is closed. Close and partial-open failure release the PCM, private
tree and update record before unloading `libasound`. The adapter never calls
`snd_config_update_free_global` or replaces ALSA's global tree: other audio clients may
still own PCM handles or borrowed nodes from it. Multiple `GameplayAudio` instances own
independent generations; this does not relax each instance's owner-thread contract.

Windows uses the default WinMM waveOut mapper with stereo PCM16 at the mixer's sample rate.
`winmm.dll` is loaded from System32 only, without a new import-library dependency. Four fixed
4,096-frame PCM16 buffers/headers (64 KiB PCM total) belong to the audio owner. `Pump` copies its
borrowed float input into the next available owned slot and submits it; it does not wait for that
new block to finish playing. The device may consume those owned bytes after `Pump` returns.
Only reuse of a still-pending slot waits, bounded to two seconds per block by an auto-reset OS
completion event. This avoids render-plus-audio wait feedback when the application derives
samples from elapsed frame time. No gameplay callback runs on a device thread.

Write/wait failure disables output through `CloseOutput`. Close resets all outstanding buffers
before unpreparing headers, closing the device/event, resetting the slot cursor and unloading the
DLL. Partial preparation failure releases every successfully prepared header. Close is idempotent;
reopening creates a new device generation. Library, entry-point, event, device-open and header
preparation failures leave output unavailable. OS open/write/close/reset calls may still block.
This is bounded queued submission, not streaming, device-change notification, automatic reopen
or a realtime audio thread. Voice stop/pause/gain changes affect future mixed blocks; already queued
copies may remain audible until consumed. Close resets/drops pending copies for output shutdown.
Stop gameplay callbacks/voices before final output shutdown. Closing/replacing output preserves
active voice positions without replaying discarded device blocks, matching portable sink behavior.

Other platforms require a host sink and return an explicit unavailable backend error.
A test sink or ALSA null output verifies submission/lifetime only; it is not evidence of audible
physical output. Windows target-host playback, error recovery and human audibility still require
native acceptance.

## Reload mixer branches

`ForkForReload` creates an unpublished owner-thread mixer with the same voice IDs, cursors,
pause/loop/gain/bus state, next ID, assets, retained sample generations, residency budgets and peak.
It copies PCM once per distinct generation into independent residency accounting: failed candidate
registration/removal cannot change the live owner's counts or historical peak. Allocation failure
leaves the source untouched. No native library/device/event/buffer or host sink is copied/opened,
and no sink is invoked. The branch carries the source's logical output availability so candidate
callbacks may stage playback. Its `Pump` still fails until the host explicitly installs a real
sink; no samples are submitted or clock advanced by that failure. This availability is preparation
for publication, not a claim of another physical output device.

`SwapReloadMixer` exchanges mixer state between related owner-thread branches without allocation.
Output devices, queued blocks, sink/context pointers and submission scratch remain with each
provider. The embedding uses generation-owned service proxies: it must route retired callbacks
to the retired mixer and admitted callbacks to the live output owner's mixer, keeping every raw
context alive through module callbacks/finalizers. Raw API contexts themselves do not follow
swapped voices. Stop/pause/removal on retired state cannot affect the published mixer after that
routing. Unrelated owners, threads, rates, capacities or budgets reject before exchange. These
operations do not implement Editor generation routing, native device migration, a realtime mixer
or audible-host acceptance. The existing C/Zig wire tables remain unchanged.

Return values are `0` success, `-1` invalid arguments, `-2` unavailable output,
`-3` missing assets/stale voice handles/capacity exhaustion. Queries write results
only on success. `is_playing` reports whether a voice still exists (including
paused voices); a completed or stale nonzero ID reports false. Gain range is finite
`0..16`; play bus is music or SFX; the master bus scales both. C callbacks never
return owning pointers. The API is independent of reload migration and disk saves.

Acceptance: `runtime.gameplay_audio` verifies actual PCM samples, resampling,
loop wrapping, completion, stale IDs, master/music/SFX isolation, pause retention,
asset removal residency, WAV validation, capacity limits, invalid gains, stop-all
and output-write failure. Cloud tests do not assert physical audio-device output.

`NexoraTwoDAudioProbe --frames 48000` plays a quiet 440 Hz tone, closes/reopens the default device,
and reports submitted frames. `--expect-unavailable` instead verifies unavailable-output rejection.
The tool always reports `audible_acceptance: NOT VERIFIED`: listen on the target device and retain
that result separately. It links Runtime only and is built in Editor-free Monolithic Shipping.
Linux `twod.audio_device_lifecycle` uses actual ALSA null and missing-device configurations to
verify submission across multiple blocks, reopen, idempotent close and nonzero failure without
an explicit unavailable expectation. It cannot establish Windows runtime or speaker acceptance.

✅ Linux `runtime.gameplay_alsa_lifetime` performs 65 opens per subprocess for null,
missing-device, malformed, absent-file and system-default configurations, both alone and
beside an external ALSA client's live null PCM and retained global configuration reference.
It checks idempotent close, destructor cleanup, a persistent second Nexora owner, unavailable
playback rejection and preservation of the external client's borrowed nodes and output.
System-default availability is observed, not assumed. Only silent frames are submitted.
The same matrix runs under hosted sanitizers without leak suppression; physical audibility
and device recovery still require target-host acceptance.


`runtime.gameplay_audio_queue` executes the actual portable slot owner used by the Windows sink:
four independent submissions without waits, borrowed-input copy lifetime, PCM16 endpoints/clipping,
backpressure, timeout without overwriting pending storage, failed submit/retry, reset and invalid
input. The fake device validates queue ownership/ordering, not Windows driver playback or FPS.

## Bounded PCM and independent voice playback

New registrations use explicit active/live decoded PCM limits, including generations retained by
removed/replaced voices. The original Audio V1 table and accepted buses are unchanged; a separately
negotiated AudioState table adds copied usage, one-shot Voice-bus playback and independent Voice
bus gain. Default PCM residency is now bounded rather than unbounded; projects requiring more
than 64 MiB active/128 MiB live must choose measured limits. WAV decode publishes one moved float
vector rather than making an additional full PCM copy. See [the voice/residency contract](GameplayVoice.md)
for settings, C/Zig compatibility, offline blob loading, subtitle fallback and remaining physical gates.


## Explicit presentation-event consumer

The optional higher-level [AudioPlayback](../AudioPlayback/README.md) owns a separate GameplayAudio
instance behind the existing presentation AudioEngine event/residency authority. It maps named
bus/voice/room gains into private unity-bus mixer voices, reaps natural completion and failed consumed
blocks, and preserves asset-generation/output policies above. It changes no C/Zig table, existing
gameplay owner or native adapter. [CPU composition validation](../../Tests/AudioPlayback/audio-playback-validation.md)
passed ✅ both selected Linux client link modes; physical audibility, streaming audio, realtime DSP and full V2-M9 remain open.


The optional higher-level [MediaDecoder AAC profile](../MediaDecoder/README.md#independent-aac-lc-audio-segments)
returns owning normalized interleaved PCM at its native rate for explicit RegisterPcm consumption.
Runtime gains no decoder dependency. The host still owns sample registration/residency, voice timing,
output lifetime and physical audibility. [HTTP/codec/mixer sample validation](../../Tests/MediaDecoder/audio-decoder-validation.md)
passed ✅ both selected Linux client link modes; no streaming/device A-V clock is introduced.

## Host processor before final clipping

`SetProcessor(processor, context)` adds an optional borrowed C++ host callback, after all actual
voice sums and before final finite validation/clipping and output. It receives mutable interleaved
stereo1..4096 frames at the configured rate. Calls, replacement and teardown require the same owner
thread serialization; it must not throw or reenter. It creates no C/Zig service or second bus/voice
owner. False or any nonfinite resulting sample consumes the mixed interval, disables output and
never invokes the sink; no voice cursor/history is rolled back. With no hook, existing finite PCM
behavior is unchanged. The caller supplies any processor allocation/latency policy.

Processor/context stay with their output owner: ForkForReload does not copy them and SwapReloadMixer
does not exchange them. CloseOutput/replacement/reopen preserve registration, so the borrowed context
must outlive all future Pump calls until explicitly cleared or this mixer dies. The optional
[AudioPlayback DSP chain](../AudioPlayback/README.md#prepared-stereo-dsp-chains) owns its prepared
processor and clears the hook before retiring it. This does not make native submission or the entire
owner-loop mixer realtime-safe; physical audio and full V2-M9 remain open.


## Host voice render coefficients

The C++ `VoiceRender`/`SetVoiceRender` entry copies per-voice stereo-fold,0..1 finite left/right
coefficients and.25..4 finite double playback rate. Unknown voice/wrong thread/invalid coefficients
refuse without changing cursor or settings. Defaults preserve legacy stereo/mono routing and rate;
explicit downmix uses (L+R)/2 before channel coefficients. Cursor advance uses the existing nearest-
neighbor source_rate/output_rate multiplied by the render rate. Pause retains cursor; looping and
natural completion use the adjusted cursor. The complete render value copies with ForkForReload's
voices and swaps with mixer state; output, processor/context and MixedFrames stay with their owners.
The optional [AudioPlayback spatial consumer](../AudioPlayback/README.md#bounded-3d-spatial-voice-profiles)
resolves 3D snapshots into these values. Runtime adds no SDK or reverse dependency and does not
store scene/listener pointers. C/Zig service layouts stay unchanged; C++ clients rebuild.


## Shared borrowed WAV inspection

`Nexora/Runtime/Wave.h` exposes `audio::InspectWave` with immutable borrowed encoded storage and
owning `WavePcmView::CopySamples`. Keep source bytes alive/unchanged while using a view. Metadata
inspection allocates nothing and validates exact RIFF size, padded chunks, unique fmt/data, PCM16
or IEEE float32 mono/stereo,8000..192000Hz and complete aligned frames within caller's≤64MiB limit.
Empty duplicate chunks also reject. CopySamples allocates owning float PCM, admits only finite values
within its explicit positive≤16 bound and does not normalize/resample; allocation exceptions may
propagate. GameplayAudio shares this parser, retains normalized±1 and checks decoded residency
admission **before** copying PCM. Registration publication/error/C/Zig and reload ownership remain
unchanged. Optional AudioPlayback uses an explicit±16 IR bound through Core VFS jobs; Runtime has
no reverse dependency. The shared source is compiled with GameplayAudio even when AudioPlayback is
OFF, and is omitted when Runtime is stripped. Native regression acceptance for this extraction is
accepted ✅364 selected Linux executions at `52207bdd` in manual Action `47481636611`, zero selected
skips/failures/errors; see [IR validation](../../Tests/AudioPlayback/impulse-validation.md).


## Fixed host auxiliary sends

C++ `VoiceSend` stores dry0..1 and four independent finite send0..1 gains on the existing voice;
SetVoiceSend/VoiceSends require the owner thread and valid live identity. Defaults preserve dry audio.
Resolved voice/bus/Master/spatial gain is applied once before dry/send splitting; routing does not
rewind cursors or create voices/references. Four fixed8192-float buffers cost131072bytes per mixer,
separate from decoded residency; only an installed AuxiliaryProcessor clears/accumulates them.
Empty/unhandled sends are silent while explicit dry gain still applies.

`SetAuxiliaryProcessor` borrows a no-throw/non-reentrant synchronous host hook/context. It receives
mutable dry plus four frame-sized send spans after voice mixing and MixedFrames advance, before
master Processor and final finite validation/clipping. Do not retain spans. False consumes mixed
voices, disables output and skips master/sink; nonfinite final output also prevents sink invocation.
Already processed state is never rolled back or replayed; later pipeline stages may not advance.
Voice sends copy/swap on reload, but hook/context/buffers remain output-owned and fork omits the hook.
Close/reopen preserves the hook; explicitly clear it before retiring its context. No C/Zig ABI or new
Runtime dependency is added. Optional AudioPlayback owns bounded prepared room returns through this
hook. [Native auxiliary validation](../../Tests/AudioPlayback/auxiliary-validation.md) passed ✅370 selected
Linux executions at `871185aa` in manual Action `47483695762`, zero selected skips/failures/errors.
