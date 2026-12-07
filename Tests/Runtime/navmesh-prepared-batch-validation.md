# Runtime prepared NavMesh batch validation

Status: implementation authored; native tests and full acceptance **NOT RUN**. PR compilation
checks only compile/link with `BUILD_TESTING=OFF`; it does not compile or execute these test targets.
Historical [raw batch acceptance](../AI/navmesh-batch-validation.md) applies only to its recorded
source and does not certify this Runtime API. No new full-validation receipt is claimed.

`NavMeshCellStreamer::ApplyPreparedTiles(updates)` admits 1–32 immutable prepared tiles against
mapped IDs, the last accepted Synchronize selection and exact current desired keys. The host first
synchronizes actual Runtime residency/pins, and explicitly calls UpdateRevisions when changing keys.
Selection is a snapshot: changes to the manager require another successful Synchronize before this
API may be used for the changed demand. The host serializes calls and retains source/module/pool
lifetimes. No collision readiness, content authenticity or content/collision transaction is inferred.
Existing resident revisions must be strictly older than their prepared replacements; unchanged ready
tiles must be omitted. The existing raw revision fence cannot be bypassed with different geometry
under the same key.

Other selected current-key pending requests reserve capacity alongside physical residents. Prepared
updates cannot consume their slots. An affected pending reservation is counted once, and old physical
residents remain charged until ordinary bounded retirement. Failure or allocation exceptions preserve
the entire mesh, generation, failure latches, desired/requested keys, cancellation, tracking and frame.
Success publishes one topology/generation via the existing raw transaction, then clears affected
failure latches without throwing. Affected reads are cancelled only after commit; their original
pending IDs and charges remain until normal collection. Unaffected reads continue normally.

This explicit synchronous operation is outside Synchronize's two-publication/two-unload work budget.
It does not advance tick/dispatch clocks, rewrite Metrics, change the fixed catalog/desired revisions,
remove residents, read a source, submit/wait for jobs or grant mutable Mesh access. Old raw geometry
may stay resident after desired-key changes but owner Locate/Resolve/route/follower gates mask it.
Successful publication invalidates old paths and scheduler results by generation. Geometry readiness
continues to be distinct from host collision readiness. Metrics remains the last accepted frame;
IsReady/IsFailed are live observations.

Authored manual regressions (not executed):

| Case | Intended independent observations |
| --- | --- |
| `runtime.v2_m7_navmesh_prepared_batch` | Real Runtime grants, gated actual directory/Core reads, geometry refusal without cancellation, one batch publication, late-byte suppression, changed exact seams, old scheduler snapshots, follower holds/fresh movement and explicit collision unavailability |
| `runtime.v2_m7_navmesh_prepared_batch_limits` | Selection/key/duplicate/size refusal; affected-only cancellation and unaffected file success; full 32-tile publication; four occupied cells replacing bounded retirees; reservation refusal even when the physical candidate would fit; retry after retirement |
| `runtime.v2_m7_navmesh_prepared_batch_faults` | Missing-file failure latch conservation/recovery; every counted transaction allocation failure preserves physical geometry/path, desired-key masking, input and metrics; unchanged-input retry |

The cases are registered with the existing bridge + Large World test guards and required in the
manual Cloud client recipe. Allocation interception is intended for the selected Linux client
profiles; other hosts require their own evidence. Existing raw mesh and cell/follower/revision tests
remain registered unchanged. No local configure/build/CTest, extra workflow dispatch, native/device
acceptance, packaging or publication was performed for this change. Coherent Runtime content/collision
rollout, production navigation, target GPU/device performance and full V2-M7/parent remain open.
