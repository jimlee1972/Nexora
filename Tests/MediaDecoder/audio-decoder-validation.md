# Independent AAC decoding — selected Linux native acceptance ✅

The [decoder contract](../../Engine/MediaDecoder/README.md#independent-aac-lc-audio-segments) adds
real memory-only independent AAC-LC fMP4 decoding with no new FFmpeg libraries. The shared strict
framing/custom-AVIO owner retains existing H264/HTTP regressions and optional stripping graphs.

Manual build fixtures use native FFmpeg AAC encoding plus a separate CLI float32 decode and
ffprobe codec/profile/rate/channel/frame observations. Source PCM has independently authored440Hz
mono/left and997Hz right tones, plus actual encoded overshoot. Tests require:

- `media_decoder.cpu_aac`: every interleaved sample/count against the independent clipped CLI
  reference, mono/stereo at48/44.1kHz, tone/channel order, explicit clipping counts, owning output
  after caller mutation, actual unsupported six-channel/96kHz/H264 streams, video refusal of AAC,
  invalid framing/tickets/limits/duration, output quotas, cancellation and reuse.
- `media_decoder.audio_jobs`: real blocked Core workers, immutable input, single-slot backpressure,
  strictly newer epoch/reset, terminal cancellation precedence, post-completion cancellation,
  nonblocking destruction, retained owning output and native Unsupported error publication.
- `media_decoder.audio_http_mixer`: real loopback HLS/curl/init/media transfer → native AAC worker →
  GameplayAudio registration/voice/PCM capture, comparing every stereo output sample and voice gain.
  Decoder/input/registration retirement cannot invalidate the playing voice; completion emits silence.

The independent-fragment fixture catalog explicitly authors the interval from actual decoded PCM
count; this does not certify arbitrary encoder priming/edit-list origin or gapless A/V playback.
The captured sink is real PCM submission, with no physical audio claim. Normal OFF/headless profiles
retain no decoder sources; configured SDK graphs inspect both Audio.cpp and Decoder.cpp only when ON.

Native acceptance passed ✅ at source `b7c548444804c248bb08bb7fe4520d586309db1a` in manual
[Cloud Action 47301246990](https://github.com/jimlee1972/Nexora/actions/runs/47301246990):65client/27headless per link mode,184 required executions,
zero skips/failures/errors. Both clients passed actual AAC/worker/HTTP/mixer and existing H264/HTTP
regressions; all four passed configured SDK/stripping graphs. Downloaded JSON/JUnit independently
matched exact source/recipe/required names, AAC reference and actual HTTP/mixer output markers,
actual ONNX/FFmpeg/ICU/font SDK identities and actual linked codec/ICU versions.
[PR879](https://github.com/jimlee1972/Nexora/pull/879) merged as `c696bab983c140a0ab1ca55e7568bb72c8f31ee2` with an identical tested tree.
The [durable receipt](../Hardening/aac-decoder-native-acceptance-2026-12-04.json) retains four actual
successful job identities, artifact hashes and evidence hashes. Unselected native GPU/2D matrices
were not executed or claimed. The strict manual cloud recipe requires65client/27headless per link
mode,184 required executions, retaining the earlier178 cases. No local native configure/build,
CTest, codec/fixture generation or engine execution was run. Physical/non-Linux, muxed audio/video,
device A-V clocks, DASH audio adaptation, continuous codec state, live/DRM, production quality/SLO
and full V2-M9 remain open.
