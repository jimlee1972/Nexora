# One-bake tile atlas — native validation pending

The [optional cooker contract](../../Engine/NavMeshCook/README.md#one-bake-exact-seam-tile-atlas)
adds bounded row-major partitioning of one existing native Recast domain. Cook quotas, AI/Runtime
boundaries and NXNM bytes/45-degree/area/manifold gates remain unchanged.

`navmesh_cook.native_atlas` uses actual native floor and asymmetric sloped source bakes. Independent
world-space area/perimeter and bitwise edge incidence checks detect missing slivers, unmatched
interior edges and T-junctions. Cases cover all24 four-cell publication orders, forward/reverse/
four-cell-corner routes, genuine fractional lattice seam endpoints with3D height, distinct stacked layers without vertical paths, canonical repeat
bytes, legacy one-cell byte equality, explicit empty cells,32-cell admission/routes, invalid grid/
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

Native acceptance is pending. Strict manual Cloud requires71 client/32 headless cases per link
mode (206 total), retaining the prior202 cases; all four execute the native atlas case and updated
actual Cook.cpp/Atlas.cpp optional SDK/source graphs. Both clients require the actual Runtime
marker. Actual Recast/header/library and retained SDK/JSON/JUnit identities remain mandatory.
No local native configure/build/CTest was run. This does not certify independently padded native
tile bakes, larger domains, arbitrary mixed-cook revisions, detail/dynamic obstacles, production
world catalogs/rollout, physical/non-Linux devices or full V2-M7.
