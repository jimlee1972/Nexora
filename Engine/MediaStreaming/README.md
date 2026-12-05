# HLS / DASH VOD transport contract

`NexoraMediaStreaming` is optional (`NEXORA_ENABLE_MEDIA_STREAMING=OFF` by default), depends only
on Runtime, and requires client Runtime Presentation plus libcurl ≥7.85 and LibXml2 ≥2.9. Native
packages/targets and the feature are declared in modules.json. No reverse Runtime dependency is
added. Disabled/headless builds do not add/find/link this module; explicitly enabling it without
client Presentation rejects. It does not require a rendering surface or perform device I/O.

✅ Selected Linux native policy and real HTTP/FFmpeg/ffprobe tests plus optional stripping passed
both client link modes in [Cloud Action 47274392323](https://github.com/jimlee1972/Nexora/actions/runs/47274392323)
at `c9fb3875`. See [source-bound validation](../../Tests/MediaStreaming/media-streaming-validation.md).
The focused [Media Streaming Action](../../.github/workflows/media-streaming.yml) remains a manual
alternative. Ordinary default-OFF Build cannot certify the enabled backend. Device audio/textures,
production delivery and full V2-M9 remain open; optional CPU decode is scoped separately below.

## HTTP ownership and limits

`HttpClient::Create` initializes the XML parser once and owns a libcurl global-initialization lease;
the backend requires libcurl's threadsafe-global capability. Clients are shared const owners and
independent Get/Resolve calls may run concurrently; jobs retain their own client reference. Destroy
all requests before unloading the module/native libraries, and do not call global native cleanup
from another host while any user is active. XML global cleanup is intentionally left to process
ownership. Allocation exceptions propagate; native transport rejection returns no Transfer.

`Resolve` accepts bounded printable ASCII URLs (≤2,048 bytes), no user/password, fragment or IPv6
zone. HTTPS bootstrap hosts are explicitly supplied by the application. HTTP requires an explicit
loopback opt-in and exactly 127.0.0.1/::1. References use libcurl's URL parser and remain on the base
scheme/host/effective-port origin; relative paths resolve against the containing manifest URL.
Cross-origin variants, initialization, segments and scheme downgrade reject. Catalog URLs must be
canonical owning strings. Queries are supported but never logged by the adapter; credential/header
provisioning, URL refresh and deployment allowlists are host responsibilities.

Each synchronous worker `Get` owns a fresh curl handle, verifies TLS peer/hostname, disables ambient
proxies/redirects and requests identity encoding without content decompression. Encoded responses,
non-200 responses, cancellation and partial/oversized responses publish nothing. Header bytes cap at
32 KiB; manifests at 256 KiB, initialization at 1 MiB and a media segment at 8 MiB. Callback exceptions
are contained before crossing C callbacks. Connect/total deadlines are 3/10 seconds per request;
cancellation is cooperative through curl progress/body callbacks and native DNS/TLS behavior still
applies. No cookies, disk cache, ambient auth, background worker or silent plaintext fallback is added.
Actual transfer duration comes from CURLINFO_TOTAL_TIME_T; it is not a simulated bandwidth value.
Do not call Get or LoadCatalog on a render/gameplay tick.

## Supported manifest profiles

HLS accepts an EXT M3U master with 1..4 bandwidth variants and fMP4 VOD media playlists. Media
requires version 7..10, target duration 1..60, a single MAP initialization URI, 1..128 EXTINF/URI pairs
and ENDLIST. Optional initial media sequence is bounded/nonwrapping; playlist-type VOD and independent
segment metadata are accepted. Master bandwidth (≤1 Gbit/s), codecs, resolution, frame-rate and
average-bandwidth metadata are accepted; ABR uses peak bandwidth. Segment durations are positive,
≤60 s and no greater than target duration. Discontinuities, keys/DRM, byte ranges, external audio,
subtitles, live/event playlists and unknown EXT features reject rather than pretending support.
Variants must have matching sequence/timing/count boundaries. Codecs/independent decoding still need
the actual decoder; this parser does not certify media bits or encoder alignment from declarations.

DASH accepts static MPD in the DASH namespace, one zero-based Period, one video/mp4 AdaptationSet,
1..4 Representations and an explicit per-representation SegmentList with Initialization and up to
128 SegmentURL entries. Constant duration/timescale (≤1e6) must give ≤60-s segments. Optional MPD/
Period duration must equal that complete zero-based list. Initialization and segment URLs resolve
against the MPD itself. BaseURL/xml:base, templates/timelines, ranges/indexes, presentation-time offset,
multi-period/audio, ContentProtection and dynamic features are unsupported. Entity/DOCTYPE documents,
non-element/foreign children and mismatched namespaces reject; parsing uses NONET, no DTD/entity
substitution/HUGE/XInclude. Filesystem/network entity resolution is not a transport fallback.
Metadata not used by this explicit list profile does not create timing/decoder capabilities.

Both profiles sort variants by strictly increasing bandwidth and reject duplicate IDs/bitrates,
unbounded counts, invalid/nonfinite/gapped timelines, cross-origin or unequal segment boundaries.
This is a bounded VOD reference, not a full HLS/DASH specification implementation. Catalog setup
and validation allocate/copy/parse a bounded manifest set; one loader can fetch master plus four
playlists sequentially, so its total latency can exceed one HTTP-request deadline.

## Jobs, ABR, handoff and seek

`ManifestLoader` owns at most one manifest job and one result; Begin copies immutable inputs before
submission, Collect nonblockingly publishes terminal status, and Take transfers an owning catalog.
Cancelled late results never become Ready. A stopped-pool submission exception preserves prior state.
A Ready result must be taken/cancelled before another Begin. Destruction cancels but does not wait;
worker closures own only client/input/result state and never the loader.

`StreamingSession` owns one validated catalog, an existing AdaptiveMediaStream timeline, one active
Core download job, at most two total ready/issued decoder handoffs and one ABR estimator. Each download
fetches the chosen representation's initialization and media bytes together; no cached initialization
can be paired with a different representation. IDs/epochs never wrap. At most two 9-MiB encoded
handoffs (including an active admission slot) belong to the pipeline, plus native/parser/catalog
allocation overhead. Taken payloads retained after Finish are application-owned and outside that bound.

Throughput samples use received initialization+media bytes over their actual combined transfer time.
Finite positive rates up to 10 Gbit/s feed an EWMA (25% new sample); unmeasurable/out-of-profile samples
are ignored. Selection starts at the lowest representation and uses 70% of estimated throughput.
Upswitch needs at least two valid samples and ≥2 s of caller-reported decoded buffer; buffer <0.5 s
forces lowest immediately, and a measured capacity decrease permits immediate downswitch. The host
must provide its real decoded-buffer duration, not elapsed download time. There is no independent
playback clock or autonomous fabricated buffer estimate.

Dispatch/Collect share a monotonically clamped caller millisecond clock. Per-segment failure permits
three total attempts, with 200/400-ms backoff and lowest-variant retries. A third failure becomes
Failed until explicit valid Seek; there is no unbounded retry loop. Ready prior payloads can still
be drained on failure. Dispatch is nonblocking and rejects work under handoff pressure, active work,
backoff, invalid buffer, exhaustion or Close; native submission exceptions preserve work for retry.
Collect retires only terminal jobs, without waiting or decoding on the owner thread.

TakeReady transfers encoded bytes and a SegmentTicket to the external decoder while retaining a
bounded issued-ticket record. The decoder must demux/decode, normalize PTS against the segment
catalog, allocate/retire real textures and order frames before `SubmitDecoded(ticket_id, player,
frame)`. It may submit multiple in-range frames before Finish releases its ticket. The wrapper rejects
unknown/retired/old-epoch tickets, pre-seek/out-of-segment/nonfinite PTS, then uses the existing
AdaptiveMediaStream → VideoPlayer queue contract. VideoPlayer's sequence/order/capacity and audio-clock
Tick remain authoritative. Rejected frames/textures still belong to the decoder; transport never
invents a texture or decodes audio. Actual codec/audio/hardware texture backends remain separate.

Seek delegates to the existing timeline/player, advances epoch, clears ready/issued records, resets
ABR/retry state, and cancels an active download. Its tracking slot remains until terminal collection;
no replacement job can overtake that stale slot. A future-looking frame from an old ticket is still
rejected even if its PTS would pass VideoPlayer's own seek threshold. Invalid Seek changes nothing.
Close is terminal/idempotent and cancels/drops pending publication; Collect may retire a closed job.
All session/loader APIs are caller-thread-only, non-reentrant. Destruction never waits; hosts retire
pool work before unloading MediaStreaming. Live manifest updates, byte-range caching, DRM, audio,
native codecs, device textures and long-running production SLO remain later gates.


The optional higher-level [MediaDecoder CPU backend](../MediaDecoder/README.md) now consumes owned
initialized fragments through software H264 jobs and returns owning RGBA/PTS. MediaStreaming gains
no reverse codec dependency; transport ticket/epoch/Finish, VideoPlayer capacity/clock and external
texture ownership stay authoritative. ✅ [Native codec/worker/HTTP composition](../../Tests/MediaDecoder/media-decoder-validation.md)
passed both selected Linux client link modes. Device textures/audio, live/DRM and production/full V2-M9 gates remain open.


The optional [AAC decoder](../MediaDecoder/README.md#independent-aac-lc-audio-segments) consumes
independent audio-only fMP4 byte tickets and returns owning normalized PCM; the host explicitly
uses the existing mixer. The transport remains codec-neutral and starts no audio device or clock.
Its ✅ [native worker/HTTP/mixer validation](../../Tests/MediaDecoder/audio-decoder-validation.md) passed
both selected Linux client link modes;
bounded multiplexed A/V is covered below; arbitrary encoder priming/gapless continuity and physical audio remain open.


An explicit higher-level [multiplexed H264/AAC decoder](../MediaDecoder/README.md#explicit-multiplexed-h264aac-segments)
now owns paired software decode and preserves a common emitted native PTS origin for both tracks.
The generic byte/ticket transport and existing single-track decode contracts remain unchanged;
hosts explicitly schedule PCM, supply video resources and coordinate seek/epoch cleanup.
✅ [Paired validation](../../Tests/MediaDecoder/muxed-av-validation.md) passed both Linux client link
modes at `82dd92d0` in [manual Action 47533818002](https://github.com/jimlee1972/Nexora/actions/runs/47533818002), within686 required cloud executions; arbitrary priming/gapless continuity, physical devices and full V2-M9 remain open.
