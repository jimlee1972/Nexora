# Presentation audio playback — selected Linux native acceptance ✅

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
Native validation passed ✅ at source `debffdbd0d956eeccb9aaab91b5e565ebec064e9` in manual
[Cloud Action 47282805815](https://github.com/jimlee1972/Nexora/actions/runs/47282805815):59client/25headless per link mode,168 required executions,
zero skips/failures/errors. Both client modes passed actual PCM event/room/lifecycle and existing
mixer/queue/residency/V1/V2 presentation regressions; all four passed nine configured optional graphs.
Downloaded JSON/JUnit matched exact source/recipe/test names and retained ONNX/FFmpeg/ICU/font identities;
actual linked ICU/codec process versions matched SDK receipts. The unselected 2D job was skipped.
[PR873](https://github.com/jimlee1972/Nexora/pull/873) merged as `c66454c04993bdc344bf61bc5f7bcbfaf915013e` with the identical tested tree.
The [durable receipt](../Hardening/audio-playback-native-acceptance-2026-12-04.json) retains verified
artifact/SDK identities and evidence hashes. Attempt2 retried two installation-only jobs after slow Ubuntu mirror downloads; original successful
client Modular/headless Monolithic executions were retained. The receipt lists actual executed job IDs
rather than new carried success rows; cancelled installation jobs ran no native tests.
The [earlier150-case receipt](../Hardening/paragraph-native-acceptance-2026-12-04.json)
retains its own source/recipe. No local configure/build/CTest/native audio execution occurs.
Physical sound, target driver/device recovery, DSP/spatialization, streaming codecs, production
quality and full V2-M9 remain open.

The current [prepared DSP reference](dsp-validation.md) passed316 required executions at
`a6c051ff` in manual Action47461003127, rerunning these playback/mixer/queue/residency cases with
the actual two-source optional graph and owned preclip processor. The historical168-execution
receipt keeps its original source/scope. Physical audio, general DSP graphs/spatialization and
full V2-M9 remain open.

The current [DSP routing graph reference](dsp-graph-validation.md) passed322 required executions at
`eddb21c5` in manual Action47463745918, rerunning the serial DSP/mixer/reload/queue/residency cases
with the shared prepared kernel and unchanged two-source optional graph. This historical receipt
keeps its original source/scope; physical quality, general authoring/automation/spatialization and
full V2-M9 remain open.
