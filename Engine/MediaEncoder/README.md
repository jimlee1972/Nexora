# CPU capture clip encoder

`Nexora::MediaEncoder` is default OFF via `NEXORA_ENABLE_MEDIA_ENCODER`. It depends only on Core
and private system FFmpeg5.1+ (libavformat≥59.27.100, libavcodec≥59.37.100, libavutil≥57.28.100,
libswscale≥6.7.100). Its FFmpeg::CPU target is shared with an enabled MediaDecoder; neither module
depends on the other. Runtime/MediaStreaming acquire no reverse dependency. Explicit headless ON
supports CPU export without Runtime/Renderer/RHI. Shipping Minimal/Dedicated force OFF; Full
supports ON/Monolithic. OFF omits target/source/SDK discovery. Configured profile tests additionally
require `NEXORA_MEDIA_ENCODER_PROFILE_TESTS=ON` or an enabled encoder. The host supplies maintained,
appropriately licensed libraries/codec configuration; engine builds do not bundle codec binaries.

`EncodeCaptureClip` is a synchronous worker API over an owning `CpuCaptureInput`, never a texture,
file or URL. It accepts a nonzero clip/epoch,1..120 fixed-CFR frames at1..60 fps, even16..1920×1080
dimensions, at most10 seconds and64MiB aggregate tightly packed **opaque** RGBA8. Private native
padded RGB/YUV planes protect optimized conversion readers at non-aligned widths. The host supplies
8-bit gamma-encoded RGB suitable for BT709 conversion; transparency, HDR, arbitrary timestamp
gaps, rotation and resampling are outside this profile. Frames have clip-relative timestamps
`index/fps`. An actual software `libx264` encoder uses one codec thread, YUV420P limited-range
BT709 matrix/primaries/transfer, veryfast/CRF18, GOP=fps and at most two B frames; drain is required.
Missing libx264 refuses Unsupported, without fallback to a synthetic/hardware provider.

Optional audio is normalized interleaved finite float PCM in[-1,1], mono/stereo at44100/48000Hz.
Both rate/channels zero requires no PCM. The authored sample-frame count must equal
`video_frames*rate/fps` exactly and be integral. Native software AAC-LC receives planar float
samples with one codec thread,64/128kbps,1024-sample frames and supported small last frames.
No resampler or additional audio SDK is used. Sample index/rate and video index/fps determine
interleaving. MP4 edit lists/native codec metadata carry encoder delay; decoded trailing AAC
padding can remain. Returned audio_sample_frames counts **authored** PCM, not arbitrary decoded
priming/padding. This is not device-clock, gapless editing or arbitrary A/V sync acceptance.

Both codecs drain before the MP4 trailer; output is complete owning bytes and actual encoder
names, or an error with no partial clip. The private seekable AVIO writer checks every write/seek
against a positive caller-lowered limit, at most16MiB. Its32KiB buffer,≤2048 output packets and
≤64KiB extradata per stream are bounded. No nested I/O/open is permitted. Callback allocation
exceptions are caught before crossing C, becoming Unavailable; ordinary synchronous C++ allocation
exceptions elsewhere may propagate. These are logical input/output limits; FFmpeg/x264 internal
buffers/work are additional and not sandboxed or a millisecond/total-memory guarantee.
Cancellation is observed before native work, between frames/packets, through I/O/interrupt checks
and before publication; a running native call is not forcibly interrupted or given a hard deadline.
`EncoderLibraryVersions` reports actual linked avformat/avcodec/avutil/swscale integer versions.

`CaptureClipEncoder` copies validated input into one borrowed Core job. All methods/getters and
destruction are single caller-thread, externally serialized/non-reentrant. Only one active job
(including cancelled work awaiting terminal Collect) or one unconsumed ready clip may exist.
Stopped/rejecting pools preserve input/live state; worker-thread Begin refuses. Collect never
waits; it synchronizes terminal status before reading the owning worker result. Workers capture
input/result/token/limits, never the owner. Native/worker failures expose no partial clip.

Epoch starts at1. Reset requires a strictly newer nonzero epoch, cancels active work and clears
ready output, retaining the active slot until terminal collection. Cancel/reset wins even after
native completion before Collect. Take transfers bytes; externally retained clips are host memory
policy. Destruction requests cancellation without waiting; retire jobs before unloading encoder/
FFmpeg code. Input scanning/copy, native resource retirement and output reclamation still cost
caller time; this is not a lock-free capture callback or realtime device backend.

The host owns device/RenderTarget acquisition, readback/resource lifetime, capture cadence and
clock conversion before constructing CPU input. Runtime's `NEXORA_ENABLE_CAPTURE_ENCODER` still
controls its separate opaque-texture `ICaptureEncoder` interface; it does not enable this SDK.
This module does not implement texture-ID readback, mutate Runtime or transfer large frame objects
per-frame through the Stable ABI. Camera/microphone/platform/hardware encoders and live streaming
remain host/backend work. The stable C ABI is unchanged.

[Actual native/CLI/worker/optional graph validation](../../Tests/MediaEncoder/capture-encoder-validation.md)
passed ✅ at `58b899cb` in [manual Cloud Action 47344933436](https://github.com/jimlee1972/Nexora/actions/runs/47344933436):79 client/38 headless per mode,
234 required executions, zero skips/failures/errors. The
[source-bound receipt](../../Tests/Hardening/capture-encoder-native-acceptance-2026-12-04.json) retains four actual successful jobs,
artifact/SDK identities, full per-test log hashes and independent MP4/pixel/PCM verification.
Physical/non-Linux devices, production codec quality/performance and full V2-M9 remain open.
