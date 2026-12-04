# Presentation audio playback — native validation pending

The optional [AudioPlayback module](../../Engine/AudioPlayback/README.md) connects the actual
presentation event/residency owner to the existing GameplayAudio PCM/WAV mixer/output. No new SDK,
C/Zig wire table, default gameplay owner, network/codec path or realtime callback is introduced.

`audio_playback.events` uses independently calculated stereo sample expectations for direct Master
and named Music gains (Master applied once), nearest-neighbor resampling, copied caller input,
active bus/voice changes, pause/resume cursor retention and attenuation. It requires natural completion
and explicit stop to release exactly the matching logical references, stale/monotonic handles,
real stereo loop/replacement/removal generations, output clipping, strict RIFF/WAVE decoding,
voice/bus/key bounds, missing/invalid/streaming admission, unavailable output and invalid blocks.

`audio_playback.rooms_lifecycle` samples the real RoomAudioGraph's competing portal routes and then
destroys the graph before submission. It checks same-room/unreachable routing, invalid state
preservation, repeated close/reopen via a host sink, failed consumed blocks without replay, completed
voice reaping even on failed writes, active/live PCM generation quotas, stop-all and two-owner
resource/output isolation. These tests consume actual mixer samples; they do not fabricate a device
clock or assert audible output. Native ALSA/waveOut adapters are reused without changing their code.

`build.audio_playback_profiles` checks nine configured File API/source graphs: default OFF, enabled
Modular/Monolithic, explicit OFF, Presentation-OFF, Shipping Minimal/Full/Dedicated and headless.
It requires the declared Runtime dependency, no reverse Runtime edge and source/target removal.
Headless remains renderer-free. No additional SDK is required for these graph cases.

The strict manual cloud recipe requires59 client/25 headless cases per link mode (168 executions).
Besides the new cases it retains actual gameplay PCM, queue, residency, V1 presentation and V2
Timeline/UI/audio/media regressions plus the previously accepted text/media/AI/network/toolchain set.
Native validation is pending. The [earlier150-case receipt](../Hardening/paragraph-native-acceptance-2026-12-04.json)
retains its own source/recipe. No local configure/build/CTest/native audio execution occurs.
Physical sound, target driver/device recovery, DSP/spatialization, streaming codecs, production
quality and full V2-M9 remain open.
