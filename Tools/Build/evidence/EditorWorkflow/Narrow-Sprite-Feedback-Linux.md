# Narrow Sprite source feedback

Status: prepared from latest main; **current-source compiled/layout/native validation pending**.
Task: `nexora-nqn.36`. Base: `ada72d230c0ea396cbc5377adb2d982b9bb0dde7`.
No implementation delivery, historical cause, ED-WF-05/08/09 or milestone is accepted here.

## Presentation change

The existing disabled hint `Source editing requires a writable project and stopped Play.`
previously occupied one unwrapped line and could hide its final condition in a narrow Inspector.
A balanced text-wrap scope now uses the current content edge. The exact wording, disabled color,
branch priority, permissions, selection/modal/focus, source metadata, Undo/Redo, Save and Scene/
file behavior remain unchanged. This feedback slice changes only the presentation block in
`SpriteSourceInspectorPanel.inl`; no authoring setter or public API is added. The same UI PR's
[Atlas/Clip controls](Compact-Atlas-Clip-Controls-Linux.md) have a separate scope and record.

## Current-source checks

Exact one-block comparison, touched-file formatting, changed-document/bilingual links and
whitespace checks are recorded with the PR. No new tests or local compiled/native runs are
introduced for this presentation change. Fresh representative 150/280/wide layouts at 1x/2x,
actual native Inspector inspection and the full applicable Linux gate remain pending a
[user-requested manual Action](../../../../AGENTS.md#manual-build-policy-2026-12-02).
Current baseline CI/compiler repairs remain separately owned; their previous runs cannot
validate this new source.

## Historical evidence — different source

The old source56 experiment used main `33aeba3fb3a6fa7a88d150283045f621ca76784a` plus an
equivalent permission-hint wrapping change. Its 18 real-UI geometry observations covered
writer/read-only/Play, 150/280/1000-unit widths and 1x/2x. The original native Inspector case
passed 49.73s, with five complete images, visually complete permission feedback and 15 unchanged
read-only file hashes. Native captures were 1x; 2x was geometry only. The reopened after-image
SHA-256 is `5b70fee9d1517afec8f7325afe1e6463fee9b71f2847f8ab8c886e306b600d01`.
The earlier clipped source-D image SHA-256 is
`d6b6ffd6e95071392d459ea791094aea9d7b6ffeb22def1171c5d0278b52a807`.

That experiment's original full Development result was **568/574, six failures, zero skips/
retries, 7253.09s, exit8**. It was not qualified or delivered. The complete 3668-payload archive
remains preserved with manifest SHA-256
`136685b5117e902f71ff7034245823bdcb41579f482972dd271c85fc5c4b512d`.
Those passing focused scopes do not validate this later main-based patch or classify any
original failure. Failed overlays/stashes remain separate. Workflow6/9, graphical Editor0/8,
TwoD9/11 and other owners retain their existing status.
