# CPU independent fMP4 decoder contract

`Nexora::MediaDecoder` is an optional client composition above MediaStreaming, controlled by
`NEXORA_ENABLE_MEDIA_DECODER=OFF` by default. Explicit ON requires MediaStreaming; missing transport,
headless and Shipping Minimal/Dedicated force OFF. Shipping Full permits ON/Monolithic. OFF omits
the target/source and all codec SDK discovery. Configured SDK tests are additionally opt-in via
`NEXORA_MEDIA_DECODER_PROFILE_TESTS=ON` (or an enabled decoder), so ordinary default-OFF tests
do not require this optional SDK. The cloud headless graph gate explicitly opts in with installed SDKs. MediaStreaming and Runtime gain no reverse dependency.
The module uses real software FFmpeg5.1+ through pkg-config libavformat≥59.27.100/
libavcodec≥59.37.100/libavutil≥57.28.100/libswscale≥6.7.100, declared as FFmpeg::CPU. No codec binaries are downloaded or bundled by the engine.
Hosts supply maintained, appropriately licensed libraries/codec configuration for their distribution.

The independent default-OFF [CPU capture encoder](../MediaEncoder/README.md) reuses FFmpeg::CPU
when both modules are enabled. SDK discovery is guarded by the shared target; this adds no decoder
source/behavior change, transport/Runtime reverse edge or dependency on the encoder. Encoder-only
headless export is Core-only; this decoder retains its existing client/transport strip rules.

`DecodeVideoSegment(encoded, limits, token)` is a synchronous worker API over owning transport
bytes/tickets. It never opens a URL or path. A private bounded seekable AVIO reader combines the
initialization/media input, mov is selected explicitly, nested io_open is refused and an interrupt
callback checks cancellation. Stream-info probing is omitted: the initialization must contain complete
codec parameters. Initial bytes require complete ftyp/moov (optional free); media requires exactly
one moof followed by one mdat (optional styp/sidx/free). At most64 complete top-level boxes per part,
including 64-bit sizes, are accepted; size0, trailing/truncated boxes and other top-level profiles fail.
The transport retains its1MiB initialization/8MiB media bounds. Container framing is not a content
signature or arbitrary MP4 sanitizer.

Only one video stream, independently decodable software H264 with a key first packet, ≤64KiB codec
extradata and positive dimensions/timebase is supported. Width/height are capped at1920×1080 and
frozen through a segment. Each decoded frame must be8-bit planar YUV420P; BT709/BT470BG/SMPTE170M
or unspecified matrices and MPEG/JPEG/unspecified range are accepted. swscale explicitly converts
source range/matrix into tightly packed opaque RGBA8 at unchanged dimensions. Native h264 is selected
by name, uses one codec thread/no hardware context, a pixel cap and strict error recognition.
No GPU textures, HDR/10-bit, other pixel layouts/codecs, rotation/crop application, interlace quality,
multiplexed audio/video, DRM, live stream or cross-segment reference frames are provided by this
video profile. The independent AAC audio profile is specified separately below.

The host must supply independent segments with matching initialization and authored catalog timing.
The first emitted presentation timestamp anchors ticket.start; later best-effort PTS deltas preserve
native B-frame reorder/VFR spacing relative to that origin. This explicit independent-segment profile
does not preserve encoder origin/preroll/edit-list offsets across arbitrary media. PTS must be present,
strictly increasing and representable as increasing finite doubles inside [start,start+duration).
Tickets require nonzero ID/epoch, start0..1e9 and duration1e-6..60s. B-frame drain at end-of-input is
mandatory. The catalog's interval, rather than an invented frame rate or playback clock, bounds output.

Limits admit at most120 frames and64MiB aggregate RGBA per segment; callers may lower positive bounds.
At most4096 packets, one8MiB packet and32KiB AVIO buffer are used by this adapter; input copies,
codec references/parser buffers and native allocations are additional. FFmpeg's internal computation/
allocation is not sandboxed by adapter quotas. Cancellation is checked before native work, through
memory I/O, between packets/frames and before publication; a running codec call is not forcibly
interrupted or given a hard deadline. Keep native libraries maintained and budget trusted workloads.

Success returns a complete owning CpuVideoSegment with the original SegmentTicket and RGBA/PTS
frames. InvalidInput, Container, Unsupported, Codec, Capacity, Cancelled and Unavailable carry no
partial segment. Standard allocation exceptions may propagate. Caller bytes may be released after
a synchronous call; returned frames remain valid independently. DecoderLibraryVersions exposes
actual linked component versions, not a synthetic provider capability claim.

`VideoSegmentDecoder` submits this API to a borrowed Core JobSystem. All methods/getters are
single-caller-thread-only, non-reentrant and externally synchronized. Begin copies bounded immutable
input; only one active job or one ready output may exist. A stopped pool returns false without
consuming caller input or changing live state, permitting retry. Native/worker failure is published
only on terminal Collect. Take transfers the owning output; retaining it outside the owner is a
host memory responsibility. New Begin cannot overtake active/cancelled or unconsumed ready work.

Epoch starts at1, matching StreamingSession. Reset requires a strictly newer nonzero epoch, cancels
active work and clears ready output; an active slot stays until terminal Collect. Begin rejects old
ticket epochs. Cancellation/reset wins even after decode completes before Collect. Cancel clears
ready output and remains retryable. Collect never waits; errors produce no partial publication.
Worker exceptions become Unavailable. Owner destruction requests cancellation without waiting; worker
closures own input/result/token and never this object. Drain/stop pool jobs before unloading decoder/
FFmpeg code. Copy/admission/allocation/native reclamation still cost caller time; this is not a
lock-free or realtime latency guarantee.

The caller coordinates `Reset(session.Epoch())` after a successful StreamingSession Seek, takes
ready encoded data, begins decoding, then consumes owning CPU frames. It must create/retire real
native textures and submit each accepted frame with a globally ordered sequence through
`session.SubmitDecoded(ticket.id, player, frame)`. Pre-seek/old-ticket/range/capacity rejection leaves
texture ownership with the caller. Finish releases the transport issued-ticket record after the
host has handled all frames. VideoPlayer/audio-clock Tick remains authoritative; no second playback
clock or automatic renderer submission is introduced. The native HTTP test uses an explicit owning
CPU resource table for pixel/frame-timing verification, not fabricated GPU texture acceptance.

✅ [Native fixture, worker and HTTP pipeline validation](../../Tests/MediaDecoder/media-decoder-validation.md)
passed both selected Linux client link modes at `c9fb3875`; all four profiles passed
the ten configured SDK/feature graphs (142 total required executions). The manual cloud matrix retains exact SDK component versions/library hashes alongside
JSON/JUnit; CPU tests compare actual linked versions and independent CLI pixels/ffprobe counts.
Physical GPU/texture/display/audio, mobile/platform, production codec quality/SLO and full V2-M9
acceptance remain open.


## Independent AAC-LC audio segments

`Audio.h` adds DecodeAudioSegment over the same copied EncodedSegment/ticket and cancellation token.
Audio and video share the exact strict top-level box checks, bounded custom seekable AVIO and
no-URL/path/nested-open policy. A private native session closes codec/frame/packet before its
format/custom I/O lifetime. Existing H264 behavior and its regressions remain required. FFmpeg5.1
is the minimum SDK for AVChannelLayout; no new library, resampler or hardware SDK is added.

Only one AAC-LC stream with native software `aac` decoding is supported: standard mono/stereo,
8–48kHz, finite planar float32, positive unchanged sample rate/layout, ≤64KiB codec extradata,
≤2048 samples per decoded frame and one codec thread. Other codecs/profiles/layouts, multiplexed
A/V, gap/reorder/rate changes or corrupted frames fail without partial PCM. Initial codec parameters
must include complete AAC AudioSpecificConfig; no stream-info probe runs. MOV sample-entry channel
counts may be unspecified or legacy values: native codec initialization supplies the effective layout,
then every emitted frame must match that admitted layout/rate. All emitted frames drain after end-of-input.

The first emitted timestamp anchors ticket.start. Subsequent source PTS must increase and match
accumulated sample frames within one sample; the complete output must fit the authored ticket
interval within one sample of rounding. Output owns tightly interleaved samples at the unchanged
native rate. Finite overshoot clips to[-1,1] with an explicit clipped_samples count, compatible with
GameplayAudio::RegisterPcm. AudioDecodeLimits may lower rate/channel/sample-frame/byte bounds:
maximums48kHz/two channels/2,880,000 sample frames/24MiB PCM; the existing≤60s ticket,1MiB init,
8MiB media,4096 packets and32KiB AVIO bounds remain. Native FFmpeg internal allocations/work are
additional and are not sandboxed by output quotas. Native calls are not forcibly interrupted.

AudioSegmentDecoder mirrors the video owner's one active job or one unconsumed ready result.
Begin copies bounded immutable input and preserves caller input/live state if the borrowed pool
rejects submission. Collect is nonblocking; Cancel and a strictly newer Reset epoch win even after
native completion before collection. Cancelled work keeps its slot until terminal collection; old
ticket epochs reject. Workers own input/result/token, never the owner. Destruction cancels without
waiting; retire jobs before unloading decoder/FFmpeg code. All public calls/getters/destruction are
single caller-thread, externally serialized/non-reentrant. Allocation and native resource retirement
can cost caller time; there is no realtime or hard deadline claim. Errors expose no partial PCM;
worker exceptions become Unavailable and standard synchronous allocation exceptions may propagate.

Hosts explicitly register owning normalized PCM into the existing GameplayAudio/mixer and own
scheduling, gains, voice/sample generations and output clocks. A captured sink is an actual PCM
consumer, not evidence of physical audibility. No Runtime/MediaStreaming reverse edge is added.
Independent fragments do not claim arbitrary encoder priming/edit-list origin, gapless cross-segment
continuity, audio/video alignment, DASH audio adaptation, live/DRM, device clocks or full V2-M9.
✅ [Actual AAC/worker/HTTP/mixer validation](../../Tests/MediaDecoder/audio-decoder-validation.md)
passed both selected Linux client link modes at `b7c54844`; all four profiles passed configured
SDK/stripping graphs (184 total required executions, zero skips/failures/errors).
Physical/non-Linux and full production V2-M9 remain open.


## Explicit multiplexed H264/AAC segments

Av.h adds DecodeAvSegment and AvSegmentDecoder above the same memory-only input and software
FFmpeg SDK. The existing single-video and single-audio entry points remain strict and still reject
muxed input. The explicit new profile requires exactly one H264 video and one AAC-LC audio stream,
in either stream order, without additional streams/attached pictures. Existing codec/pixel/rate/
channel/extradata/container/packet/frame/PCM/cancellation limits apply independently. The module
now has three sources; optional/headless/Shipping/SDK gates and dependency direction are unchanged.

The bounded worker decodes two sequential memory-only demux passes, selecting one admitted track
per pass, at most4096 total packets each (8192 across both). Both codec contexts close normally;
there is no shared mutable demux cursor or implicit native worker thread. The same immutable
initialized fragment is used for both. No URL/path/nested IO or stream-info probe is introduced.
A complete owning pair publishes only after both decoders and shared timing validate. A failed
second track, cancellation or timing error returns no video-only/audio-only publication. Standard
allocation exceptions may propagate synchronously; worker exceptions become Unavailable.

CpuAvSegment owns CpuVideoSegment and CpuAudioSegment with the exact original ticket identity/range,
plus audio_presentation_time for the first PCM sample. The first emitted native presentation PTS of
each track is measured with its actual stream time base. The earlier emitted PTS maps to ticket.start;
video frame PTS and the separate PCM origin preserve their native relative offset. This uses emitted
MOV/codec presentation time, not packet decode order or independently reset track clocks. Source
clock magnitude must be at most1e9seconds and offsets must fit the <=60s authored ticket. Video PTS
remain strictly increasing inside the interval; complete PCM including its leading offset must end
within the interval plus one sample of rounding. Unrepresentable/out-of-range timing refuses.
There is no offset trimming, silence padding, resampling or fabricated common start. Arbitrary
encoder priming/edit lists, cross-segment gapless continuity and source-origin reconstruction remain
outside this independent-fragment profile.

AvDecodeLimits retains the existing64MiB RGBA/24MiB PCM per-track limits and adds a positive combined
logical output-byte limit, maximum88MiB. Before video allocation its allowance is lowered to that
combined limit; before audio allocation its allowance is lowered to the remaining bytes after
video. No published/candidate content exceeds the combined allowance. Input copies, vector capacity,
codec/parser/native allocation and allocator overhead remain additional; this is not a sandbox or
hard native memory/deadline guarantee. Native calls are not forcibly interrupted.

AvSegmentDecoder owns one copied-input Core job or one unconsumed complete pair. Begin refuses old
epoch/busy/ready/worker-thread admission and preserves caller input/live state on stopped-pool
submission refusal. Collect never waits; cancellation/strictly newer Reset wins even after completion
before collection. Cancelled work keeps its slot until actual terminal collection. Workers capture
only owning input/result/token, never the owner. Take returns owning data through owner/source
teardown. All methods/getters/destruction are externally serialized caller-thread work. Retire jobs
before unloading decoder/native code.

The host explicitly schedules PCM at audio_presentation_time using its real output clock, supplies
CPU/native textures for video, handles sample quantization, and submits video through the existing
transport ticket/VideoPlayer contract. There is no device/audio/video clock or texture invention.
On seek, synchronize the stream/decoder epoch and explicitly stop old PCM voices/retire resources;
transport can reject old video tickets but does not own or automatically cancel caller audio voices.
[Multiplexed A/V validation](../../Tests/MediaDecoder/muxed-av-validation.md) passed ✅686 required
executions at `82dd92d0` in [manual Action 47533818002](https://github.com/jimlee1972/Nexora/actions/runs/47533818002) (432 regular+254 focused), zero selected
skips/failures/errors. Both Linux clients passed independent native PTS/RGBA/PCM, opposite offsets/
orders, limits/late-track failures, Core lifecycle and actual HTTP/VideoPlayer/mixer sample-clock
composition. Four regular profiles passed ten actual three-source/SDK/stripping/no-reverse graphs.
Ten artifact identities and212 canonical hashes(35 AV inputs), plus five control hashes, independently
verified in the [source-bound receipt](../../Tests/Hardening/muxed-av-native-acceptance-2026-12-05.json);
focused Windows/macOS regressions do not execute this new decoder. No new module/SDK, transport/
Runtime reverse edge, stable C/Zig table or wire format change. Public C++ consumers rebuild.
Device/production/DRM/live/gapless quality and full V2-M9 remain open.
