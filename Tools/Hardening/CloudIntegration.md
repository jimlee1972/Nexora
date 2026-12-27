# Cloud priorities integration candidate

✅ The selected four-profile Linux matrix passed on merged main `6401bd55` in
[Action 47047092059](https://github.com/jimlee1972/Nexora/actions/runs/47047092059): 86 case
executions with no skips/failures, independently checked source/recipe/JUnit and client stripping.
See [acceptance evidence](../../Tests/Hardening/cloud-native-acceptance-2026-12-03.md). This does
not close full V2/24h/device/production gates. The original-source and preflight notes below are historical.

✅ The later navigation update at `fb26d3b8` passed all four selected profiles in
[manual Build 47156396622](https://github.com/jimlee1972/Nexora/actions/runs/47156396622):
88 executions including the new Runtime-cell bridge, with no skips/failures. See the
[source-bound navigation evidence](../../Tests/Runtime/navmesh-cell-streaming-validation.md).
The older receipt above retains its original source and 86-case scope.

This candidate combines six pinned implementations originally based on main
`0c1e2a7f0abb51578a5cbae5cf382dacc5985fe9`. PR839 was merged externally into main as
`ada72d230c0ea396cbc5377adb2d982b9bb0dde7`; merging does not establish native acceptance.
The explicitly requested manual Build [46892197675](https://github.com/jimlee1972/Nexora/actions/runs/46892197675)
at `2dab7dd2fefd8552fd417afe89b1f6fd75243239` failed before configure/build/CTest.
The [manual-build policy](../../AGENTS.md#manual-build-policy-2026-12-02) remains authoritative.

| Component | Pinned source | Original contract / pre-acceptance status |
| --- | --- | --- |
| [PR831](https://github.com/jimlee1972/Nexora/pull/831) signed LiveOps | `42c3417d59dde4b2faba5e1beb473254d712a718` | [Signed generations](../Production/signed-liveops-validation.md), runtime pending |
| [PR832](https://github.com/jimlee1972/Nexora/pull/832) remote diagnostics | `91454c17bb7a20317bb016d2e0fc4619cf77adc9` | [Bounded authenticated channel](../../Tests/Network/remote-diagnostics-validation.md), runtime pending |
| [PR833](https://github.com/jimlee1972/Nexora/pull/833) NavMesh streaming | `66c7629b603da32aa89d6591785fee0e87dd163f` | [Cooked triangle tiles](../../Tests/AI/navmesh-streaming-validation.md), runtime pending |
| [PR834](https://github.com/jimlee1972/Nexora/pull/834) Runtime text | `4c0c0c59a46f01620e507f47cb31ebc2649a0dcd` | [HarfBuzz/FreeType profile](../../Tests/RuntimeText/runtime-text-validation.md), runtime pending |
| [PR835](https://github.com/jimlee1972/Nexora/pull/835) media transport | `8bc80528c5fd1e8a8a51bb4e70f9692be76cb9bd` | [VOD HTTP/ABR](../../Tests/MediaStreaming/media-streaming-validation.md), runtime pending |
| [PR836](https://github.com/jimlee1972/Nexora/pull/836) continuous headless harness | `31c609c9e1caf4cdfd8c9a1e9a7bd21f37e62540` | [Actual-duration evidence](../../Tests/Hardening/headless-soak-validation.md), no smoke/24h execution |

`CloudIntegration.json` records original/replayed commits, every touched component file's original
Git blob and explicit integration adjustments. The read-only `VerifyCloudIntegration.py` checks
base ancestry, available cherry-pick markers, current content hashes and source-declared required test names.
This is a source consistency check, not a substitute for configure, native execution or remote
platform acceptance. Additional integration files belong to the final candidate commit itself.

Shared CMake declarations keep both optional modules, their guards and feature stripping. The
original graph had 30 acyclic modules; the merged graph adds the separate Physics2D module, and Runtime still has no reverse dependency on either new adapter.
Adjacent English/Traditional Chinese roadmap additions are retained with pending gates unmarked.
The standalone text Action's JUnit location becomes absolute; long-run prerequisites include new
NavMesh and linked diagnostics cases. Persistent evidence roots now explicitly reject workspace/
temporary cleanup locations. The status of the original source PRs is independent of this source snapshot. Squash merging may discard replay ancestry; content snapshots remain
mandatory even when the old replay object is unavailable. Follow-up updates to those branches do not silently alter this snapshot.

## New linked native case

✅ `hardening.navmesh_remote_diagnostics` passed in all four selected Linux profiles above.
It writes actual cooked triangle tiles, reads/decodes them on Core workers, snapshots a query,
unloads a tile and rejects the old result as Stale. A later revision is loaded, queried and resolved to a current surface corridor.
Actual query scopes, corridor storage byte count and measured Linux RSS/CPU are published over a
real mutually authenticated DTLS RemoteSession; the remote bounded Core collector must preserve
resource IDs, span timing, bytes and plugin memory attribution. Authenticated directory admission
uses that same observed source. No synthetic texture, GPU sample or plaintext loopback shortcut is
used. This is a caller-thread integration test, not an autonomous gameplay navigation consumer.

## Explicit manual acceptance

The [Cloud Priorities Integration Acceptance Action](../../.github/workflows/cloud-integration.yml)
allows workflow_dispatch or a reusable call whose jobs require a manually initiated caller.
It prepares four jobs (client/headless × Modular/Monolithic), installs
actual dependencies, and uses the pinned Slang 2026.18 SDK for real shader workers. It builds the
same immutable candidate in each profile. Editor, 2D, Showcase and native GPU backends are outside
this Linux CPU/cloud profile; no physical/device/rendering acceptance is inferred.

`CloudAcceptance.json` declares 82 required client tests and 38 headless tests. The client set
includes the authored [CPU root translation case](../../Tests/Animation/root-translation-validation.md).
It also requires the [Runtime-cell navigation bridge](../../Tests/Runtime/navmesh-cell-streaming-validation.md),
which passed both client link modes in the [source-bound 88-case matrix](../../Tests/Runtime/navmesh-cell-streaming-validation.md)
at `fb26d3b8`; the earlier 86-case receipt still applies only to its pinned source.
The additional [frozen warp/Motor owner](../../Tests/Runtime/warped-character-runtime-validation.md)
and eight-profile Animation/bridge graph check passed ✅ at `88e80674` in
[Cloud Action 47249388487](https://github.com/jimlee1972/Nexora/actions/runs/47249388487):
31 client + 16 headless cases in each link mode, 94 required executions without skips/failures/errors.
The [new source-bound receipt](../../Tests/Hardening/warped-character-native-acceptance-2026-12-04.json)
records all four independently verified artifacts; the pinned 88-case navigation receipt keeps its original scope.
The new [character physics prediction bridge](../../Tests/Runtime/character-prediction-validation.md)
adds bounded reconciliation, real UDP/DTLS exchanges and eight-profile graph checks; these four
new requirements passed ✅ in [Cloud Action 47255917761](https://github.com/jimlee1972/Nexora/actions/runs/47255917761) at `b02d442f`.
The [new source-bound receipt](../../Tests/Hardening/character-prediction-native-acceptance-2026-12-04.json)
records all four independently verified artifacts: 35 client/16 headless per link mode, 102 required
executions without skips/failures/errors. The historical 94-case warp receipt retains its own source/recipe.
The new [real CPU ONNX policy backend](../../Tests/AI/onnx-policy-validation.md) adds actual model
inference, identity-safe deferred-cache regression and SDK/profile gates in both closures. These
new requirements passed ✅ at `27ca7485` in [Cloud Action 47260908312](https://github.com/jimlee1972/Nexora/actions/runs/47260908312):
38client/19headless per link mode,114 required executions with no skips/failures/errors. The
[source-bound receipt](../../Tests/Hardening/onnx-policy-native-acceptance-2026-12-04.json) retains
all four verified JSON/JUnit/SDK receipts and evidence hashes; the historical102-case receipt
keeps its original source/recipe scope. The workflow obtains the SHA256-pinned official CPU SDK
and installs pinned fixture-generation tooling only in its isolated cloud environment.
The new [background policy jobs](../../Tests/AI/policy-jobs-validation.md) add portable worker-lifetime
and actual CPU ONNX job requirements in both closures. The122-case matrix passed ✅ at `b67594da` in [Cloud Action 47267666841](https://github.com/jimlee1972/Nexora/actions/runs/47267666841):
40client/21headless per link mode, zero skips/failures/errors. Its [source-bound receipt](../../Tests/Hardening/policy-jobs-native-acceptance-2026-12-04.json)
retains all four verified JSON/JUnit/SDK artifacts; historical114-case acceptance retains its source/recipe scope.
The [CPU MotionMatching owner](../../Tests/MotionMatching/motion-matching-validation.md) adds actual
compressed selection/playback/history/root/motor cases, the existing PoseSearch regression and ten
configured optional graphs. Its132-case exact-source matrix passed ✅ at `43180c58` in
[Cloud Action 47270731272](https://github.com/jimlee1972/Nexora/actions/runs/47270731272):44client/22headless per link mode, no skips/failures/errors. The
[source-bound receipt](../../Tests/Hardening/motion-matching-native-acceptance-2026-12-04.json)
retains all four verified artifacts; historical122-case acceptance retains its own source and recipe. No physical/GPU/quality acceptance is inferred.
The [CPU fMP4/H264 decoder](../../Tests/MediaDecoder/media-decoder-validation.md) adds actual
B-frame/pixel/PTS/worker/HTTP codec cases and ten configured SDK/feature graphs. Its142-case
exact-source matrix passed ✅ at `c9fb3875` in [Cloud Action 47274392323](https://github.com/jimlee1972/Nexora/actions/runs/47274392323):48client/23headless
per link mode, zero skips/failures/errors. The [source-bound receipt](../../Tests/Hardening/media-decoder-native-acceptance-2026-12-04.json)
retains all four verified artifacts/actual codec SDK identities; historical132-case acceptance retains its own source/recipe.
The workflow records actual FFmpeg SDK component versions/library hashes; it does not imply GPU,
device texture/display/audio, general codec or production acceptance.
The [Runtime paragraph layout](../../Tests/RuntimeTextLayout/paragraph-validation.md) adds actual ICU/
font bidi/fallback/wrap/caret and independent CPU packet/document cases with ten configured graphs.
Its150-case exact-source matrix passed ✅ at `23afae99` in
[Cloud Action 47280017991](https://github.com/jimlee1972/Nexora/actions/runs/47280017991):51client/24headless per link mode, zero skips/failures/errors.
The [source-bound receipt](../../Tests/Hardening/paragraph-native-acceptance-2026-12-04.json) retains
all four verified artifacts and actual ICU/library/font identities; historical142-case acceptance
retains its own source/recipe.
ICU/library/font hashes accompany native artifacts; no native GPU/display/editing acceptance is inferred.
The [Presentation audio playback](../../Tests/AudioPlayback/audio-playback-validation.md) adds actual
PCM event/bus/room/lifecycle cases, nine configured optional graphs and existing mixer/queue/residency/
presentation regressions. Its168-case exact-source matrix passed ✅ at `debffdbd` in
[Cloud Action 47282805815](https://github.com/jimlee1972/Nexora/actions/runs/47282805815):59client/25headless per link mode, zero skips/failures/errors.
The [source-bound receipt](../../Tests/Hardening/audio-playback-native-acceptance-2026-12-04.json) retains
all four verified artifacts/SDK identities; historical150-case acceptance retains its own source/recipe. No physical sound or device/A-V clock is inferred.
The [optional native compute skinning](../../Tests/GpuSkinning/gpu-skinning-validation.md) adds copied
palette/mesh packing and nine feature graphs to the regular174-case matrix. A separate manual
GPU Skinning Reference matrix (gpu_skinning=true on this existing manual entry) requires
Linux/Windows software native execution and macOS C++/offline
Metal compilation,28 selected cases with SDK/driver/shader receipts. Both current-source matrices
passed ✅ at `211065da` in manual [Cloud Action47293750627](https://github.com/jimlee1972/Nexora/actions/runs/47293750627):
174 regular plus28 focused executions, zero selected skips/failures/errors. The
[source-bound receipt](../../Tests/Hardening/gpu-skinning-native-acceptance-2026-12-04.json) preserves all
ten successful jobs and artifact hashes; historical168-case acceptance retains its source/recipe. No Metal device or physical
performance acceptance is inferred.
The native gate
`RunCloudAcceptance.py` checks clean exact source, configured source root/backend flags, exact
registered test presence and then executes only that required set. JUnit must contain exactly
that set with no skips/failures/errors. Missing dependencies, disabled backends or absent tests
cannot produce a passing summary. Client covers CPU character animation, real text/media,
Shared DDC/workers/Slang, signed LiveOps, NavMesh, native transport/remote diagnostics and a short
actual integration smoke. Headless requires renderer-free closure and the applicable AI/network
cases. The client jobs additionally build Runtime with both optional modules OFF and inspect target
stripping while Runtime remains present. Manual Full Validation and applicable target-platform
checks remain separate requirements for acceptance of the tested commit.

The selected smoke case still runs only three requested seconds plus the two-second observation
margin, and every summary explicitly sets continuous_24h/full_v2 acceptance false. The separate
headless-soak Action is the only prepared 24h entry; it still needs explicit authorization and a
confirmed persistent `nexora-soak` runner. Runner-list API access previously returned HTTP403; no
runner/paid resource has been provisioned. No automatic Action dispatch is authorized by this file.

The Build Action now includes the combined gate for every full-build route, after successful
`changes` routing and before the required CI-result aggregate. Build remains `workflow_dispatch`
only; the reusable callee also rejects nonmanual events. This retains the existing routing contract
and prevents cloud failures from escaping the final CI result. A direct manual combined entry is
also registered on main. The [dispatch registration rule](https://docs.github.com/en/actions/reference/workflows-and-actions/events-that-trigger-workflows#workflow_dispatch)
and [same-commit reusable workflow semantics](https://docs.github.com/en/actions/reference/workflows-and-actions/workflow-syntax#jobsjob_iduses)
still apply. A corrected source needs a new explicitly requested manual run before native acceptance.

The first run exposed three stale shared-file snapshots after main was merged into PR839:
root CMake gained the optional Physics2D wiring and the newer ImGui pin; the module catalog gained
Physics2D and its TwoD dependency; Runtime documentation gained the updated Zig pin and advanced
2D envelope contract. These existing changes are preserved, reviewed and explicitly recorded in the
manifest. Four affected roadmap snapshots are also refreshed for the factual failed-run status.
The checker still requires exact content hashes for every recorded component file; it has no
path exemptions or automatic hash refresh. No component implementation changed in this repair.

After external PR844 merge `48c7e4fd`, two more reviewed production snapshots are recorded:
numeric-service/no-reverse-DNS documentation and explicit SQLite fixture connection closure.
See [post-merge evidence](../../Tests/Hardening/cloud-integration-validation.md#post-merge-source-inspection-2026-12-03).
A successful Action title alone is insufficient evidence: the direct Cloud Action can select
`native_2d_diagnostics=true`, which skips the cloud matrix. Combined acceptance requires all four
matrix jobs at the intended immutable source; use `native_2d_diagnostics=false` for direct dispatch.

Source consistency, compilation, runtime, long-run and production acceptance remain separate facts.
Paragraph bidi/fallback/layout, live/DRM/native media codecs, Recast/partition/dynamic obstacles,
production discovery/fleet hosting, complete reference projects and device thermal/GPU gates remain
open even after this bounded candidate passes its selected tests.


The [NavMesh surface funnel](../../Tests/AI/navmesh-funnel-validation.md) adds analytic corridor,
terrain-height and invalid/stale cases in both client/headless link modes; the actual Runtime cell
consumer also selects smoothing. Its178-case exact-source matrix passed ✅ at `287bb8f9` in
manual [Cloud Action47296966739](https://github.com/jimlee1972/Nexora/actions/runs/47296966739) with zero skips/failures/errors. The
[source-bound receipt](../../Tests/Hardening/navmesh-funnel-native-acceptance-2026-12-04.json) retains
four actual successful jobs and artifact/SDK identities; the historical174+28
GPU skinning reference retains its own source/recipe and separate native/software scope.


The [independent AAC audio decoder](../../Tests/MediaDecoder/audio-decoder-validation.md) adds actual
mono/stereo/rate/clipping CLI-reference comparisons, Core worker lifetime/epoch cases and HLS HTTP →
AAC → existing GameplayAudio PCM capture. The184-case exact-source matrix passed ✅ at `b7c54844`
in manual [Cloud Action47301246990](https://github.com/jimlee1972/Nexora/actions/runs/47301246990),65client/27headless per link mode,
zero skips/failures/errors. The [source-bound receipt](../../Tests/Hardening/aac-decoder-native-acceptance-2026-12-04.json)
retains allfour actual successful jobs and verified artifacts/SDK identities; historical178-case funnel
acceptance retains its own recipe/source.
The existing FFmpeg SDK is retained with an explicit5.1+ floor for regular channel-layout APIs.


The [typed NavMesh off-mesh route](../../Tests/AI/navmesh-offmesh-validation.md) adds directed and
bidirectional catalog/anchor graphs, explicit surface/action handoffs, atomic/quota/stale/snapshot
cases in all four profiles, plus actual Runtime file/residency/late-retirement gates in both clients.
Its188-case exact-source matrix passed ✅ at `7a43a067` in manual
[Cloud Action47304780899](https://github.com/jimlee1972/Nexora/actions/runs/47304780899),66client/28headless per link mode,
zero skips/failures/errors. The [source-bound receipt](../../Tests/Hardening/navmesh-offmesh-native-acceptance-2026-12-04.json)
retains all four actual successful jobs and artifact/SDK identities; the historical184-case
AAC acceptance retains its source/recipe and independent PCM scope.


The [per-query traversal policy](../../Tests/AI/traversal-policy-validation.md) adds actual ability/
cost route choices, canonical snapshots, atomic directed metadata, synchronous/Core query isolation
and exact-policy consumption. Runtime clients retain file/residency gates for filtered routes.
Its 192-case exact-source matrix passed ✅ at `8d6dd242` in manual
[Cloud Action 47308755697](https://github.com/jimlee1972/Nexora/actions/runs/47308755697), 67 client / 29 headless per link mode,
zero skips/failures/errors. The [source-bound receipt](../../Tests/Hardening/traversal-policy-native-acceptance-2026-12-04.json)
retains four actual successful jobs and verified artifact/SDK identities; historical 188-case
off-mesh acceptance retains its own source/recipe and global-catalog scope.


The [continuous translation retarget](../../Tests/Runtime/retargeted-character-runtime-validation.md)
adds explicit moving-target/collision rebasing with C1 requested correction, original deadline,
streaming holds and real compressed-pose/motor replay. Its 194-case exact-source matrix passed ✅ at `d2ed047e` in
[manual Cloud Action 47311977574](https://github.com/jimlee1972/Nexora/actions/runs/47311977574), 68 client/29 headless per link mode,
zero skips/failures/errors. The [source-bound receipt](../../Tests/Hardening/retargeted-warp-native-acceptance-2026-12-04.json)
retains four actual successful jobs and verified artifact/SDK identities; historical 192-case navigation acceptance retains its own
source/recipe. No rotation, automatic tracking, physical or full V2-M8 acceptance is implied.


The [native Recast cooker](../../Tests/NavMeshCook/recast-cook-validation.md) adds actual static
source-geometry agent-profile processing and NXNM file/Core/streamed-query consumption in all
four profiles. Its 202-case exact-source matrix passed ✅ at `3a52d93d` in
[manual Cloud Action 47317612351](https://github.com/jimlee1972/Nexora/actions/runs/47317612351), 70 client/31 headless per link mode,
zero skips/failures/errors. The [source-bound receipt](../../Tests/Hardening/recast-cook-native-acceptance-2026-12-04.json)
retains four actual successful jobs and verified artifact/SDK identities;
artifacts additionally retain the actual system Recast header/library/package identities.
Historical 194-case retarget acceptance keeps its original source/recipe; physical and full V2-M7
are not implied.


The [one-bake exact-seam atlas](../../Tests/NavMeshCook/atlas-validation.md) adds real multi-cell
partition/cross-seam routes, exact fractional boundary/area proof, 32-cell quota and actual Runtime
residency denial. Its 206-case exact-source matrix passed ✅ at `8524a9fe` in
[manual Cloud Action 47322878951](https://github.com/jimlee1972/Nexora/actions/runs/47322878951), 71 client/32 headless per link mode,
zero skips/failures/errors. The [source-bound receipt](../../Tests/Hardening/recast-atlas-native-acceptance-2026-12-04.json)
retains four actual successful jobs and verified artifact/SDK identities;
historical 202-case single-domain cooking retains its original source/recipe. Independent padded
tiles, production world catalogs, dynamic obstacles, physical and full V2-M7 remain open.


The [conservative dynamic NavMesh overlay](../../Tests/AI/navmesh-blockers-validation.md) adds
closed 3D whole-face/chord availability, atomic catalogs, surface detours, actual stale Core queries
and streamed/reloaded epoch tests. Both client Runtime owners additionally check geometry readiness
and retirement admission after overlay clear. The manual matrix now requires 72 client/33 headless
per link mode, 210 executions retaining the prior 206 requirements. These passed ✅ at `550d3954` in
[manual Cloud Action 47327603679](https://github.com/jimlee1972/Nexora/actions/runs/47327603679), zero skips/failures/errors. The
[source-bound receipt](../../Tests/Hardening/navmesh-blockers-native-acceptance-2026-12-04.json)
retains four actual successful jobs and verified artifact/SDK identities. No local native execution
or full production/device acceptance is inferred.


The [owning NavMesh character follower](../../Tests/Runtime/navmesh-character-follower-validation.md)
adds actual Core/file/Runtime demand → surface corridor → collision-resolved motor consumption,
corner/hold/stale/retirement cases in both clients. Eight actual configured AI navigation source
closure/stripping graphs run in all four profiles. The selected manual matrix now requires 74 client/
34 headless per mode, 216 executions retaining all prior 210 requirements; these passed ✅ at
`63ddb3d0` in [manual Cloud Action 47332033079](https://github.com/jimlee1972/Nexora/actions/runs/47332033079), zero skips/failures/errors. The
[source-bound receipt](../../Tests/Hardening/navmesh-follower-native-acceptance-2026-12-04.json)
retains four actual successful jobs and verified artifact/SDK identities. Full production/device/root-motion/action gates remain open.


The [bounded asynchronous goal coordinator](../../Tests/Runtime/navmesh-navigation-goals-validation.md)
adds actual shared-budget Core goal replacement/cancellation, stale automatic replan, deny-all-action
surface consumption, failed-key latching and 64-ticket/orphan/backpressure/teardown cases in both
clients. Updated eight configured source graphs run in all four profiles. The manual matrix now
requires 75 client/34 headless per mode (218 executions), retaining all prior 216 requirements;
these passed ✅ at `480a7f43` in [manual Cloud Action 47335750232](https://github.com/jimlee1972/Nexora/actions/runs/47335750232), zero skips/failures/errors.
The [source-bound receipt](../../Tests/Hardening/navmesh-goals-native-acceptance-2026-12-04.json)
retains four actual successful jobs and verified artifact/SDK identities. Full production/action/root-motion/device gates stay open.


The [Core-only CPU capture encoder](../../Tests/MediaEncoder/capture-encoder-validation.md) adds
actual libx264/AAC/MP4, bounded memory I/O, cancellation/epoch Core jobs, independent CLI decoded
pixel/PCM/PTS proofs and12 SDK/source/refusal graphs to all four profiles. Its default-OFF module
brings the catalog to41 acyclic modules and supports explicit headless CPU export without Runtime/
RHI; it shares only the existing private FFmpeg SDK with MediaDecoder. The selected manual matrix
now requires79 client/38 headless per mode (234 executions), retaining all prior218 requirements;
these passed ✅ at `58b899cb` in [manual Cloud Action 47344933436](https://github.com/jimlee1972/Nexora/actions/runs/47344933436), zero skips/failures/errors.
The [source-bound receipt](../../Tests/Hardening/capture-encoder-native-acceptance-2026-12-04.json) retains actual jobs, artifact/SDK hashes,
full per-test proof logs and independent MP4/pixel/PCM verification. Physical/HW/readback/live/full V2-M9 remain open.


The [compressed local GPU pose sampler](../../Tests/GpuSkinning/pose-sampling-validation.md) adds
an owning compressed packet case to both client modes and requires both source files in the nine
optional configured graphs. The regular matrix now requires80 client/38 headless per mode (236
executions). The existing manually selected GPU matrix additionally requires actual pose CPU-oracle/
raw-guard execution in four Vulkan/DX12 software profiles and actual offline Metal compilation in
two macOS profiles (38 focused executions). These passed ✅ at `81356b76` in
[manual Cloud Action 47348668579](https://github.com/jimlee1972/Nexora/actions/runs/47348668579):274 total executions, zero selected skips/failures/errors.
The [source-bound receipt](../../Tests/Hardening/gpu-pose-sampling-native-acceptance-2026-12-04.json) preserves all ten successful jobs,
verified artifact/SDK/shader identities and actual CPU/native oracle proofs. Physical/Metal
device/performance, GPU pose-to-palette/draw integration and full V2-M8/GFX remain open.


The [GPU sampled hierarchy/deformation chain](../../Tests/GpuSkinning/animated-skinning-validation.md)
adds an owning static packet case to both client modes and three-source requirements to all nine
optional configured graphs. Current selected acceptance now requires81 client/38 headless cases per
mode (238 regular), plus48 focused cases across four actual Vulkan/DX12 software and two macOS
C++/offline Metal profiles. Each native profile must execute49 CPU hierarchy/normal/vertex oracles,
13 raw guards and a later actual GPU palette consumer, while preserving all earlier requirements.
All286 required cases passed ✅ at `618845e2` in
[manual Cloud Action 47353748438](https://github.com/jimlee1972/Nexora/actions/runs/47353748438), zero selected skips/failures/errors. The
[source-bound receipt](../../Tests/Hardening/gpu-animated-skinning-native-acceptance-2026-12-04.json) retains all ten successful jobs,
independently verified artifact/SDK/three-shader identities and actual CPU/GPU/consumer proofs. Physical/Metal-device/performance, full animation/rendering/cook,
async RHI lifetime and full V2-M8/GFX gates remain open.


The [masked two-pose GPU blend](../../Tests/GpuSkinning/pose-blending-validation.md) adds an owning
mask/factor packet case to both client modes and requires four source files in all nine optional
graphs. Current manual acceptance requires82 client/38 headless cases per mode (240 regular), plus
58 focused cases across four actual Vulkan/DX12 software and two macOS C++/offline Metal profiles.
Each native profile must execute46 masked five-stage CPU/endpoint/vertex oracle chains,15 raw cases
and a later actual GPU blended-pose consumer, retaining all earlier requirements. Four actual shaders
and exact SDK/source/ABI/artifact hashes remain mandatory. All298 executions passed ✅ at `7a88a944` in
[manual Cloud Action 47360616659](https://github.com/jimlee1972/Nexora/actions/runs/47360616659), zero selected skips/failures/errors. The
[source-bound receipt](../../Tests/Hardening/gpu-pose-blending-native-acceptance-2026-12-04.json) retains all ten successful jobs and verified
artifact/SDK/four-shader identities with actual CPU/endpoint/GPU/consumer proof markers; full
multiway/history/graph/root-motion/draw/cook/async-RHI, physical/Metal-device/performance and full
V2-M8/GFX gates remain open.


The [owning synchronized GPU player](../../Tests/GpuSkinning/synchronized-skinning-validation.md)
uses existing SyncGroup clocks to drive the five-stage pipeline with transactional time publication.
All nine configured optional graphs now require five sources when ON, with unchanged stripping and
module boundaries. The regular profile remains240 executions; focused native/offline Metal profiles
add sync_packet/sync_native for68 cases (308 combined), passed ✅ at `4e4fa04b` in
[manual Cloud Action 47365459774](https://github.com/jimlee1972/Nexora/actions/runs/47365459774), zero selected skips/failures/errors. The
[source-bound receipt](../../Tests/Hardening/gpu-synchronized-playback-native-acceptance-2026-12-04.json) retains ten verified successful jobs,
artifacts, playback source/header/test and SDK/four-shader identities. Each native profile requires36
successful actual frames/180 dispatches plus CPU clocks/pose/vertices, native-error time preservation,
mask/leader updates and lifetime proofs. Existing four-shader/SDK/ABI/artifact guards remain mandatory.
Physical/Metal-device/performance and full V2 gates remain open.


Optional manual input native_network invokes the [Linux/macOS liveness matrix](../../Tests/Network/native-udp-liveness-cloud-validation.md).
It requires explicit mimalloc/OpenSSL and19 no-skip Core/Network cases plus50 exact original UDP
repetitions per four headless link-mode profiles (276 focused), retaining240 regular regressions.
All516 passed ✅ at `b011230e` in [manual Cloud Action 47369751363](https://github.com/jimlee1972/Nexora/actions/runs/47369751363), zero selected skips/failures/errors.
The [source-bound receipt](../../Tests/Hardening/native-network-macos-liveness-acceptance-2026-12-04.json) retains eight actual successful jobs,
independently verified artifact/JUnit/log/source/SDK identities and measured unpaced diagnostics
excluded from the successful native count. Original deadlines/current1ms pacing and failure assertion remain unchanged;
actual native control/timeout proofs,51 source-bound JUnit/log pairs per profile, SDK/compile/closure
identities and separate unpaced diagnostic measurements are mandatory. Physical/Windows/full gates
remain open; diagnostics never count as passing native tests.


The optional native_network manual matrix now also includes [Windows cloud references](../../Tests/Network/native-windows-cloud-validation.md).
All six actual Linux/macOS/Windows profiles retain19 Core/Network baselines plus50 UDP repeats each
(414 focused), alongside240 regular regressions, passed ✅ at `e6c28004` in
[manual Cloud Action 47374483409](https://github.com/jimlee1972/Nexora/actions/runs/47374483409),654 required executions with zero selected skips/failures/errors.
The [source-bound receipt](../../Tests/Hardening/native-network-windows-cloud-acceptance-2026-12-04.json) retains ten verified successful jobs,
artifacts, actual SDK/runtime/CTest/source identities and all306 focused JUnit/log pairs. Configured CTest executable binding,
selected imported-target SDK files and Windows actual OpenSSL runtime DLL/CLI identities close the
prior Unix-only evidence layout assumptions. No production transport/test deadlines/pacing change;
all original no-skip/marker/raw-log/SDK/source/diagnostic-separation requirements remain mandatory.
Physical-device/full production/full V2 gates remain open.


The [shared-port router](../../Tests/Network/datagram-router-validation.md) adds explicit bounded
peer queues/lifetimes, actual three-peer IPv4/IPv6 UDP/DTLS and independent four-process exchanges.
Both regular profiles add model/native/process cases (85 client/41 headless per mode,252 total);
all six focused native profiles add the same three cases (22+50 repeats each,432 total). All684
executions passed ✅ at `c98e9d54` in [manual Cloud Action 47384498945](https://github.com/jimlee1972/Nexora/actions/runs/47384498945), zero selected skips/
failures/errors. The [source-bound receipt](../../Tests/Hardening/datagram-router-native-acceptance-2026-12-04.json) retains ten successful
jobs, all three router markers in every profile and independently verified ZIP/JUnit/log/SDK/source
identities. Existing SDK/runtime/CTest binding, source/recipe/log identities and original
UDP deadline/pacing/50-repeat/no-skip oracles remain unchanged. Four router source/header/test/script
hashes and actual model/native/process markers are mandatory. Automatic listeners/cookies/key/PKI/
NAT/physical/full production/V2 gates remain open; diagnostic outcomes never count as native passes.


The [MotionMatching character owner](../../Tests/MotionMatching/character-runtime-validation.md)
adds actual compressed selection/inertial-history/streaming-hold/yaw/motor/collision transactions
and1,000-tick independently referenced replay to both clients. All four regular profiles add12
configured optional/stripping/no-reverse-edge proofs;88 client/42 headless cases per mode require
260 executions passed ✅ at `2e42e955` in [manual Cloud Action 47389288701](https://github.com/jimlee1972/Nexora/actions/runs/47389288701), zero selected
skips/failures/errors. Both clients produced actual owner and independent1,000-tick replay markers;
all four produced12 actual configured graphs. Four ZIP/JUnit/source/recipe/SDK/stripping identities
were independently checked; the [source-bound receipt](../../Tests/Hardening/motion-matching-character-native-acceptance-2026-12-04.json) retains
four successful jobs. Earlier codec/ONNX/ICU/Recast/capture/graph/native gates
remain required. Physical/quality/production graph/event/cook/full V2-M8 remain open.


The [bounded clip-event gate](../../Tests/Animation/clip-events-validation.md) adds4,096 independently
enumerated intervals, actual selected MotionMatching event/root packets and actual character
collision/hold/motor/quota rollback cases to both clients. Existing eight configured Animation graphs
now require all eight implementation sources; prior12-graph owner and1,000-tick replay gates remain
mandatory. Client91/headless43 per mode passed ✅268 executions at `19de0903` in
[manual Cloud Action 47396559981](https://github.com/jimlee1972/Nexora/actions/runs/47396559981), zero selected skips/failures/errors. Both clients produced all
three actual event markers and all four produced eight-source/eight-profile Animation proofs.
Four ZIP/source/recipe/JUnit/SDK/stripping identities were independently checked; the
[source-bound receipt](../../Tests/Hardening/clip-events-native-acceptance-2026-12-04.json) retains four successful jobs. Event
records stay owning gameplay data; no automatic dispatch or GPU authority is added.
