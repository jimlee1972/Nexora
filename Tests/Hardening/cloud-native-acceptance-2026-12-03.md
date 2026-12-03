# Selected Linux cloud acceptance — 2026-12-03

✅ Four explicitly requested Linux native integration profiles passed on merged main source
`6401bd554ea569140d8901dd1fe90d2825c70d4f` in
[Action 47047092059](https://github.com/jimlee1972/Nexora/actions/runs/47047092059).
[PR849](https://github.com/jimlee1972/Nexora/pull/849) repaired source snapshots and nested workflow
permissions; it was merged externally before the general Build finished. Its merged source was
then validated independently by the four-profile Action above.

| Profile | Link mode | Required cases passed | Skipped / failed |
| --- | --- | --- | --- |
| Client | Modular | 27 | 0 / 0 |
| Client | Monolithic | 27 | 0 / 0 |
| Headless | Modular | 16 | 0 / 0 |
| Headless | Monolithic | 16 | 0 / 0 |

The 86 case executions include native and script contract/service checks. All four downloaded
Actions artifact ZIPs were checked independently: source SHA, recipe SHA256, exact JUnit case set,
no skip/failure/error nodes, and successful summary status. Both client artifacts additionally
prove Runtime remains present when RuntimeText and MediaStreaming are stripped. Artifact IDs,
source identity and digest are recorded in the [machine-readable receipt](cloud-native-acceptance-2026-12-03.json).
The receipt summarizes actual Actions artifacts; it is not a cryptographic runner attestation.

This receipt remains bound to source `6401bd55`. A later Runtime-cell navigation bridge adds
one required client case; that addition needs its own [native evidence](../Runtime/navmesh-cell-streaming-validation.md)
and is not accepted by the historical 86 executions above.

The selected recipe covers Core navigation jobs and cooked NavMesh, actual UDP/DTLS/process and
remote diagnostics, signed LiveOps/Ed25519, authenticated DDC/build workers/Slang, CPU character
pose/motor and authored root-translation/window warping, native text shaping and VOD HTTP/ABR
fixtures. See the exact list in [CloudAcceptance.json](../../Tools/Hardening/CloudAcceptance.json).
The root-window test directly consumes the actual CharacterPoseRuntime; the existing motor
reference is a separate case. Neither implies production graph or collision-adaptive warping.

The short headless integration case requests three seconds plus the observation margin. It is
not the standalone 60-second profile or a 24h soak. Full V2/M8/M9/M12, complete reference projects,
GPU/device/thermal, production hosting, full text layout and codec/DRM/live-media gates remain open.
The [general Build 47045982090](https://github.com/jimlee1972/Nexora/actions/runs/47045982090)
at pre-merge source `1ff30a27` is separate evidence; its status must not be inferred from this
four-profile result. The later main-only CI-audit changes did not alter the selected native sources
or recipe. No local configure/build/CTest was executed.
