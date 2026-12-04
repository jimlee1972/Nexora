# Read-only failed cook postmortems

The manual [Editor Evidence Audit](../../.github/workflows/editor-evidence-audit.yml) offers
`distributed-cook-failure` for an already completed failed mimalloc job's scoped JSON artifact.
The original full run may still be running. Its exact repository/source/run/job/attempt/role,
artifact name, size and SHA-256 must match. Only bounded regular JSON postmortems are inspected;
archive contents are never executed. Eight pure ZIP/JSON/metadata refusal guards run in this mode.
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
Its data inspection and cause classification remain pending. No original argv, subprocess15s,
lease3000ms, concurrent-worker count, retry/output/publication assertion or CTest deadline changes.
The earlier85fa Windows failure, readiness, ray, image/nativeOS2x/physical and full-parent gates
remain independent and unaccepted. Later passes cannot classify this failure.
