# Narrow Sprite source feedback

Status: ✅ **18 Linux UI geometry observations passed**; native/image/full validation remains separate.
Task: `nexora-nqn.36`. Base: `ada72d230c0ea396cbc5377adb2d982b9bb0dde7`.
Its PR843 delivery is separate from acceptance. No historical cause, ED-WF-05/08/09 or milestone is accepted here.

## Current-source geometry port

Candidate task `nexora-nqn.36.1` starts from integrated main6401. The exact historical
`observe-feedback.cpp` is recovered with SHA256
`29105148fb751a0504c8e896fe264af02f130bbe903c7f4a5f6df2c600313f25`; it differs from the current
Inspector fixture only by layout/measurement additions. The candidate adds a separate
`--feedback-layout` mode and `editor.sprite_source_feedback_ui` CTest with its own90s limit.
Default old fixture statements, native-producer branch and assertions remain preserved;
the test target explicitly links the existing ImGui library for layout/font observation.

The mode observes writer, read-only and actual Play state at150/280/1000 logical widths and1x/2x.
It compares visible Combo/details spacing with the writer baseline and the complete known
guidance's font-measured wrapped height plus item spacing. Scene/World/project file bytes must
remain identical and original control positions must be restored. No new authoring setter,
native event shortcut, runtime UI change or relaxed original oracle is introduced.

## Verified Linux geometry at source18857030

✅ Manual [diagnostics47059113015](https://github.com/jimlee1972/Nexora/actions/runs/47059113015),
source `18857030f60fed6ac2ae5af2a5d1b9a2186e1f1b`, Linux job144089858158, passes all seven cases
in102.69s, zero skips/failures. The new feedback case passes1.21s with all18 unique observations.
All actual Scene/World/project-file conservation, built-atlas and original-position restoration
checks complete. Both scales use13-unit logical line height even though the outside-frame global
font is26 at2x. The actual results agree at both scales and both blocked access states:

| Inspector logical width | Available width | Complete text height | Writer gap | Blocked gap |
| --- | --- | --- | --- | --- |
| 150 | 120 | 52 | 26 | 82 |
| 280 | 250 | 26 | 26 | 56 |
| 1000 | 984 | 13 | 26 | 43 |

Each blocked gap equals writer gap + complete text height +4-unit item spacing, with the original
strict0.75-unit tolerance. Native asset controls pass78.31s in the same job, with10 images,
10 conserved authored files and process scope0/0/0/0. The whole focused Action succeeds, with
both Windows regressions passing184.95s in job144089857732. Final current-head full CI remains
separate; no native2x or image inspection is inferred. The [machine receipt](Audit-Permissions-2026-12-03.json)
retains the actual18 rows, case records, exact fixture hash and decoded job-log hash.

✅ Independent hosted read-only audit47061395060, collectorcca59661, also reports the original
source18857030 feedback1.21s and controls78.31s passes with unchanged7/7 and2/2 registries.
It executes no native tests; the machine receipt separates original downloaded-byte hashes from
the executor's connector-decoded log representation. This audit does not replace full current-head CI.

## Retained measurement failures and correction

The existing manual diagnostics entry retains its previous six Linux and both Windows cases.
Source restoration, original fixture token comparison, touched C++ formatting and workflow/CMake
checks pass. The first manual run
`47055158086` at `6a4bcd776d8677a1bbbb66d043a355c6227a488f` completed with Linux **6/7 passed**:
the prior six cases passed, including native asset controls88.28s, while the new feedback case
failed0.90s. Both unchanged Windows cases passed. Thirteen feedback rows were emitted before
failure: all nine1x rows passed, followed by three2x writer rows and the first2x read-only row.
The latter compared actual82-unit spacing against writer26 plus an incorrectly measured234-unit
text height and4-unit item spacing. The complete log is retained with its SHA256 in the
[machine receipt](Audit-Permissions-2026-12-03.json); this original failed result remains failed.

The first correction at `8594ec226eb12bdd72ad1c533f17afe6038faec5` restores the original logical
viewport and uses the cached Inspector font size. Manual run `47057634142` still fails the new
case: **subprocess abort1.10s**, ImGui's `TexIsBuilt` assertion at the next frame. The original six
Linux cases and both Windows cases pass again. Buffered output provides no new feedback rows;
no completed18-row result is inferred. This second failed result also remains retained.

Source inspection initially used a stale local1.91.9b dependency. The actual pinned
`v1.93.1-docking` implementation confirms `CalcTextSizeA` calls `GetFontBaked`: measuring outside
the frame can request a new bake while the legacy atlas is unlocked. Within a frame, that atlas
is locked and uses the already built size. The latest correction therefore appends no widgets
while briefly reopening the actual Inspector with balanced `Begin/End`, measures the full known
text there before `EndFrame`, and verifies the atlas stays built. Font size and wrapping width
come from that window. The exact spacing predicate, tolerance, file/Scene invariants and
restoration checks remain unchanged. The corrected Linux result above verifies this measurement;
full current-head CI remains **pending**.
This is real UI geometry, not native2x or rendered-image inspection. The older18/native1x result
below remains bound to its failed source56 cohort and does not qualify this candidate.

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
whitespace checks are recorded with the PR. The original presentation PR added no tests; the
separate candidate above now ports geometry observation. No local compiled/native run occurs.
Representative150/280/wide layout geometry at1x/2x now passes at source18857030. Actual native
Inspector cases subsequently pass50.02s/50.29s in the successful main6401 full Build47047103906,
as bound by corrected audit47064388741. Source6401 contains no new feedback-layout mode.
Actual image inspection and final candidate full CI remain separate; the latter is already
authorized under the [manual Action policy](../../../../AGENTS.md#manual-build-policy-2026-12-02).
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

### ✅ Later source-bound diagnostic and Editor evidence

Source7e85dbcc manual diagnostics47079432532 passes Linux7/7 Editor cases plus unchanged
product1/1 (4.20s), and Windows2/2. Actual feedback18 rows pass0.84s and controls71.27s;
native process receipt0/0/0/0. Product observations now expose resize1 and entity_x0.7
matching the acknowledged SAVE with all900 presented frames,800×600 and SAVE/OPEN intact.
Original b17 dedicated Editor301/301 also passes, including feedback1.49s/controls93.22s;
its whole Build remains failed due the separate original product3.67s assertion. Source7e
read-only audit47083043732 passes ten tests and preserves those exact original conclusions.
✅ Full7e Build47079959707 succeeds:23 jobs/one expected optional skip; native2x/images/physical/full parents
stay unaccepted. See [the ordered source-bound evidence](ED-WF-05-08-09-Hosted-2026-12-03.md) and its JSON receipt for identities,
original hashes and separate scopes.
