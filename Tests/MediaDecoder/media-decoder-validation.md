# CPU fMP4 H264 decoder — selected Linux native acceptance ✅

The optional [MediaDecoder module](../../Engine/MediaDecoder/README.md) decodes actual independent
video-only fMP4/H264 into owned RGBA/PTS, directly and through bounded Core jobs. It keeps Runtime/
MediaStreaming independent and strips all FFmpeg SDK discovery when disabled.

`media_decoder.cpu_h264` uses actual libx264 B-frame fixtures generated only in manual builds.
A separate ffprobe requires two64×48 fragments with eight actual frames each and B-frame capability;
a separate ffmpeg CLI decode retains independent RGBA reference files. C++ calls the real software
libraries, checks every pixel against both an independently positioned moving marker/red background/opaque alpha and CLI bytes, requires all flush frames,
and checks normalized eighth-second timestamps including a different catalog origin. Native component
versions are printed for SDK receipt comparison. Truncated/invalid boxes, ticket/time/dimension/frame/
RGBA quotas, actual unsupported H264 YUV444P and pre-cancellation return no partial output; valid later calls recover.

`media_decoder.jobs` blocks a real Core worker, proving nonwaiting Begin/Collect/destruction,
one active/ready slot, queued cancellation, strict reset epochs, retained cancelled slots, stopped-pool
retry, immutable input snapshots, ready backpressure, post-completion cancellation and owning output
survival. It does not claim forced interruption inside a native codec call.

`media_decoder.http_pipeline` runs an independent Python loopback HTTP server and actual C++ curl
manifest/download jobs for HLS and DASH. Downloaded initialized fragments enter real decoder jobs,
then an explicit owning CPU resource table and the existing StreamingSession/VideoPlayer timing
contract. Exact16-frame totals, player queue pressure/retry, catalog interval/clock presentation,
Finish and old-ticket/pre-seek/new-epoch gates are checked. No GPU texture or device audio is inferred.

The explicit `NEXORA_MEDIA_DECODER_PROFILE_TESTS` cloud opt-in enables the SDK graph gate in
headless; normal default-OFF tests do not find or require FFmpeg.
`build.media_decoder_profiles` checks ten actual configured File API/source graphs: default OFF,
ON Modular/Monolithic, explicit OFF, missing transport, transport alone, Shipping Minimal/Full/
Dedicated and headless. It requires feature/cache/source stripping, codec SDK isolation, expected
linkage and no reverse MediaStreaming/Runtime dependency.

The recipe now requires48 client/23 headless cases per link mode (142 required executions).
✅ Manual [Cloud Action 47274392323](https://github.com/jimlee1972/Nexora/actions/runs/47274392323) passed at source `c9fb3875da6d092732f43bbfc724b9bde4c0d15b`:
Linux Development client/headless × Modular/Monolithic,48 +48 +23 +23 =142 required executions,
zero skips/failures/errors. Actual H264/B-frame moving-marker pixels/PTS, quota/worker cases and
HTTP HLS/DASH→CPU resources→VideoPlayer timing/seek passed both client link modes; all four profiles
passed ten configured optional graphs. Downloaded JSON/JUnit matched exact source/recipe/names,
ONNX SDK receipts and client stripping. Each FFmpeg SDK receipt retained actual component versions/
library hashes; both actual CPU test process version lines matched their SDK receipts.
The unselected 2D diagnostics job was skipped. [PR869](https://github.com/jimlee1972/Nexora/pull/869)
merged as `8d745eb818452d4762843636f3385d04c635a201`, with the identical tested tree.
The [durable source-bound receipt](../Hardening/media-decoder-native-acceptance-2026-12-04.json)
retains artifacts/SDK identities/evidence hashes; earlier [132-case acceptance](../Hardening/motion-matching-native-acceptance-2026-12-04.json)
retains its original source/recipe. No local configure/build/CTest, FFmpeg/ffprobe or codec execution
is run. Codec libraries come from the selected cloud SDK with component version/library SHA256
receipts; no native binaries or generated media are committed. Hardware textures/display/audio,
GPU/mobile/platform, production/live/DRM/codec quality and full V2-M9 remain open.
