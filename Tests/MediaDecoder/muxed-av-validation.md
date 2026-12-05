# Multiplexed H264/AAC independent segments

Native acceptance is pending. Expected686 required executions:432 regular(172 client/44 headless per
link mode) plus254 retained focused(52 native*4+23 macOS CPU/offline Metal*2). Both Linux clients
execute the new paired decoder. Four regular profiles select ten actual three-source/SDK/stripping
and no-reverse graphs. Focused Windows/macOS regressions have separate scope. No local native work.
Physical/production/device clocks/live/DRM/arbitrary priming/gapless/full V2-M9 remain open.

## Admission and shared timing

The explicit Av API admits exactly one H264/YUV420P video and one AAC-LC mono/stereo8..48k audio
track, in either order, without extra streams/attached pictures. Existing single-track wrappers
continue rejecting muxed data. It reuses strict bounded fMP4 framing/custom memory AVIO, no URL/path/
nested IO or stream-info probe, existing per-track limits and at most4096 packets per sequential
track pass. Only the selected video track's first packet must be key. Native per-track contexts
close before the next pass; returned vectors own their complete content.

Both emitted native first PTS/time bases determine a common earliest origin at ticket.start.
Video PTS and audio_presentation_time preserve the original relative leading gap. Both owning
track tickets retain the exact original identity/range. Source clocks are bounded to magnitude1e9s;
positive offsets, strictly ordered video and complete PCM plus offset must fit the <=60s catalog
interval, allowing one PCM sample of end rounding. No independent reset-to-zero, silence padding,
trimming, resampling, source-origin reconstruction or automatic device clock occurs. The host owns
actual output scheduling/sample quantization, video resources and old PCM cleanup on seek.

Combined logical output bytes are positive and<=88MiB, additionally bounded by existing64MiB RGBA/
24MiB PCM limits. Video allowance is lowered before decode; audio allowance is lowered to the
remaining bytes before decode. Native parser/codec work, input copies/vector capacity and allocator
memory are additional and not sandboxed. A later track/timing/cancellation failure returns no partial
pair. Standard synchronous allocation exceptions may propagate; worker failure becomes Unavailable.

One copied-input Core job or one unconsumed paired result belongs to AvSegmentDecoder. Cancel or
strictly newer Reset wins before collection, including completed native work. Cancelled work stays
charged until actual terminal collection; stopped-pool submission refusal preserves caller/live
state. Worker closures never capture the owner. Take owns all data after source/owner teardown;
hosts retire jobs before unloading decoder/native libraries. Calls remain caller-thread serialized.
No new module/SDK/transport/Runtime reverse edge/stable C/Zig table/serialized format is introduced.

## Actual selected references

Manual fixture generation uses native libx264/AAC fMP4 with opposite leading track offsets and
opposite stream orders, including video B-frame drain. Independent ffprobe emitted PTS and CLI
RGBA/float PCM references cover every output frame/sample, effective native origin and original
owning tickets. Large ticket clocks and an exact combined-byte bound are required. Unsupported
high-rate audio fails after video decode without partial publication; unsupported video pixel data,
framing/configuration/per-track/combined/timing/cancellation/constructor refusals are required.

Real Core tests cover stopped submission, gated copied input, one charged slot, cancel/reset,
completed-but-uncollected invalidation, Ready/reset fences, recovery and owner teardown, plus a
late native audio failure that publishes neither track.

An actual local HTTP/HLS transport passes initialized muxed bytes to the real paired worker for
both offset directions. Every decoded pixel/sample is compared with independent CLI reference.
A host explicitly starts a real GameplayAudio voice at ceil(native PCM start*sample rate), checks
all captured stereo samples including leading silence and end, and drives the bounded VideoPlayer
CPU resource queue from the mixer's actual MixedFrames sample clock. Queue pressure preserves
caller frames; all native video PTS reach presentation, then seek rejects the old transport ticket
and advances decoder epoch. CPU resource identities are owning RGBA references, not GPU textures
or physical audibility. No automatic audio seek/voice policy is claimed.
