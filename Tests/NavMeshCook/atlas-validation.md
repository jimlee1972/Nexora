# One-bake tile atlas — selected Linux native acceptance ✅

The [optional cooker contract](../../Engine/NavMeshCook/README.md#one-bake-exact-seam-tile-atlas)
adds bounded row-major partitioning of one existing native Recast domain. Cook quotas, AI/Runtime
boundaries and NXNM bytes/45-degree/area/manifold gates remain unchanged.

`navmesh_cook.native_atlas` uses actual native floor and asymmetric sloped source bakes. Independent
world-space area/perimeter and bitwise edge incidence checks detect missing slivers, unmatched
interior edges and T-junctions. Cases cover all 24 four-cell publication orders, forward/reverse/
four-cell-corner routes, genuine fractional lattice seam endpoints with 3D height, distinct stacked layers without vertical paths, canonical repeat
bytes, legacy one-cell byte equality, explicit empty cells, 32-cell admission/routes, invalid grid/
key/profile/source refusal without partial output, owning Core cook after caller input release,
actual directory files/streamer workers, scheduled query/funnel consumption and unload/reload epochs.

```text
RECAST_ATLAS exact_seams=1 fractions=1 layers=1 area_boundary=1 order=1 quota32=1 core_stream=1 epochs=1
```

With the cooker enabled, the existing client Runtime cell test additionally uses actual four-cell
atlas files, StreamingManager grants, Core reads and scheduled cross-seam query. It refuses
unselected still-resident cells during bounded retirement, then restores ready seam consumption
on renewed demand. Only the test links the optional cooker; Runtime/AIIntegration retain their
original dependency closure. Marker:

```text
RECAST_ATLAS_RUNTIME mapped=1 seam_route=1 retirement_gate=1
```

Native acceptance passed ✅ at exact source `8524a9fe96694a13fd4f9fdf0ea8b6568ed86dab` in
[manual Cloud Action 47322878951](https://github.com/jimlee1972/Nexora/actions/runs/47322878951): 71 client/32 headless per link mode,
206 required executions, zero skips/failures/errors. All four passed the actual atlas proof marker
and updated optional SDK/source graphs; both clients passed actual Runtime atlas retirement gating.
Downloaded JSON/JUnit independently verified exact source/recipe/required names, atlas and Runtime
markers, actual Recast/header/library and retained ONNX/FFmpeg/ICU/font identities, linked codec/ICU
versions and both client optional-module stripping checks.
[PR889](https://github.com/jimlee1972/Nexora/pull/889) merged as `ac137502cc10b584c8e436b98757dc3b227f2fe3` with the identical tested tree.
The [durable receipt](../Hardening/recast-atlas-native-acceptance-2026-12-04.json) retains four
actual successful jobs and verified artifact/evidence/SDK hashes. Native GPU/2D matrices were
unselected and their historical acceptance scope is unchanged.

Strict manual Cloud requires 71 client/32 headless cases per link
mode (206 total), retaining the prior 202 cases; all four execute the native atlas case and updated
actual Cook.cpp/Atlas.cpp optional SDK/source graphs. Both clients require the actual Runtime
marker. Actual Recast/header/library and retained SDK/JSON/JUnit identities remain mandatory.
No local native configure/build/CTest was run. This does not certify independently padded native
tile bakes, larger domains, arbitrary mixed-cook revisions, detail/dynamic obstacles, production
world catalogs/rollout, physical/non-Linux devices or full V2-M7.
