# Compact Atlas and Clip controls

Status: UI implementation merged; ✅ scoped native 1x controls pass at `291a7101`.
Full applicable CI, artifact inspection, native 2x and hosted-case delivery remain pending.
Task: `nexora-nqn.35`; hosted probe: `nexora-nqn.35.2`.
Initial UI base: `ada72d230c0ea396cbc5377adb2d982b9bb0dde7`;
hosted-probe base: `48c7e4fdd0fc23b7d5fcd97bb06e2c3f8afaa257`.
This shares a UI PR with [Sprite feedback](Narrow-Sprite-Feedback-Linux.md).
No ED-WF-05/08/09, historical cause or milestone is accepted here.

## Presentation and ownership

Undo draft, Redo draft, Save asset, Cancel and Clip preview actions use named icon buttons.
Rows wrap in narrow editors. Shared-save scope, Scene Undo limits, Cancel and Atlas gutter
guidance move into an information popup. Actionable errors remain visible. A compact changed
marker compares the proposal with its baseline. Clip source captions use readable owning draft
labels; full IDs are available on hover. Existing action labels and IDs remain stable.

The popup restores its owning item and dismisses without closing the editing modal. A reserved
scrollbar width stabilizes aspect-ratio previews. Existing private control indices 0..15 remain;
copied observations 16..20 cover information, preview actions and rectangles. The private array
and its copy loop both hold 21 entries. These observations cannot mutate authoring state.

Permission, draft history, Save/Cancel, request publication and independent preview retain their
existing contracts. No schema, Runtime, renderer, public API, Studio or Tilemap change is included.
Only three production UI/observation files and the existing C++ UI test are forwarded from the
preserved experiment. Its Python performance, reflected-retention and process-scope overlays
are excluded.

## Current-source checks

The compact UI implementation is merged through PR843; that merge alone is not native/full
acceptance. The formerly external real-X11 controls probe is now prepared as the separate
`editor.linux_twod_asset_controls` case. CLI paths and a unique artifact directory replace old
machine-local paths; original input/pixel/file-hash checks and per-action waits remain. It records
actual Help/Cancel/narrow/preview interactions at native 1x, with process containment and a 120s
case limit, beneath the existing Atlas/Clip upload root. The
[exact-source hosted result](Compact-Atlas-Clip-Hosted-2026-12-03.md) passes with ten captures,
ten conserved authored hashes and zero surviving processes. Native 2x and physical-host coverage
remain separate. No original native fixture is changed by this port.

The existing 1x/2x UI test gains 300/320-unit modal widths, eight-frame preview stability,
visible toolbar checks, actual help/F5/Escape interactions, Clip pause/restart and file-byte
conservation. Original assertions, native controllers, clocks and predicates remain intact.
The C++ fixture-producing target compiled in that hosted job; its standalone 1x/2x widget test
was not selected by the focused run. Separately, that widget case passes 1.11s at main `48c7e4fd`.
Its macOS desktop job records 490 passes and one font-test skip among 491 cases; relevant
UI/test source bytes match `291a7101`.
The hosted record distinguishes both sources. Static preservation, formatting, documentation
and whitespace checks are recorded with the PR; no local compiled/native execution was used.

The native 1x captures were written and uploaded at the recorded source. Artifact inspection,
original read-only reopen and the full applicable current-head CI gate remain
pending the already requested
[manual Action](../../../../AGENTS.md#manual-build-policy-2026-12-02). Earlier-source results
cannot substitute for these checks.

## Historical evidence — different source

The preserved source55 experiment had focused UI/native passes, ten actual captures and ten
unchanged authored file hashes. Its original full result was **570/571, exit 8, 6623.28s**:
SDK replacement 28 exceeded the original 90s authored wait. That cause remains unclassified;
the old implementation was not delivered. See the
[source-specific failed cohort](ED-WF-05-08-09-Cloud-ReloadFailure-2026-12-02.md).
Passing focused scopes do not validate this new source. Workflow6/9, graphical Editor0/8,
TwoD9/11 and all other owners retain their existing status.
