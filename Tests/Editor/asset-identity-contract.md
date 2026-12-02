# Persistent asset identity

New ordinary sources admitted by `PersistentReadWrite`, including `.scene` files indexed through
`ImportSavedScene`, receive random 128-bit asset UUIDs. Source paths and bytes do not seed the
allocator. Nonzero IDs must be free in the current index; allocation is bounded to eight attempts
and fails explicitly on unavailable randomness or exhaustion, without a path-derived fallback.
The source's ordinary schema-1 `.meta` persists the UUID. No public ABI or metadata schema changes.

Existing sidecars remain byte-for-byte authoritative, including IDs originally derived from paths.
There is no automatic project migration. Self-identifying Atlas, Clip and Sprite sources continue
to use their embedded UUID, with the existing duplicate/mismatch rejection. Read-only imports never
allocate identities. `DerivedFromPath` remains the legacy, non-persistent `ImportTree` default for
programmatic callers; the Editor explicitly requests persistent indexing.

Source/sidecar rename, move and Undo retain identity. Copying an ordinary source without its sidecar
or losing its metadata creates a new asset identity, even with identical bytes at a previously used path. Recovery means
restoring the original sidecar, not recomputing it. Copying duplicate sidecars into an index fails
without rewriting them or replacing the last good index. Content hashes and deterministic cooked
artifacts for a fixed saved identity are separate concerns from first-time UUID allocation.

## Regression coverage

`editor.asset_identity` covers:

- Equal relative paths and source bytes in independent roots receive distinct persistent UUIDs.
- The explicit compatibility path remains deterministic and writes no metadata.
- Reindex and read-only reopen retain exact saved metadata.
- Source/sidecar rename and Unicode project-root relocation preserve UUIDs.
- Source-only copies allocate distinct IDs; read-only missing metadata rejects without mutation.
- Sixteen replacements at a reused source path cannot revive the previous or path-derived ID.
- Existing schema-1 path-derived identities remain unchanged; copied duplicate IDs reject.
- Incremental scene Save, Save As, rename, missing metadata and tree reopen preserve the applicable
  old identity or allocate a distinct new one.

Existing `editor.asset_source`, `editor.scene_file_contract`, `editor.external_scene_save_contract`,
`editor.mesh_import`, and optional Sprite/Atlas/Clip source tests retain their own assertions and
deadlines. These cover the surrounding import, Content transaction and embedded-identity paths.

## Validation status

Compiled tests and native acceptance are **NOT RUN** for this change. The repository's manual build
policy requires a user-initiated GitHub Action; no local configure/build/CTest or workflow dispatch
is started automatically. The new target is registered in the ordinary Editor CTest suite and must
pass with the complete applicable Linux Development gate in that manual run. No Windows, macOS,
physical-host or milestone acceptance is claimed.
