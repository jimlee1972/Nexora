# Cloud priorities integration candidate

This candidate combines the six agent-owned draft implementations into one reviewable source based
on main `0c1e2a7f0abb51578a5cbae5cf382dacc5985fe9`. It does not merge main, close the original tasks or
establish native acceptance. No configure/build/CTest/Action has been run for this candidate.
The [manual-build policy](../../AGENTS.md#manual-build-policy-2026-12-02) remains authoritative.

| Component | Pinned source | Contract / status |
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
module graph has 30 acyclic modules; Runtime still has no reverse dependency on either new adapter.
Adjacent English/Traditional Chinese roadmap additions are retained with pending gates unmarked.
The standalone text Action's JUnit location becomes absolute; long-run prerequisites include new
NavMesh and linked diagnostics cases. Persistent evidence roots now explicitly reject workspace/
temporary cleanup locations. Original source PRs remain open, not merged or superseded by
mere candidate assembly. Squash merging may discard replay ancestry; content snapshots remain
mandatory even when the old replay object is unavailable. Follow-up updates to those branches do not silently alter this snapshot.

## New linked native case

`hardening.navmesh_remote_diagnostics` is authored but unexecuted. It writes actual cooked triangle
tiles, reads/decodes them on Core workers, snapshots a query, unloads a tile and rejects the old
result as Stale. A later revision is loaded, queried and resolved to a current surface corridor.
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

`CloudAcceptance.json` declares 26 required client tests and 16 headless tests. The native gate
`RunCloudAcceptance.py` checks clean exact source, configured source root/backend flags, exact
registered test presence and then executes only that required set. JUnit must contain exactly
that set with no skips/failures/errors. Missing dependencies, disabled backends or absent tests
cannot produce a passing summary. Client covers CPU character animation, real text/media,
Shared DDC/workers/Slang, signed LiveOps, NavMesh, native transport/remote diagnostics and a short
actual integration smoke. Headless requires renderer-free closure and the applicable AI/network
cases. The client jobs additionally build Runtime with both optional modules OFF and inspect target
stripping while Runtime remains present. Ordinary Build and target-platform checks remain separate
requirements where applicable before any merge.

The selected smoke case still runs only three requested seconds plus the two-second observation
margin, and every summary explicitly sets continuous_24h/full_v2 acceptance false. The separate
headless-soak Action is the only prepared 24h entry; it still needs explicit authorization and a
confirmed persistent `nexora-soak` runner. Runner-list API access previously returned HTTP403; no
runner/paid resource has been provisioned. No automatic Action dispatch is authorized by this file.

Next review step: explicitly request the manual combined Action at the candidate's current SHA;
inspect all four job results and applicable regression/platform checks before considering merge.
Before this new workflow exists on main, explicitly request the already-registered **Build** Action
on `feat/cloud-priorities-integration`. Its candidate-only manual bridge calls this reusable workflow
at the same immutable commit; existing Build regression jobs remain in place. No bootstrap merge or
automatic trigger is needed. After registration on main the direct manual entry is available too.
This follows GitHub's [dispatch registration rule](https://docs.github.com/en/actions/reference/workflows-and-actions/events-that-trigger-workflows#workflow_dispatch)
and [same-commit reusable workflow semantics](https://docs.github.com/en/actions/reference/workflows-and-actions/workflow-syntax#jobsjob_iduses).
Source consistency, compilation, runtime, long-run and production acceptance remain separate facts.
Paragraph bidi/fallback/layout, live/DRM/native media codecs, Recast/partition/dynamic obstacles,
production discovery/fleet hosting, complete reference projects and device thermal/GPU gates remain
open even after this bounded candidate passes its selected tests.
