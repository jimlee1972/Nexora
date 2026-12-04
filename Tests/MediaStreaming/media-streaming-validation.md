# Media streaming transport — selected Linux native acceptance ✅

✅ Manual [Cloud Action 47274392323](https://github.com/jimlee1972/Nexora/actions/runs/47274392323) at `c9fb3875da6d092732f43bbfc724b9bde4c0d15b` passed the selected Linux client Modular/Monolithic native case and optional-module stripping. The142-case matrix had zero skips/failures/errors; [source-bound evidence](../Hardening/media-decoder-native-acceptance-2026-12-04.json) retains its exact source/recipe/artifacts. This accepts the bounded VOD reference; production/general media and full V2-M9 remain open.

The optional Runtime adapter implements actual bounded curl transport, restricted VOD HLS fMP4 /
DASH SegmentList catalogs, measured-throughput buffer-aware ABR, cancellable Core jobs and bounded
seek-epoch decoder handoff to the existing VideoPlayer. See the [contract](../../Engine/MediaStreaming/README.md).
The [manual Media Streaming Acceptance](../../.github/workflows/media-streaming.yml) workflow is
an alternative manual entry; default Build does not enable this feature.

✅ These tests passed both selected Linux client link modes:

| CTest | Validated evidence |
| --- | --- |
| `media_streaming.policy` | Real curl factory, canonical relative/same-origin URL rules without network requests, insecure schemes/credentials/fragment/port rejection, cancellation before request, cold start/two-sample/buffer/slowdown ABR and invalid sample handling |
| `media_streaming.http_process` | Python independently serves real FFmpeg-produced H.264 fMP4 HLS and DASH lists to a native C++ curl/Core-job client; verifies finite retries, HTTP/body/encoding/redirect rejection, encrypted/foreign/XXE/misaligned manifests, actual throughput, two-ticket pressure, seek/old-ticket/late-job isolation, owner destruction and three-attempt exhaustion |

The process fixture creates four one-second fragments for each of two resolutions/bitrates. Each
successfully handed-off init+fragment pair is written by the C++ consumer and independently checked
by ffprobe for H.264, selected representation dimensions and eight decoded frames. This is actual
encoded payload validation when run, not an SDK-native decoder implementation or GPU display claim.
The VideoPlayer tests deliberately use logical synthetic texture IDs to verify its existing queue/
clock contract; they are not real decoded device textures or A/V synchronization evidence.

The server injects one transient 503 plus an always-failing endpoint; redirect targets are never
followed. Temporary fixture storage and HTTP threads/processes drain explicitly with deadlines.
Missing ffmpeg/ffprobe returns skip 77 with a reason; configured native/backend/codec/fixture errors
fail. The manual Linux Action installs actual dependencies, tests Modular and Monolithic builds,
requires exactly both tests without skips, then builds feature-OFF Runtime and checks no module
target remains. It has only workflow_dispatch and no publishing or implicit build trigger.

Static checks performed:

- clang-format dry run for five new C++ files and git diff whitespace checks.
- Read-only `cmake -DROOT=/workspace/Nexora -P Tools/Build/ValidateModuleGraph.cmake`: 36 modules, no cycles.
- Python AST parsing of HTTP fixture and both embedded Action checks; workflow YAML/manual-only entry.
- Changed local Markdown targets and root README preservation.

Further acceptance remains for cross-platform/native texture/audio/device paths, live/DRM/general
DASH/HLS profiles, production deployment/quality and long-run SLO. The subsequent
[actual CPU decoder/HTTP composition](../MediaDecoder/media-decoder-validation.md) accepts only its
independent H264/RGBA/PTS profile, not GPU textures or audible output. This file never authorizes
a local build/test or automatic workflow dispatch.
