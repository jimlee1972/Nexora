# Presentation audio playback contract

`Nexora::AudioPlayback` optionally composes Runtime's existing `presentation::AudioEngine`,
`ResidencyTracker`, `GameplayAudio` PCM/WAV mixer and `RoomAudioGraph`, plus a borrowed Core
`JobSystem` for explicit asynchronous graph preparation. Runtime/Core dependencies are declared; enable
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

## Prepared stereo DSP chains

`DspChain::Create(rate, nodes, limits)` prepares an owning serial stereo processing graph in this
existing optional module (two sources). It adds no SDK, module, feature or reverse Runtime dependency.
Configuration spans may die immediately; successful preparation owns normalized double coefficients,
state, an8192-double scratch array and copied zeroed delay rings. Standard allocation exceptions may
propagate before publication. `SetDsp` prepares first and only then replaces this playback's hook and
chain; rejection preserves the old chain, its history, output, voices, event/resource and bus authority.
An empty chain passes through with final clipping; ClearDsp removes it. No parameter automation,
branching/mix/send graph, authoring format, reverb, HRTF or spatializer is implied by this serial profile.

Rates are8000..192000 Hz; limits allow1..32 nodes (empty input is valid), up to16MiB aggregate delay
storage (default4MiB, zero explicitly disallows delay). Delay quotas count stereo **double** history,
not normalized PCM float assets, and are separate from GameplayAudio residency. Quotas are per
prepared chain; transactional replacement temporarily retains both old and new chains. Scratch,
compiled nodes, allocator overhead and existing PCM/native memory are additional. Each delay is1..2×rate
sample frames, wet0..1 and nonnegative feedback0..0.95; the output is dry×(1-wet)+oldTap×wet, then the
ring stores dry+oldTap×feedback. Gain is0..16. RBJ low/high-pass and peaking EQ use20..0.45×rate Hz,
Q0.1..20; only peaking admits nonzero EQ gain(-24..24dB). Filters use double transposed direct-form-II
state independently per stereo channel. The linked compressor measures max(abs(L),abs(R)), smooths
that peak with exp(-1/(seconds×rate)), selecting attack when rising and release otherwise, then applies
(envelope/threshold)^(1/ratio-1) above threshold to both channels. Threshold is0.0001..1, ratio1..20,
attack0..2s/release0..10s; zero time is instantaneous. The linked instantaneous limiter applies
min(1,threshold/peak), threshold0.0001..1. No lookahead, true-peak or perceptual/loudness claim is made.

`Process` accepts finite interleaved stereo1..4096 frames. Shape/finite preflight completes before
any sample or DSP-state mutation; rejection preserves both. Valid processing performs no C++ allocation,
locks or IO and calls no host callback. Work is bounded by frames×nodes plus input/output scans; no
hard latency, DSP-thread scheduling or platform realtime certification is claimed. Internal inputs,
filter registers, node outputs and feedback taps saturate to±1,000,000 and magnitudes below1e-30 flush
to zero; final float output clips to[-1,1]. This explicit overdrive policy bounds arithmetic rather
than claiming arbitrary-amplitude linearity or transparent clipping. Double coefficients/state avoid
per-block quantization, and results do not depend on input block partition. Reset clears filter,
envelope and delay history without allocation; graph replacement also begins with fresh history.

AudioPlayback installs its owned chain through GameplayAudio's host-only processor **after** all
voice/bus/room gain sums and **before** the final clip and synchronous native/host sink. Attenuation
can therefore recover over-unity summed input before clipping. DSP tails persist after voices release
their original assets; hosts continue Pump to render tails. Reset/Clear affect DSP history without
rewinding voices or creating references. CloseOutput/SetOutput/reopen preserve DSP state. A failed
sink/processor consumes the mixed interval and DSP history; output disables without increasing
accepted-submission counters or replaying on reopen. Existing pause/stop/gain affects subsequent mix
input; it does not erase a prepared tail unless explicitly reset/cleared. Submission counters remain
unrelated to actual device consumption or A/V clocks.

All configuration, processing, queries and teardown remain externally serialized/non-reentrant on
the owner thread. SetDsp/ClearDsp and native/mixer retirement may allocate/free or block; only the
prepared Process path has the no-allocation/lock/IO contract. The existing Pump owner loop still
retires voices and calls a potentially blocking sink, so it is not upgraded to a realtime callback.
Stable gameplay C/Zig APIs and serialized formats are unchanged; C++ consumers must relink/rebuild.
[Signal, limits and actual mixing validation](../../Tests/AudioPlayback/dsp-validation.md) passed ✅316
required executions at `a6c051ff` in [manual Action 47461003127](https://github.com/jimlee1972/Nexora/actions/runs/47461003127), zero selected skips/failures/errors.
The [source-bound receipt](../../Tests/Hardening/audio-prepared-dsp-native-acceptance-2026-12-05.json) retains four verified ZIP/source/recipe/
JUnit/SDK/proof identities and39 selected hashes, including all ten DSP inputs and nine actual
configured two-source optional/no-reverse/stripping graphs. Physical sound/drivers/quality, general
DSP graph/automation/spatialization and complete V2-M9 remain open.

## Prepared branching and mixing graphs

`DspGraph::Create(rate, nodes, edges, limits)` compiles one owning stereo DAG using the **same**
prepared DSP kernel as the serial chain. Graph calls, queries and destruction require external
serialization and no reentry. Node IDs are unique1..UINT32_MAX-1; reserved source0 is the
external post-mix stereo input and UINT32_MAX is the terminal output. Edges accept finite signed
-16..16 gain, permitting polarity inversion. A direct input→output edge is an explicit dry bypass;
zero-node graphs require that edge. Empty routing, unknown/reserved endpoint use, duplicate endpoint
pairs, self-edges, cycles (even through delays), and nodes not both reachable from input and able
to reach output reject. Zero-gain edges count structurally; no inaudibility optimization is inferred.
Authored node/edge order is arbitrary. Kahn ordering breaks ties by original node ID; each destination's
incoming edges are summed in source-ID order. Shared stateful nodes process **once** per interval,
regardless of fanout. Internal Delay feedback stays its existing bounded node-local operation.

Limits admit up to32 nodes,128 edges and16MiB aggregate double delay history (default4MiB). The
logical scratch allocation is(nodeCount+2)×4096×2×sizeof(double): input, one output per node and the
terminal sum,131072 bytes for bypass through2228224 bytes at32 nodes. Callers may lower node/edge/
delay/scratch quotas within hard caps; node/edge maxima must remain positive. All topology, node
metadata and aggregate quotas validate before allocating prepared DSP state/workspace. Buffers and
compiled coefficients/edge gains are owned, so source spans may be destroyed immediately. Quotas
are per prepared graph; node/vector/allocator overhead, old-plus-new replacement memory and existing
PCM/native storage are additional. Standard preparation allocation exceptions propagate without
publishing a replacement.

`Process` retains the serial finite stereo1..4096-frame preflight and preserves samples/all DSP
history on invalid input. It copies source to owned double scratch, sums incoming weighted buffers,
then processes each compiled node once. Each node/mix boundary retains±1e6 saturation and tiny-value
flush; **only** the final external output clips to[-1,1]. A downstream gain can therefore attenuate
over-unity branches before clipping. Valid processing performs no allocation, locking or IO, calls no host code and takes
O(frames×(nodes+edges)) bounded work. There is no
latency, native scheduler or hard realtime certification. Reset clears all node histories; scratch
need not be cleared because every used interval is overwritten. Canonical schedule and sums retain
exact partition/permutation replay within the tested native build.

`AudioPlayback::SetDspGraph` prepares then switches the existing pre-final-clip hook to its owned
graph, retiring a previous chain/graph only after successful preparation. SetDsp replaces a graph
with a fresh serial chain. ClearDsp/ResetDsp apply to the installed mode; DspNodes/DspDelayBytes report
that mode, DspEdges is zero for serial/off and DspScratchBytes includes the prepared logical scratch
(zero off,65536 for a chain). Voice positions, bus/event/resource authority, tail/failed-consumed-
block/no-replay and output reopen contracts remain unchanged. This is one post-mix stereo source;
named buses are not separately rerouted and no second mixer/voice store is created. All owner calls
remain serialized and non-reentrant. Only prepared processing has the no-allocation/lock/IO contract;
preparation/replacement/retirement and the existing Pump/sink remain owner-loop work.

[Branching/mixing validation](../../Tests/AudioPlayback/dsp-graph-validation.md) passed ✅322 required
executions at `eddb21c5` in [manual Action 47463745918](https://github.com/jimlee1972/Nexora/actions/runs/47463745918), zero selected skips/failures/errors.
The [source-bound receipt](../../Tests/Hardening/audio-dsp-graph-native-acceptance-2026-12-05.json) retains four verified ZIP/source/recipe/
JUnit/SDK/proof identities and40 selected hashes, including11 graph inputs and nine actual two-source
optional/no-reverse/stripping graphs. The optional module still uses two sources and adds no SDK or
reverse dependency. Stable C/Zig APIs and serialized formats stay unchanged; C++ consumers rebuild. Filter/structural automation, multiple external inputs, arbitrary cyclic
feedback, convolution/reverb/spatial/HRTF, realtime scheduling, physical quality and full V2-M9 remain open.

## Sample-accurate graph parameter automation

`DspGraph::Process(stereo, events)` adds block-relative events over the prepared graph; the original
Process(stereo) overload and static fast path remain. Batches contain at most256 events in increasing
(non-decreasing) frame order. Frames are0..blockFrames-1, blockFrames1..4096; simultaneous distinct
targets are valid, but repeated targets on one frame reject. Targets identify a node/parameter with
to=0, or EdgeGain with from=node/to matching an existing route. NodeGain requires a Gain node;
Threshold requires Compressor/Limiter; DelayWet/DelayFeedback require Delay. Existing finite ranges
apply: gain0..16, threshold0.0001..1, wet0..1, feedback0..0.95, signed edge gain-16..16. Wrong kind,
unknown route/node, noncanonical target, invalid enum/range/frame/order/duplicate/quota rejects.
Input finite/shape and the **whole** event batch validate before output, DSP history or ramp mutation.
No structural, filter-coefficient, delay-length, sample-rate or allocation change is automated.

Event values are float inputs evaluated in double parameter state. Ramp length0/1 is an immediate
step before that frame. For N>1 up to1048576 frames, the first affected sample uses
start+(target-start)/N and the Nth uses the exact target. Current parameter values advance once
before processing each sample; unfinished ramps persist through future calls with empty batches.
A replacement event starts from the **last used** value, superseding the previous ramp before its
next advance. Simultaneous distinct events apply together. Scalar processing while controls are
active retains the same canonical graph/kernel; otherwise the original block fast path executes.
ParameterValue/ActiveRamps expose current state. CancelAutomation holds current values without
clearing envelope/filter/delay history; Reset cancels ramps, restores authored node/edge parameters
and clears DSP history. Configuration replacement also starts from newly authored values.

Prepared processing, event preflight, queries/cancellation/reset allocate no C++ memory, lock or IO.
Work includes bounded event-target lookup and same-frame collision checks (≤256 events), plus per-
sample node/edge/ramp traversal; no latency or realtime scheduling guarantee follows. Ramps use a
bounded integer progress ratio rather than accumulating increments. Source events are borrowed only
for the synchronous call; no future event queue, global audio clock, OS callback or Timeline scheduler
is introduced. Hosts map their timeline into each interval and serialize all calls without reentry.

`AudioPlayback::Pump(frames, events)` supports an installed graph and checks the entire batch **before**
consuming any voice cursor. It copies admitted metadata into a fixed256-event owner buffer, exposes
only that call's batch to the existing graph hook and clears its count on return/exception. Empty
batches retain ordinary chain/graph/off behavior; nonempty batches in serial/off mode reject. Missing
output consumes neither controls nor voices. Once mixed, a failed sink consumes ramp/DSP/voice time
without accepted-frame count or replay after reopen. DspParameterValue/DspActiveRamps and
CancelDspAutomation forward only to the installed graph. ResetDsp restores authored control values;
ClearDsp and successful mode replacement retire the old controls. Invalid batches or replacement
preserve current ramps, output, voices and resource authority. The full Pump/sink/retirement remains
owner-loop work; only prepared processing has the no-allocation/lock/IO contract.

[Automation validation](../../Tests/AudioPlayback/dsp-automation-validation.md) passed ✅328 required
executions at `27a15ebe` in [manual Action 47466303712](https://github.com/jimlee1972/Nexora/actions/runs/47466303712), zero selected skips/failures/errors.
The [source-bound receipt](../../Tests/Hardening/audio-dsp-automation-native-acceptance-2026-12-05.json) retains four verified ZIP/source/recipe/
JUnit/SDK/proof identities and41 selected hashes, including12 automation inputs and nine actual
two-source optional/no-reverse/stripping graphs. The optional module adds no SDK or reverse
dependency. Stable C/Zig APIs stay intact; C++ consumers rebuild.
Filter/structural automation, multi-input/Timeline/device clocks, convolution/spatial/HRTF, physical
quality, realtime scheduling and full V2-M9 remain open.


## Runtime Timeline control playback

`Timeline.h` adds `DspTimelinePlayer` to this existing optional module (three implementation
sources, no new SDK/module or reverse dependency). It copies the existing Runtime scalar `Timeline`
and exact track-to-`DspAutomationTarget` identities. Source cursor changes, source destruction and
binding vector edits cannot alter a prepared player; no engine pointers are stored in the clip.
The source cursor is ignored. Standard allocation exceptions during preparation propagate without
publishing a player. All methods/destruction, audio owner access and other controllers are externally
serialized on the owner thread; sinks must not throw or reenter. C++ consumers rebuild, C ABI intact.

Creation accepts8000..192000 Hz, positive duration through86400 seconds,1..64 tracks, up to8192 keys
and1024 keys per track, with positive custom limits no greater than these caps. Every source track
must map exactly once to a unique canonical DSP target. Names are opaque1..128-byte keys without
ASCII controls/DEL. Authored values must fit the existing gain/threshold/wet/feedback/signed-edge
ranges. Target node kind/actual route is checked against the passed audio owner's current graph
before every mix; replacing a graph cannot silently redirect a missing/wrong-kind identity.

A player starts paused at sample zero. `Play`, `Pause`, `Seek(frame)` and loop selection control
only the parameter cursor. Seek does not move PCM voices, clear DSP tails or alter current values;
the next consumed interval establishes the new controls. Nonloop seek to duration stops playback;
loop seek to duration wraps to zero and resets the loop diagnostic. Pause does not implicitly pause
voices pumped by another host controller. Completion refuses Play until seeking earlier.

Each controlled sample uses Runtime `EvaluateAt(track,n/rate)` at the interval end, n=1..ceil(duration×rate),
with time clamped to the authored duration. Preparation locates the first actual sample at-or-after
each key by comparing n/rate, preserving sub-sample keys and held endpoints. Fixed block planning
splits at those boundaries and loop seams; each span emits a first-sample step plus a ramp ending
on the span's final sample. Endpoint values are floats and intermediate DSP ramps are doubles;
partition comparisons allow2e-6 scalar error rather than requiring bitwise equality. Bound ramps
finish within each interval, so pause/end leaves no hidden scheduled curve work. Existing unbound
ramps remain the host's responsibility. Other audio pumps do not advance this player's cursor.

`Pump(audio,1..4096)` preflights rate, output, the entire event batch, current graph and counters.
At most256 events are staged without allocation; dense keys, many tracks or short loops can exceed
that budget. Capacity refuses the whole interval and the host can retry a smaller block. Invalid,
paused, completed, unavailable or capacity results consume no voices or control time. Nonloop final
blocks consume min(requested,remaining) frames, reported explicitly in `DspTimelineStep`.

The C++ `GameplayAudio::MixedFrames` diagnostic increments after actual voice mixing, before processor
or sink failure. Overflow refuses before consumption. Close/reopen preserves it; a reload fork starts
at zero, and swapping mixer state retains it with each output owner. `AudioPlayback` forwards this
counter, SampleRate and read-only graph automation validation. The player commits its staged cursor
only when that same Pump actually mixed the full interval. A failed consumed sink reports
`ConsumedOutputFailure`, advances control time once and never replays the interval after reopen;
SubmittedFrames still counts only successful writes. Neither counter is a physical/device/A-V clock.

Prepared planning uses copied curves, fixed256-event storage and bounded sorting without C++
allocation/locks/IO. Full mixer Pump, voice retirement and sink/device calls retain the existing
owner-loop contract. Hosts own multi-controller coordination, device timing and other media seeks.
Camera/animation/event/nested/section/blend tracks, global A/V clocking, physical quality, realtime
scheduling and full Timeline/V2-M9 acceptance remain open.

[Timeline validation](../../Tests/AudioPlayback/timeline-validation.md) passed ✅334 required
executions at `3dcd2344` in [manual Action 47469623193](https://github.com/jimlee1972/Nexora/actions/runs/47469623193), zero selected skips/failures/errors.
The [source-bound receipt](../../Tests/Hardening/audio-timeline-native-acceptance-2026-12-05.json) retains four verified ZIP/source/recipe/
JUnit/SDK/proof identities and46 selected hashes, including14 Timeline inputs and nine actual
three-source optional/no-reverse/stripping graphs.


## Bounded 3D spatial voice profiles

`Spatial.h` adds pure `ResolveSpatial(listener,emitter)` and copied listener/emitter/mix values,
using Foundation `math::Vector3`. This existing optional module now has four implementation sources;
no SDK, new module, reverse dependency or C ABI change. C++ consumers rebuild. Listener position/
velocity/orientation and emitter position/velocity/orientation are explicit host snapshots in meters
and seconds; no World, transform, physics, room or device pointer is retained or automatically polled.

Default listener +Z forward/+Y up gives +X right. Double intermediates normalize the listener
forward/up and their cross product; nonorthogonal up is projected through that right basis.
Directions must have length at least1e-6, components at most1e6, and normalized forward/up cross
length at least1e-6. Position components are bounded to±1e9; velocity components to±10000; all inputs
must be finite. Sound speed is1..10000 (default343). Coincident positions produce centered pan,
unity distance/cone gain and unity Doppler, after complete metadata validation.

For nonzero listener-to-source unit direction n, pan=clamp(dot(n,right),-1,1); equal-power channel
weights are sqrt((1-pan)/2) and sqrt((1+pan)/2). Reference distance r is.001..1e6, maximum distance
m must be greater than r and at most1e9, rolloff k is0..16. Distance gain is
r/(r+k*(max(distance,r)-r)), with an explicit zero at/beyond m. Full cone angles obey
0≤inner≤outer≤360 degrees; outer gain is0..1. The source-to-listener angle uses the normalized
emitter forward, unity inside inner/2, outer gain at/beyond outer/2 and a linear angle blend between.
Equal inner/outer angles select a hard edge. Defaults360/360/unity are omnidirectional.
Resolved left/right include distance×cone exactly once; attenuation/pan/distance are diagnostic values.

Doppler factor is0..8. Project listener/emitter velocities onto n, multiply by that factor, and clamp
each radial speed to±0.9c. Playback rate is clamp((c+listener_radial)/(c+emitter_radial),.25,4).
Factor zero disables Doppler. Coefficients are held until the host publishes another snapshot;
there is no implied motion integration, control smoothing or speed-of-sound propagation delay.

`SetSpatial(voice,emitter)` copies valid values and immediately resolves against the owned listener.
`SetListener` stages all active spatial voices in fixed256-entry stack storage before publication;
invalid metadata/identities leave every coefficient, cursor and owner snapshot unchanged. Query
`Spatial(voice)` returns the last owning resolved value, or empty for a missing/nonspatial voice;
`Listener()` returns a copy. `ClearSpatial` restores legacy channel routing/rate without seeking.
Stop, natural completion and StopAll retire snapshots with existing voice/residency authority.
All methods/destruction and audio owner access remain externally serialized, non-reentrant owner-loop
work; sinks must not throw or reenter. Resolution/valid snapshot publication allocates no C++ storage,
locks or IO. Full mixer Pump, device writes and retirement retain the existing owner-loop contract.

The existing GameplayAudio C++ `VoiceRender` stores optional stereo-to-mono fold, bounded0..1
channel coefficients and.25..4 cursor rate. Default rendering keeps the previous mono expansion/
stereo samples and rate. Spatial stereo point sources explicitly average (L+R)/2 before both channel
gains; center pan has -3dB per channel. This loses authored stereo width and preserves phase
cancellation by design. The mixer retains nearest-neighbor sample-rate conversion: actual cursor
step is source_rate/output_rate×rate. Pause preserves that cursor, and nonloop completion uses the
adjusted step. Render settings copy/swap with the actual voice on reload; processors, output and
mixed-frame diagnostics retain their existing owner rules. Low-level invalid render values refuse
before cursor/coefficient mutation; no C/Zig service table extension occurs.

Actual preclip mixing composes event/named-bus/Master×the existing manual-or-room scalar×spatial
channel gain, then the shared postmix DSP and final clip. SetRoomRoute still samples its existing
single attenuation authority, replacing SetAttenuation's scalar; it does not multiply a second
hidden room value or update with listener motion. Failed output consumes the pitched voice interval
once; reopen continues without replay. Device/global clocks and Timeline parameter time stay separate.

HRTF/elevation or front/back filtering, convolution/reverb, automatic room/geometric occlusion,
multilistener routing, high-quality pitch resampling, smoothing, physical quality/realtime scheduling
and full V2-M9 remain open. [Spatial validation](../../Tests/AudioPlayback/spatial-validation.md)
passed ✅340 required executions at `afaa251b` in [manual Action 47471545631](https://github.com/jimlee1972/Nexora/actions/runs/47471545631), zero selected
skips/failures/errors. The [source-bound receipt](../../Tests/Hardening/audio-spatial-native-acceptance-2026-12-05.json) retains four verified
ZIP/source/recipe/JUnit/SDK/proof identities and50 selected hashes, including12 spatial inputs and
nine actual four-source optional/no-reverse/stripping graphs.


## Prepared zero-latency impulse convolution

`DspConvolution` extends the existing serial/DAG node variant with an owning mono or independent
stereo impulse response. All C++ DSP consumers rebuild; existing variant alternatives/parameter
numeric values and C/Zig service tables retain their meanings. The optional module has five sources,
including private `Convolution.h/.cpp`; no new SDK/module or reverse dependency is introduced.

Creation requires exact IR sample_rate==processor rate (8000..192000), channels1 or2, a nonempty
complete interleaved impulse of1..65536 frames, every finite coefficient in[-16,16], wet in0..1.
There is no implicit rate conversion, IR normalization, file IO or true cross-channel2×2 convolution.
Mono coefficients apply independently to both input channels; stereo IR channels remain independent.
The prepared owner copies the first64 taps and transforms the remaining64-frame partitions into
128-point complex-double spectra; it retains no caller vector/span. Allocations/preparation can throw
without publishing a replacement. Later source edits/destruction cannot change prepared response.

Each sample combines a direct head FIR with the already prepared tail output at that sample index.
A completed64-frame input interval computes the next tail interval via a frequency-domain delay
line, fixed radix-2 FFT, inverse FFT and overlap-add. The tail's authored64-frame offset absorbs the
FFT block interval, so there is zero added algorithmic latency, including nonaligned/arbitrary
1..4096-frame Process/Pump calls. External block partitioning does not change arithmetic scheduling.
No Process allocation, locks, file/device IO or lazy plan creation occurs. All state/plan/work buffers
are prepared; Reset clears direct/input/spectral/overlap history while preserving IR/FFT plan.

`maximum_convolution_bytes` appends to both DspLimits and DspGraphLimits: default16MiB, absolute64MiB,
aggregate across all nodes. Zero disables convolution while permitting existing nodes. Admission
checks all metadata and aggregate budgets before prepared state/workspace allocation. Payload is
P×128×(channels+2)×sizeof(complex<double>)+10368 bytes on the accepted Linux reference, where
P=ceil(max(IR_frames-64,0)/64). The fixed10368 includes five128-double arrays, two128-complex
work arrays,64-complex twiddles and128-byte reversal entries. Maximum stereo response uses8390784
bytes, mono6295680. This accounts for prepared buffer payload, excluding bounded node/vector/object/
allocator metadata and caller-owned config storage. Delay and graph/chain scratch budgets remain
separate. `ConvolutionBytes()` and AudioPlayback `DspConvolutionBytes()` expose the admitted payload;
no hidden automatic IR cache exists. Existing node/edge/cycle/reachability and frame limits apply.

Wet output is input×(1-wet)+convolution×wet, then the shared per-node±1e6 saturation/tiny flush;
only the final processor output clips to[-1,1]. Tail spectra/overlap use double intermediates with
bounded inputs/coefficients, preserving cancellation until the whole convolution result. This is
not an unbounded linear-overdrive claim. At wet0 history still advances, so later wet control can
reveal the appropriate existing tail. Post-voice completion tail pumping does not retain PCM assets.

Appended `ConvolutionWet` controls use the existing0..1 step/ramp/interruption/cancel/reset machinery,
with canonical node ID/to=0 and exact kind validation. DelayWet remains delay-only. Timeline accepts
ConvolutionWet bindings through the existing sampled player, retaining one curve authority. Reset
restores authored wet and clears the entire convolution history; cancel holds current wet without
clearing history. Shared DAG fanout executes one convolution state once. Successful replacement/clear
retires owned IR/history; invalid graphs/IR/budgets preserve the old owner and voices. Consumed failed
sink intervals advance tail phase once and never replay on reopen, with existing MixedFrames versus
successful SubmittedFrames behavior. Sinks must not throw/reenter. Calls/destruction remain serialized
owner-loop work; only prepared processing has the allocation/lock/IO-free contract.

IR asset cooking/streaming, live IR crossfade, room-derived reverb sends, HRTF datasets/interpolation,
SIMD/longer/nonuniform FFT performance, physical audio quality, realtime scheduling and full V2-M9
remain open. [Convolution validation](../../Tests/AudioPlayback/convolution-validation.md) passed ✅346
required executions at `e4f6d627` in [manual Action 47473740614](https://github.com/jimlee1972/Nexora/actions/runs/47473740614), zero selected skips/failures/errors.
The [source-bound receipt](../../Tests/Hardening/audio-convolution-native-acceptance-2026-12-05.json) retains four verified ZIP/source/recipe/
JUnit/SDK/proof identities and53 selected hashes, including12 convolution inputs and nine actual
five-source optional/no-reverse/stripping graphs. No local native configure/build/CTest executed.


## Core job DSP preparation and owner publication

`Preparation.h` adds `DspPreparationQueue`, borrowing the existing Core JobSystem. The optional
module has six sources and an explicit direct Core dependency; Runtime/Core never depend back on
AudioPlayback. No SDK, private pool, automatic scheduler lifecycle or C ABI change is introduced.
C++ consumers rebuild. The host starts/stops the pool; it must outlive the queue and every submitted
job. Queue calls/queries/destruction are serialized on its construction thread, outside realtime
callbacks, and reject mutating calls from foreign/own-pool worker threads. Audio publication also
requires that audio owner's construction thread. No audio or queue pointer is captured by workers.

`DspGraph::Inspect` and Create share one allocation-free metadata/topology plan. Inspect returns
separate delay/convolution/scratch payload sizes without preparing nodes, allocating, opening output
or modifying caller data. It retains all existing node/edge/IR/rate/budget/cycle/reachability guards.
Submit performs this bounded owner-side inspection and copies the complete graph/IR snapshot; source
vectors may then be edited/destroyed. Preparation allocations/FFT plans run only in the submitted
Core worker. A ticket owns input and result; actual pool worker identity is retained as evidence.

Configuration accepts1..8 outstanding slots, copied payload default16MiB/max64MiB and reserved
prepared payload default64MiB/max256MiB, all positive. Copied payload is node/edge element storage
plus IR float data; prepared reservation sums the shared footprint's three payload categories.
These are per-queue reservations, excluding bounded request/node/vector/allocator/Core metadata,
caller capacity, already adopted audio graphs and final Core closure cleanup. Unapplied Ready
results remain charged; max_pending1 is a single-slot queue and requires apply/cancel before another
admission. Cancelled/stale jobs remain charged until Core terminal status. Collect releases only
terminal discarded work and retains64 bounded terminal receipts; older identities become Unknown.
No unbounded result queue/cache or automatic IR retirement thread is created.

Accepted request IDs increase monotonically per queue, reserve zero and refuse exhaustion. A new
request is copied and accepted by Core before older unpublished requests are marked stale/cancelled.
Invalid/capacity/unavailable submissions preserve the latest request and live audio; they consume
no ID. Collect may independently reclaim terminal discarded reservations. Copy/preparation allocation
exceptions leave unpublished input local; owner-side allocation failure may propagate. A stopped
pool returns Unavailable; worker exceptions/invalid prepared results become Failed via Core status,
with Core's existing diagnostic journal and optional Wait exception capture. Diagnostic counters
saturate rather than wrap. Existing live audio is never changed by Submit/Poll/Wait/Cancel/Collect.

Cancellation is cooperative before and after complete factory preparation; an already running FFT
preparation may finish before cancellation is observed. Results of obsolete/cancelled jobs cannot
publish. Destruction requests cancellation without waiting for workers; owned captures survive as
Core work until terminal cleanup. It does not promise constant-time memory retirement. Poll observes
Core terminal synchronization before reading worker-owned result fields. Wait explicitly blocks on
an accepted handle outside worker/realtime contexts; ordinary Poll/Collect/Apply use Core status
locks. None of these owner control methods is advertised as a realtime callback API.

`ApplyLatest(audio)` publishes only the newest Ready graph. Pending/stale/cancelled/failed/unknown
states leave audio untouched. `AudioPlayback::SetPreparedDspGraph(unique_ptr&)` shares the existing
graph-hook installation and takes the exact prepared state without another factory/FFT, seeking,
voice advancement or resetting controls. Empty, wrong-rate or wrong-owner calls return false and
preserve both the pointer and live audio. Incompatible queue application retains Ready for retry
against a compatible audio owner. Success transfers ownership, retires the previous processor on
the caller thread, records Applied and releases queue reservations. Publication performs no C++
allocation; retirement can free memory. Existing voice/residency, consumed-failure/no-replay, native
output and processor-context lifetimes remain unchanged. Old output continues until explicit apply.

IR file cooking/IO streaming, crossfading live graphs, room-specific sends, HRTF, physical quality,
realtime scheduling and full V2-M9 remain open. [Preparation validation](../../Tests/AudioPlayback/preparation-validation.md)
passed ✅352 required executions at `d80ee0e4` in [manual Action 47476224837](https://github.com/jimlee1972/Nexora/actions/runs/47476224837), zero selected skips/failures/errors.
The [source-bound receipt](../../Tests/Hardening/audio-preparation-native-acceptance-2026-12-05.json) retains four verified ZIP/source/recipe/
JUnit/SDK/proof identities and60 selected hashes, including15 preparation inputs and nine actual
six-source/explicit-Core/no-reverse/stripping graphs. No local native configure/build/CTest executed.


## Live prepared graph crossfade

`SetPreparedDspGraph(graph,fade_frames)` adds an explicit transition overload; the existing one-argument
method remains immediate. `DspPreparationQueue::ApplyLatest(audio,fade_frames)` uses the same handoff;
its original overload remains immediate. The existing optional module has seven sources, including
private `Fade.h/.cpp`, with no SDK/module/Core API/C ABI changes. C++ consumers rebuild.

Zero frames explicitly replaces immediately. Nonzero1..1048576 frames moves the current graph,
serial chain or bypass into one retiring slot and starts the new prepared graph at its exact owned
state. Invalid frame count, empty pointer, rate/owner mismatch or an already active nonzero fade
preserves the prepared pointer, live processors, histories and fade time. The old/new per-processor
budgets remain independent: at most two admitted processor states plus fixed32768-byte float copy
storage belong to one transition. Overlapping fades refuse before taking a third state. Prepared
queue application reports Incompatible for active-fade/rate/owner refusal and retains Ready for
retry; oversized queue fades return Invalid. No unbounded transition/retirement chain is created.

Both processors consume the same raw mixer samples. Each returns its existing normalized[-1,1]
output; source bypass uses its legacy final clamp. At fade sample k (zero-based), output is
(1-(k+1)/N)×old+(k+1)/N×new, evaluated in double then converted to float. A one-frame fade is entirely
new on that sample; the Nth sample and later samples use the new result exactly. Linear weights
preserve identical normalized signals, with no equal-power correlated boost. Individual processors
still apply their documented clipping, so this is not an unbounded linear-overdrive transfer claim.
Block partitioning does not alter either processor schedule or fade weights.

Only the retiring prefix min(frames,remaining) is copied into the owner's fixed buffer and processed
by the old graph/chain; the new graph consumes the full interval. Current control events validate
before mixer consumption and apply only to the installed new graph. The retiring graph receives no
new events, retaining its existing parameters/ongoing ramps and sample history. Queries/cancel refer
to the installed processor. No old state advances after its final fade sample. A completed transition
retains ownership until the mixer/sink Pump returns, then the existing owner cleanup scope releases
it, including failed consumed writes and return/exception cleanup. Processor callbacks allocate no
C++ storage, take no locks/IO and do not free retiring processors. Full Pump/output/retirement remains
owner-loop work, with externally serialized construction-thread calls and non-reentrant/nonthrowing
sinks; no realtime scheduling claim is made.

Fade progress follows mixed DSP intervals rather than successfully submitted/device frames or voice
cursor time. Paused/completed sources still permit tail/fade advancement; missing output and invalid
shapes/events advance neither state. A failed consumed sink advances the fade once and reopens at
the next phase without replay. Natural voice/residency cleanup is independent of old convolution
tails. ClearDsp, ResetDsp and successful serial replacement explicitly drop the retiring state;
Reset then resets only the installed processor. Valid zero-frame replacement cancels an active fade.
Invalid replacement leaves it intact. Graph replacement/crossfade never seeks or restarts voices.

`FadeInfo()` returns frames/elapsed/source plus retiring node/delay/convolution/scratch payloads.
Installed DspNodes/DelayBytes/ConvolutionBytes/ScratchBytes keep their existing current-only meanings.
The separate copy-buffer scratch is32768 bytes even when inactive, since the owner retains fixed
storage. Completed/cleared transitions report no retiring payload. These queries expose payloads,
not allocator metadata, and permit the host to account for both admitted states during transitions.

IR IO/asset streaming, room-specific sends, HRTF, physical audio quality, realtime scheduling and
full V2-M9 remain open. [Fade validation](../../Tests/AudioPlayback/fade-validation.md) passed ✅358
required executions at `dc639925` in [manual Action 47478652446](https://github.com/jimlee1972/Nexora/actions/runs/47478652446), zero selected skips/failures/errors.
The [source-bound receipt](../../Tests/Hardening/audio-fade-native-acceptance-2026-12-05.json) retains four verified ZIP/source/recipe/
JUnit/SDK/proof identities and63 selected hashes, including13 fade inputs and nine actual
seven-source/explicit-Core/no-reverse/stripping graphs. No local native configure/build/CTest executed.


## Bounded WAV impulse assets through Core VFS jobs

`DecodeImpulseWave` and `ReadImpulseWave` produce owning exact-rate `DspConvolution` configurations.
They share Runtime's borrowed `InspectWave` metadata/owning `CopySamples` parser with GameplayAudio;
no codec SDK, second WAV parser, module or dependency is introduced. PCM16 and IEEE float32 RIFF-WAVE,
mono or independent stereo,8000..192000Hz are supported. IR coefficients are finite±16 without
normalization or resampling; wet is0..1. Frame/channel admission precedes sample allocation: default
maximum65536 frames/two channels, callers may lower either. Encoded input defaults1MiB with hard4MiB
cap (minimum44bytes); paths are1..1024bytes without ASCII controls/DEL, then Core owns virtual-path,
mount/traversal/symlink validation. Unknown padded chunks/order are supported; duplicate fmt/data,
truncation, malformed alignment/rate/length, partial frames and nonfinite/out-of-range samples reject.

`ReadImpulseWave` performs one owning `VFS.ReadRange(path,0,encodedLimit+1)` snapshot, never a full-file
read/map or metadata-then-read allocation. The extra byte detects oversized content even if files
change. Read/decode are synchronous utilities and may allocate/block/throw; cancellation is checked
before/after read and decode and before graph creation. Unsupported rate never resamples. Errors
separate invalid request/path, missing/IO file, capacity, unsupported rate, invalid WAV and cancelled.

`DspPreparationQueue::SubmitImpulse(files, request)` copies only the bounded URI/options and borrows
Core VFS/pool; both services must outlive all submitted jobs, including after queue destruction. It
runs read→decode→FFT preparation in one existing Core job; no IO/decode/FFT occurs on submission or
application. No worker captures a queue/audio pointer. Mount/file contents resolve at worker read,
so submission does not pin a file generation. Completed owning graph/IR survives file removal/unmount.
Explicit owner `ApplyLatest` (immediate or existing bounded fade) is the only publication authority.
Invalid/missing/cancelled/failed/stale work never touches output, voice cursors or current DSP.

Allocation-free `InspectImpulseRequest` reserves worst-case encodedLimit+1, decoded float capacity,
URI and logical node/edge bytes in the existing input ledger, and maximum IR payload plus one-node
scratch in the prepared ledger. `DspConvolutionPayloadBytes` uses the same exact FFT sizing authority
as preparation. Reservations are conservative even for tiny files, not live heap measurements;
Core closure/control blocks, object/allocator overhead and replacement overlap are additional.
Existing eight outstanding slots, latest-only Core-accepted supersession, cooperative cancellation,
terminal cleanup and64 receipts apply across both submission modes. Unapplied Ready stays charged;
stale/cancelled work stays charged until terminal. Core terminal synchronization publishes detailed
`impulse_error`; Pending exposes None and history preserves terminal errors. Core/allocation exceptions
map through existing Failed handling, with None if no specific read/decode error was reached.

[Decode, VFS and real Core-job/mixer validation](../../Tests/AudioPlayback/impulse-validation.md)
passed ✅364 required executions at `52207bdd` in [manual Action 47481636611](https://github.com/jimlee1972/Nexora/actions/runs/47481636611), zero selected
skips/failures/errors. The [source-bound receipt](../../Tests/Hardening/audio-impulse-native-acceptance-2026-12-05.json) retains four verified
ZIP/source/recipe/JUnit/SDK/proof identities and71 selected hashes, including19 IR inputs and nine
actual eight-source/explicit-Core/no-reverse/stripping graphs with shared Runtime WAV source proof. This bounded whole-IR load does not implement progressive
long-IR streaming, room sends, HRTF, realtime/latency guarantees, physical quality or full V2-M9.
C++ consumers rebuild; stable gameplay C/Zig tables and serialized formats are unchanged.


## Four auxiliary room-send returns

The existing optional AudioPlayback module owns up to four independent prepared stereo return graphs.
`SetVoiceSend(voice, GameplayAudio::VoiceSend)` copies dry0..1 and four send0..1 gains into the **same**
Runtime voice. Defaults dry1/sends0 preserve legacy mixing. Existing event×bus×Master×attenuation
and spatial channel/rate coefficients apply before this split, so `SetRoomRoute` uses its existing
single sampled portal authority for dry **and** wet. Send gains never implicitly reduce dry. Hosts
assign room IR/graphs to slots0..3; no geometry/room-ID map, bus hierarchy or second voice store is
introduced. VoiceSends queries this same Runtime metadata; invalid/missing/wrong-owner calls refuse
without changing route or cursor. Pause stops source input; existing return histories keep advancing.

Runtime's four fixed8192-float send buffers cost131072bytes per mixer, separate from PCM residency
and DSP scratch. Buffers are cleared and accumulated only when the auxiliary host hook is installed;
AudioPlayback installs that hook only while a return graph exists. A route to an empty slot is silent;
its dry setting remains explicit. The auxiliary hook receives borrowed dry/sends after voice sums
and MixedFrames advance, before the existing master processor and final clipping. It must not throw,
reenter or retain spans. Hook/context stay with the output owner on reload; voice send metadata
copies/swaps with voices. Native device/output behavior and stable gameplay C/Zig tables do not change.

`SetPreparedAuxiliaryGraph(slot, unique_ptr&)` transfers exact owning state, checks owner/rate/slot and
aggregate quotas before taking the pointer, and does no FFT or file IO. Failure preserves both
owners/histories; standard preparation exceptions happen before publication. At most four graphs
are installed, up to128 total nodes. Rack-wide limits are16MiB delay,64MiB convolution and8912896bytes
logical scratch (four maximum graph scratch buffers), additional to fixed send storage, master/fading
processors, queued jobs, object/allocator overhead and old-plus-new caller replacement overlap.
Per-graph existing limits also apply; rack quotas count installed state, not peak process memory.

`DspPreparationQueue::ApplyLatestAuxiliary(audio, slot)` publishes the same newest Ready graph/IR
result into a return instead of master. Invalid slots preserve Ready, owner/rate/aggregate refusal is
Incompatible/retryable, and successful transfer releases existing reservation/history like master
apply. The queue has one latest authority across both destinations, not separate request channels.
Whole IR file loads use existing VFS/Core worker contracts and survive file unmount before apply.
The legacy two-argument installation replaces immediately; the explicit fade overload below keeps
both states through a bounded transition without migrating histories.

Each active graph processes its entire send interval in ascending slot order, including zero input
and return gain0, preserving tail phase. Each return retains DspGraph's normalized[-1,1] output,
then `SetAuxiliaryReturnGain`0..16 scales it into un-clipped dry before **master** DSP/final clipping.
No return feeds another return and there is no implicit dry edge for absent graphs. Prepared callback
processing has no allocation, locks, IO or retirement. The complete owner-loop Pump still reaps voices,
submits to a possibly blocking sink and is not a realtime callback. Invalid Pump admission consumes
nothing; after mixing, auxiliary/master/sink failure consumes its processed interval without replay
or rollback, disables output and reaps completed voices. Later unprocessed stages need not advance.

ClearAuxiliaryGraph drops that slot's state outside processing; ResetAuxiliaryGraph restores its
existing graph's authored state/history. Both preserve send routes/return gain. ClearDsp/ResetDsp
apply only to master and preserve independent returns. Output close/reopen also preserves returns;
Stop/StopAll/asset removal do not erase tails. AuxiliaryUsage reports installed graph/node/payload/
scratch including retiring return graphs, plus constant send/fade storage; master and queued memory
remain separate. New APIs require owner-thread
serialization; C++ consumers rebuild. No new module, SDK or reverse dependency is added (nine sources).

[Four-send scalar, limits and actual Core/VFS/IR mixing validation](../../Tests/AudioPlayback/auxiliary-validation.md)
passed ✅370 required executions at `871185aa` in [manual Action 47483695762](https://github.com/jimlee1972/Nexora/actions/runs/47483695762), zero selected
skips/failures/errors. The [source-bound receipt](../../Tests/Hardening/audio-auxiliary-native-acceptance-2026-12-05.json) retains four verified
ZIP/source/recipe/JUnit/SDK/proof identities and74 selected hashes, including16 auxiliary inputs and nine
actual nine-source/explicit-Core/no-reverse/stripping graphs. HRTF, progressive IR/audio streaming,
physical acoustic quality, latency/realtime scheduling, scene integration and full V2-M9 remain open.


## Independent auxiliary return crossfades

SetPreparedAuxiliaryGraph(slot, prepared, frames) adds a per-slot1..1048576-frame transition; zero
retains the immediate replacement policy. Both graphs consume the same send samples while their
independent histories advance; only the old prefix through fade completion is processed. The first
blended sample uses alpha1/N and the Nth is exactly the new graph. Each graph normalizes output
before interpolation, then return gain adds wet into un-clipped dry, before master DSP/final clipping.
An empty slot uses explicit DspFadeSource::Silence; master no-processor transitions keep Bypass.
Return gain0, paused/stopped voices and zero input still advance fade/tail time on accepted mixing.
There is no graph history/tail migration, implicit scene mapping or additional audio clock.

Four slots can fade independently, with one current and at most one retiring graph each. Positive
requests while that slot is busy refuse before pointer transfer; other slots remain independent.
Immediate install, ResetAuxiliaryGraph and ClearAuxiliaryGraph cancel that slot's fade outside
processing. Reset preserves/reinitializes the current graph; Clear drops both. Routes/return gains
persist. Master reset/clear do not affect return fades; return controls do not affect master.
Invalid slot/rate/thread/count or insufficient aggregate capacity preserves pointer and live state.
PreparationQueue.ApplyLatestAuxiliary(audio, slot, frames) uses the same newest Ready authority:
invalid slot/count is Invalid without collecting; busy/rate/peak quota refusal is Incompatible and
keeps Ready/reservation for retry. Existing two-argument queue/install symbols retain immediate use.

AuxiliaryUsage.graphs counts installed current graphs (maximum4), retiring_graphs counts held old
graphs (maximum4); nodes/delay/convolution/scratch include current plus retiring states. Peak totals
must fit128 nodes,16MiB delay,64MiB convolution and8912896bytes graph scratch, including old storage
until actual retirement. Candidate/prepared/queued/master/allocator/native memory is separate.
Each slot has one fixed32768-byte prefix buffer,131072bytes total reported as fade_scratch_bytes;
this is separate from graph scratch and the existing131072-byte send buffers. The nine-source
optional module, Core prerequisite and no reverse Runtime edge remain unchanged.

AuxiliaryFadeInfo(slot) exposes frames/elapsed/source and old node/payload amounts; invalid slots
return an empty record. Completed old states stay alive through mixer and sink return. Pump owner
cleanup then releases them, including a completed consumed block whose sink failed. Mixing a failed
consumed interval is never replayed; closed/unaccepted/invalid intervals do not advance. Earlier
processed slots can advance when later stages fail; unprocessed slots need not. Reset/clear/reopen
remain explicit. Callback processing allocates/retires nothing, but the owner Pump includes cleanup,
voice reaping and a possibly blocking sink and has no realtime/latency guarantee.

All APIs remain construction-thread serialized and non-reentrant. No new module/SDK, Runtime mixer
hook ownership, stable C/Zig table, serialized graph or physical device behavior changes. C++ clients
rebuild for the additive enum/fields/APIs. [Auxiliary fade validation](../../Tests/AudioPlayback/auxiliary-fade-validation.md)
passed ✅678 required executions at `107fb2a5` in [manual Action 47528971523](https://github.com/jimlee1972/Nexora/actions/runs/47528971523)
(424 regular+254 retained focused), zero selected skips/failures/errors. Both Linux clients passed
actual return fading/peak quotas/deferred retirement and Core/VFS/IR recovery. Four regular profiles
retained nine actual nine-source graphs. Ten artifact identities and187 canonical source hashes
(28 fade inputs), plus five build/control source hashes, independently verified in the [source-bound receipt](../../Tests/Hardening/auxiliary-fade-native-acceptance-2026-12-05.json); HRTF/progressive streaming/production acoustic quality/scene
integration/physical devices and full V2-M9 remain open.
