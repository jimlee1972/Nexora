# Presentation audio playback contract

`Nexora::AudioPlayback` optionally composes Runtime's existing `presentation::AudioEngine`,
`ResidencyTracker`, `GameplayAudio` PCM/WAV mixer and `RoomAudioGraph`. Enable
`NEXORA_ENABLE_AUDIO_PLAYBACK=ON` (default OFF). It adds no SDK or reverse Runtime dependency.
Presentation-OFF, headless and Shipping Minimal/Dedicated force it OFF; Shipping Full permits
ON/Monolithic. Source/target omission is checked through configured graphs. This module adds an
explicit host consumer; existing gameplay C/Zig service tables and their owners remain unchanged.

`AudioPlayback` owns both event and PCM voice state and the mixer/output. Construction validates
8000..192000 Hz and1..256 voices; invalid limits throw before an output is opened. All methods,
queries and destruction must be serialized on the construction thread, externally synchronized,
non-reentrant and outside realtime callbacks. Host sinks must consume/copy borrowed interleaved
stereo float samples synchronously, must not throw and must not reenter this owner. Native device
open/write/close can block. This is the existing bounded owner-loop mixer, not a realtime DSP thread.

`RegisterPcm` and `RegisterWave` use GameplayAudio's strict copied PCM/RIFF-WAVE and residency limits;
`GameplayAudio::Limits` controls active/live PCM bytes and registered assets. Defaults remain
64MiB active/128MiB live/256 assets. Replacement/removal never changes already playing sample
versions. Logical ResourceReferences counts active voices for a resource identity, whereas Usage
reports actual active/retired decoded generations/bytes. A registration alone does not create a
voice reference. Removed assets cannot start new voices; existing ones finish on their old PCM.

`Play(AudioEvent, loop)` accepts only already registered resident PCM/WAV. The `streaming` bit
rejects explicitly: no file/network reads, codec jobs or invented streaming capability occur.
Resource zero, unknown buses, invalid gain/name, capacity or unavailable output publish no voice.
A temporary mixer voice is rolled back if event admission fails or throws. Public IDs belong to
AudioEngine; native mixer IDs never escape. Successful IDs are monotonic per owner and never reused;
exhaustion rejects instead of wrapping. Event publication balances residency on allocation failure.

Named bus keys are opaque1..64-byte strings without ASCII controls/DEL, up to64 names including
Master; no key is a path or localization authority. Gains are0..1 for buses and0..16 for event
voices, with0..1 independent attenuation. Actual mixed gain is event×named-bus×Master×attenuation,
with Master applied once for an event routed directly to Master. AudioEngine now follows that same
single-Master rule. `SetVoiceGain`, BusGain and BusCount expose the shared event authority; the
bridge does not create another gain map. Its private mixer's Master/SFX gains remain unity, and
physical voices receive only the already resolved event gain. All voices are recomputed when a bus
changes. Standard allocation exceptions may propagate; impossible private voice-state mismatches
report logic_error rather than silently losing event/mixer synchronization.

`SetPaused` preserves the actual PCM cursor. `SetGain` and `SetAttenuation` affect subsequent blocks.
`SetRoomRoute` immediately samples the existing graph's best multiplicative portal transmission;
it retains no graph/room pointer and does not automatically observe later graph/listener changes.
Source/listener zero rejects, same-room is unity, unreachable rooms mute while retaining the voice.
Hosts explicitly resample routes when moving/changing portals. This is scalar room attenuation,
not spatial panning, HRTF, reverb, occlusion geometry or a second audio graph authority.

`Pump(1..4096)` calls the real GameplayAudio nearest-neighbor/mono-expansion/stereo/gain/clipping
path and synchronous sink. Completed nonlooping mixer voices are then reaped from AudioEngine,
releasing precisely their event references. Reaping also occurs after a failed sink consumed the
block. A failed write disables output; partially advanced/completed voices are never rewound or
replayed on reopen. No output or invalid block size leaves cursor/submission unchanged. Paused or
looping voices remain live until stopped. Stop/StopAll release only this owner's voices; StopAll
is idempotent and destruction stops all before the owned mixer/output is destroyed.

`SetOutput`, `OpenDefaultOutput` and `CloseOutput` delegate to the existing host-sink/Linux ALSA/
Windows waveOut lifecycle, including its private ALSA configurations and bounded owned Windows
buffers. Close/replacement preserves voice positions and references while resetting/dropping any
old queued device copies. Stop/pause/gain changes affect future mixed blocks; already submitted
copies may remain audible until consumed or output is closed. Sink/context lifetime must cover
all Pump calls before CloseOutput/replacement/destruction.

`SubmittedFrames/Seconds` count successfully accepted sink blocks since construction; failures and
closed/invalid requests never increment them. They are submission diagnostics, not device-consumed
frames, a speaker/audio clock, media PTS or VideoPlayer A/V sync authority. This slice does not wire
streamed video audio into an invented playback clock.

[Native PCM/event/room/lifecycle and optional-profile validation](../../Tests/AudioPlayback/audio-playback-validation.md)
passed ✅ both selected Linux client link modes at `debffdbd`; all four profiles passed nine configured
optional graphs (168 total required executions, zero skips/failures/errors). Cloud sample capture can establish actual mixing/ownership, not physical audibility,
Windows driver behavior, hotplug/recovery, real DSP/spatialization, compressed streaming audio or
full V2-M9 acceptance. No 2D/Editor integration or device acceptance is claimed.
