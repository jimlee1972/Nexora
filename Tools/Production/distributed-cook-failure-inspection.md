# Read-only failed cook postmortems

## Stopped service stderr — source integration and native validation pending

Original source`c5aade96` / manual47456901464 / Windows mimalloc145472747563 remains failed:
346=337 passed+8 original skips+one `build.distributed_cook_workers` failure (6.99s).
Source-bound read-only collector47459693511/job145481892709 passed64 guards and inspected
original diagnostic artifact15906701717 (4,162bytes, SHA-256
`95c24bccad9190d4b99adbddd2ae4a2b06cc195eb3c45c73c50869f258b72d6a`). Three actual reports
retain two workers with exit1/expected0, stdout `unavailable/status503`, empty stderr and the
matching last-completed worker memo. The service snapshot after normal teardown has process-1
complete and process-0 running, both attempt1. Two independent401-control reports remain separate.
These observations do not distinguish transport/server/response/deadline causes. No original
native acceptance, worker deadline or failed result is replaced.

The isolated test-only adaptation adds an optional `after_stop` hook to the existing service
fixture. It runs after the original stop/wait and before original stream closure, only after
readiness parsing. Default callers are unchanged. The cook fixture retains one latest stopped
DistributedBuild.py process identity and at most64KiB redacted stderr in memory; successful tests
write no new report. Both actual service-token and fixture-token/lease-shaped text are redacted;
foreign/missing token or unsupported capture is visibly omitted. Nonblocking reads never drain
a live service or wait for another pipe writer; would-block data is omitted rather than declared
empty. New optional `last_stopped_service` fields bind original stop phase, PID, exit and monotonic
capture time, stderr bounds and read state. Losing the fixture token later omits cached context.
Existing artifacts without this field remain valid, and private/partial/unbounded fields reject.

Twenty producer and thirteen reader pure guards pass locally, retaining every original14/9 test
AST. They start no service, worker, cook, SDK or native program. The existing real401 hosted
control gains assertions for the same stopped-service observation without launching another
fixture; that control and whole-source native qualification remain pending. Original service
readiness10s, stop5s+5s, worker15s, client1s, lease3000ms, two concurrent workers, request/argv,
retry/publication/output assertions and production DistributedBuild.py bytes stay unchanged.
The standard six source/compiler-close audit suites still total55; the expanded diagnostic reader
would run68 guards at its new source. Current accepted native sources are untouched.


The manual [Editor Evidence Audit](../../.github/workflows/editor-evidence-audit.yml) offers
`distributed-cook-failure` for an already completed failed mimalloc job's scoped JSON artifact.
The original full run may still be running. Its exact repository/source/run/job/attempt/role,
artifact name, size and SHA-256 must match. Only bounded regular JSON postmortems are inspected;
archive contents are never executed. Nine pure ZIP/JSON/metadata refusal guards run in this mode.
The existing successful Editor package/source/compiler-close contracts retain their own success
requirements and55 parsing guards.

The [reader](../Build/AuditDistributedCookFailureEvidence.py) requires an original uncontrolled
fixture failure as well as any independent control reports. Control-only artifacts cannot stand
in for that failure. Reports retain the producer's bounded redacted streams and public queue
columns; raw databases, request/payload/lease fields and token files are refused. Missing-token
and bounded-state omissions remain visible. This is diagnostic evidence, never an original
acceptance pass or replacement. It starts no worker/service/SDK/Editor/cook or native test.

Original source`9201642452d107da868ef49eceded954c0689384`,
[manual Build47321357973](https://github.com/jimlee1972/Nexora/actions/runs/47321357973), attempt1,
macOS mimalloc job145001777669 fails the unchanged `build.distributed_cook_workers` retry-budget
assertion with `KeyError: 'attempt'` in6.06s:317registered=310passed+6skipped+1failed. Its worker
exit expectation passed, but the returned JSON lacks `attempt`; the existing worker exception
hook did not retain that otherwise accepted result. The fixture report was preserved after normal
service teardown in artifact15834236821 (2,941bytes; SHA-256
`27d48373e81716e64f9f6c887bc395d2b886bf3dee14430b5e9256cf279e93b1`).
✅ Read-only [audit47325975956](https://github.com/jimlee1972/Nexora/actions/runs/47325975956)
at collector source`86d63339f05d6ddd702694d30b3bf35ba082f496` passed55 existing plus8 diagnostic
guards. It verified original ZIP size/digest and three JSON members: one actual KeyError fixture
(4,605bytes, SHA-256`cac2c207fe952082b9f488cda0fe321dc4ffb191956f34958b2f461f1dc96da7`)
and two separately marked control reports. The actual service row for the failing work identity
is still `running`, attempt2, with no recorded failure error at normal teardown. The original
worker JSON/status was not retained, so the transport/coordinator/executor cause remains
unclassified. The original native failure is preserved; this audit executed no native test.

The test-only postmortem now optionally retains one bounded redacted `last_completed_worker`
observation. A matched process exit followed by a caller's missing-field assertion therefore
preserves the actual completed CLI JSON/status. Only the latest completed observation is retained;
success writes no report. A missing token at fixture reporting omits even cached context. The
reader accepts this optional field with the same stream/exit/deadline bounds and still requires
an actual uncontrolled fixture failure. Original920 evidence lacks this field and is not repaired
retroactively. New-source hosted acceptance remains pending. No original argv, subprocess15s,
lease3000ms, concurrent-worker count, retry/output/publication assertion or CTest deadline changes.
The existing real401/exit1 negative control additionally checks this cached observation against
the original worker report after fixture cleanup; that strengthened diagnostic assertion also
awaits new-source hosted acceptance. It starts no additional service or worker fixture.
The earlier85fa Windows failure, readiness, ray, image/nativeOS2x/physical and full-parent gates
remain independent and unaccepted. Later passes cannot classify this failure.

[Source-bound original failure and actual inspection receipt](distributed-cook-macos-failure-2026-12-04.json) retains the three validated JSON records and independent collector metadata.

The same original Build also failed Windows Vulkan shipping job145001777154 during
`actions/upload-artifact` finalization. The log records111,262,781 uploaded bytes and ZIP SHA-256
`75cf53eb68882d4240b7e25efb3405ccb1b01ce737c6ae203b1ea3c75a41f8b5`, followed by five
failed finalization attempts returning invalid JSON. Upload transmission and a logged digest do
not establish a finalized or accepted artifact. This independent failure remains preserved;
no workflow retry, native rerun, cancellation or successful full-Build claim replaces it.
