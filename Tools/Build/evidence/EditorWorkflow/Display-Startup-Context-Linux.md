# Display acceptance startup context

Status: implementation merged; ✅ **sourcee1 controlled native failure-context verification passes**.
Original startup cause, full later-head CI and archive inspection remain open.
Task: `nexora-gu7.38.16.3`. Base: `0c1e2a7f0abb51578a5cbae5cf382dacc5985fe9`.
No milestone, original failure cause or native acceptance is closed by this change.

## Problem and behavior

In the earlier source56 Cloud cohort, `editor.linux_display_acceptance` failed after 27.57s:
the explicit legacy-project launch missed the original 15s visible-window wait. The preceding
actual graphical create/read-only selector paths completed. Its project, raw stdout/stderr and
Core logs survived, but no pre-cleanup process identity or X11 mapping snapshot was recorded.
Consequently, a missing/unmapped/late window, process failure or blocked startup could not be
distinguished from the retained data. No cause is inferred here.

The explicit-project wait now supplies the existing `retain_startup_failure` callback. Only after
the original wait has failed, and before existing teardown, it writes owning PID/start/UID,
process/thread/descendant state, pipe byte counts and bounded own-display X11 window context
into the retained user-state directory. X11 inspection uses the helper's separate process with
its existing one-second bound. Observation does not consume stdout/stderr or authorize a late
window. The original RuntimeError, failed outcome, 15s wait and 90s CTest limit remain. Existing
selector, import/upgrade, writer/read-only, input, Save/recovery, pixel and cleanup behavior is
unchanged. The first two selector helpers and other fixture callers retain their own scope.

This reuses the existing private evidence helper; its implementation and the success path are
unchanged. It adds no public API, authoring setter, rendering policy, compiler shortcut or retry.

## Validation and limits

Static syntax/AST-diff, documentation links/bilingual pair and whitespace checks are recorded
with the PR. The later manual Build47017651752 at exact sourcee1 runs the controlled real-Editor
negative verifier successfully in both Linux jobs (20.08s/20.54s), including owning process identity,
mapped X11 window after the failed wait, raw streams and archive data. The original fixture still
fails with exit1; its negative verifier passes. See [the ordered source-bound review](ED-WF-05-08-09-Hosted-2026-12-03.md).
Executor archive inspection and full later-head CI remain pending; the original full sourcee1 Build
fails a separate cooked-product assertion. No local CMake/CTest/packaging/native run occurred.

The original source56 overlay remains separately preserved and unpublished. Its complete
Development result was 568/574, six failures, zero skips/retries, 7253.09s, exit8. The self-contained
3668-payload cohort manifest is
`136685b5117e902f71ff7034245823bdcb41579f482972dd271c85fc5c4b512d`.
The original display-specific 86-payload failure manifest is
`8790fcb4b86246982cda027c080429ac02e84e2c86535e5e9e45a01932120071`.
Those older sources/results do not validate this newer main-based callback.

ED-WF-05/08/09 remain unaccepted; workflow6/9, graphical Editor0/8, TwoD9/11 and other owners
are unchanged. The old source55/source50 records, independent SDK measurements and platform/
physical/profile gaps retain their stated scope.
