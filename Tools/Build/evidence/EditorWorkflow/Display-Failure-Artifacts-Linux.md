# Display failure artifacts

Status: implementation merged; ✅ **sourcee1 controlled native negative case passes**.
Hosted ZIP inspection and full later-head CI remain pending.
Task: `nexora-gu7.38.16.3.1`. Base: `ada72d230c0ea396cbc5377adb2d982b9bb0dde7`.
No startup cause, parent acceptance, ED-WF-05/08/09 or milestone is closed.

## Gap and scope

The display fixture retains its private project and user-state directories in `/tmp` after
failure. Its startup observer writes process/X11 snapshots there before teardown; drained raw
streams and failure metadata are retained during teardown. Previously neither existing
Linux-capable Actions upload inventory collected these directories, so they would disappear
with the hosted runner. Local retention did not establish artifact delivery.

CMake now supplies `--evidence-dir` beneath `artifacts/editor-display-acceptance`. After existing
teardown completes, a failed fixture stages a unique `display-failure-*` directory containing a
gzip tar archive of its regular project/user-state files. The archive includes hidden files
such as `.nexora/workspace` without enabling unrestricted hidden-file uploads. Only regular-file
and directory archive entries are retained; other entries are omitted and listed in
`retention.json`. External symbolic-link targets are not followed. An archive directory inside
either source is rejected before staging.

The manifest starts with `archive_complete=false`; only completed archive creation and rename
sets it true. An interrupted or failed attempt can leave incomplete material for diagnostics.
Staging errors, including failed diagnostic printing, cannot replace the original failed
outcome. Original temporary directories remain retained. Success performs the original cleanup
without creating a failure artifact. Existing cleanup failures can prevent staging; this is
best-effort retention, not a new success or cleanup oracle.

Both desktop and dedicated Linux-display upload inventories include the explicit evidence
directory. Other fixture paths, inputs, permissions, pixel assertions, startup/recovery waits,
the 90s CTest limit and manual-only workflow triggers remain unchanged.

## Validation and limits

`python3 Tests/EditorImGui/LinuxDisplayAcceptanceTests.py`: **19/19 pass**, including five new
filesystem checks for hidden/binary files and unique runs, omitted links/FIFOs, optional staging,
archive/diagnostic failure preserving the primary exception, and rejection of recursive output.
Four further cases verify byte/error-preserving tool delegation and reject original success,
unrelated failures, unowned identity and unmapped window records. Synthetic unit records only
exercise rejection rules; they never establish native acceptance.
These checks use temporary files and Python subprocesses; they do not run an Editor, Xvfb,
compiled tests, CMake or packaging. AST/diff, both upload paths, documentation and whitespace
checks are recorded with the PR.

The `editor.linux_display_failure_artifacts` case now passes at sourcee1 in the original manual
Build47017651752: 20.08s in the full Linux job and20.54s in the dedicated Editor job. Its process
receipts both report original0/leftovers0/survivors0/exit0. See [source-bound review and receipt](ED-WF-05-08-09-Hosted-2026-12-03.md).
Under the
existing Linux subreaper, it runs the original real-Editor fixture: both graphical selector
flows remain actual input, then a wrapper intentionally denies the third launch's window
search. It requires the original exit1/error, exactly two successful selector searches,
pre-cleanup owning PID/start/UID, an actual mapped X11 Editor window observed after failure,
complete hidden/raw archive data and clean validation output. The original fixture remains
failed even though its separate negative-verification case can pass. Archive/snapshot/stream
hashes and the process-scope receipt are retained for hosted retrieval. The original fixture's
90s bound remains; this new case allows 120s for verification and containment, without changing
the independent normal acceptance case or its deadlines.

The controlled negative case verifies actual failure capture and archive contents on the hosted
runner, preserving original exit1; it does not classify an organic startup failure. Executor ZIP
download/visual inspection and full later-head CI remain pending. The original sourcee1 full Build
fails a separate cooked-product assertion. Earlier PR840 runs and older failed cohorts retain
their own source and scope; their failures are not waived.
Workflow6/9, graphical Editor0/8, TwoD9/11 and other owners remain unchanged.
