# Nexora V1 Visual Identity Showcase Roadmap

Stage handoff (2026-10-10): paused at the operator request after the verified DX12/Vulkan performance and physical delivery update. The Windows recorder still captures at 10 FPS; a 30 FPS cadence draft is not applied or accepted. Full concept-art revision, final paced budget and same-version movies remain open. [Status](../../Apps/Showcase/evidence/Windows-DX12-Target-Reuse-Local-2026-10-10/status.zh-TW.md).

✅ Committed DX12 target reuse `7c4534b8` passes Windows 125/125, all 18 exact-source hosted Build 2105 jobs and all 18 GTX 960 Shipping quality reports. Standard DX12 improves from 51.71–55.16 to 131.52–134.91 FPS; unpaused Standard/UI is 133.43 FPS DX12 and 126.30 FPS Vulkan. Both requested-vsync-on runs average 60 FPS, retaining p99 18.04 / 18.24 ms. Repaired Vulkan Build 2092 also passes all 18 jobs. Both same-artifact physical tours pass (74 captures and 51 checksums each); final 16.7 ms budget, full concept-art acceptance and current movies remain open (VIS 5/7). [Evidence](../../Apps/Showcase/evidence/Windows-DX12-Target-Reuse-Local-2026-10-10/acceptance.md).

Earlier entries below preserve candidate status at collection time. The current stage status and accepted source are recorded above; old pending items do not override the latest measured/CI results.

✅ DX12 completed-slot target reuse passes complete initialized Windows configure/build/CTest 125/125 (444.81 s), including both unchanged native PBR fixtures. Recorded prior-state transitions, bounded slot ownership and every effect remain; exact-source hosted CI and Shipping/immediate/paced/live throughput are still pending. Final VIS-M6/visual acceptance stays open. [Evidence](../../Apps/Showcase/evidence/Windows-DX12-Target-Reuse-Local-2026-10-10/acceptance.md).

✅ Repaired Shipping `5aa60d5c` passes GTX 960 physical-monitor interaction/full-tour acceptance: 74 captures, 51 checksums, observed 210.013 seconds and no fallback/software/issues. Its exact-source Linux Xvfb core/native synchronization validation also passes; other CI jobs remain pending. Final concept parity and hardware budgets remain open.

DX12 completed-slot target reuse is in progress under `nexora-82p.16`, retaining explicit prior-state transitions and original scene/effect/pixel budgets. Latest native Player main `16c2c980` is integrated at `bba5db85`. DX12 source and performance validation are pending; this does not complete VIS-M6.

Committed synchronization-repair Shipping `5aa60d5c` passes package/headless and all 18 GTX 960 quality reports: Vulkan Standard 116.48–122.25 FPS, DX12 51.71–55.16 FPS. Unpaused Standard/UI is 119.55 FPS Vulkan with vsync off and 59.73 with vsync on (paced p99 24.88 ms retained); DX12 remains about 52 FPS. Corrected-source hosted synchronization CI is queued/in progress. Source validation, final concept parity and overall frame-time budget remain open.

✅ The integrated-main Vulkan synchronization repair passes complete Windows configure/build/CTest 125/125 (482.59 s), including both unchanged native PBR pixel fixtures. Two CTest workers avoid the earlier memory-wrapper timeouts without changing any limits. Repaired exact-source Linux synchronization CI and new Shipping/paced/live performance remain pending; final art and hardware acceptance stay open.

Target-reuse source `0fd292cc` fails hosted Linux Xvfb synchronization validation (run [37968144564](https://github.com/jimlee1972/Nexora/actions/runs/37968144564)): sampled-color `WRITE_AFTER_READ` and reused-depth `WRITE_AFTER_WRITE`. Windows pixel/physical/performance results remain scoped observations; source acceptance and merge are withheld while reuse barriers and early/late depth dependencies are repaired. VIS remains 5/7.

✅ The compatible Vulkan offscreen-target reuse candidate passes Windows configure/build/CTest 123/123 (213.17 s), including both native PBR pixel fixtures, and Shipping/isolated-headless verification. All 18 GTX 960 quality reports validate: Vulkan Standard 125.99–126.19 FPS (p99 8.96–10.17 ms), DX12 Standard 59.87–60.56 FPS (p99 17.96–19.96 ms). Longer opt-in Vulkan GPU mean is 7.88 ms and process CPU mean 6.28 ms. The rebuilt committed 0fd292cc Vulkan physical gate passes 74 captures/51 checksums and an observed 210.028-second tour; a same-artifact 1,200-frame live/UI run averages 123.92 FPS (p99 12.14 ms). Target-reuse exact-head CI, final concept parity and overall hardware budget remain open. [Evidence](../../Apps/Showcase/evidence/Windows-Vulkan-Target-Reuse-Local-2026-10-10/acceptance.md).

The identified `bb0c96f0` GTX 960 matrix retains all 18 runs: DX12 Standard 60.20–60.73 FPS (p99 18.89–20.48 ms), Vulkan Standard 37.51–40.11 FPS (p99 35.15–37.66 ms). A stable 16.7 ms budget and final concept parity remain unaccepted. The opt-in completed-GPU diagnostic candidate passes local Windows 122/122 (234.54 s), Shipping and native/default/headless comparisons: Vulkan GPU mean 9.24 ms versus wall mean 26.85 ms; DX12 retains a 272.02 ms wall p99 outlier. The diagnostic commit 5f59f934 passes all 18 hosted Build 2074 jobs; default benchmark timing policy remains unchanged.

The committed `bb0c96f0` candidate passes both physical GTX 960 interaction/full-tour gates (74 captures and 51 checksums each) and all 18 exact-head hosted Build 2069 jobs. Final art, stable frame-time budget and corrected-candidate visual movies remain open.

✅ The comprehensive Windows courtyard candidate passes local Development configure/build/CTest 122/122 (249.24 s), with the same geometry budgets and verified native DX12/Vulkan fixed views. Composition, weathering, bronze, crystal, foliage and sunset balance are revised; final concept parity and stable hardware frame-time acceptance remain open. Evidence: `Apps/Showcase/evidence/Windows-V1-Concept-Revision-Local-2026-10-10/`.

Windows target continuation: native Shipping optimization, finite validation and adjacent material binding reuse improve measured throughput, but retained Standard outliers reach 149.83 ms DX12 and 419.94 ms Vulkan p99. Stable 60 FPS is not accepted. The integrated `ab7b4f32` base passes all 18 hosted CI jobs and local Windows 122/122; the comprehensive concept-art revision and its final native measurements/review remain pending. Evidence: `Apps/Showcase/evidence/Windows-V1-Visual-Local-2026-10-09/performance-baseline/`. VIS stays 5/7.

✅ The finite-validation candidate passes full Windows Development configure/build and 113/113 CTest (211.00 s), including binary32 classification/rejection coverage and native DX12 PBR. Final Linux CI and physical art/performance acceptance remain open.

Windows GTX 960 performance investigation (2026-10-09): unchanged-scene DX12/Vulkan three-tier, three-repeat matrices are retained before and after explicit Shipping compiler optimization. The native MSVC build and all 36 collection runs succeed, but the optimized candidate still misses the provisional 60 FPS target. The operator requests a full art revision toward the approved concept; final art, performance budget and same-version delivery remain open (VIS 5/7). [Performance evidence](../../Apps/Showcase/evidence/Windows-V1-Visual-Local-2026-10-09/performance-baseline/acceptance.md).

✅ Windows current-main Development configure/build and full 113/113 CTest pass (296.04 s), including native DX12 PBR, prepared/external scene save and owning Runtime capture. Integrated source restores admitted APIs and accurately reports DX12 presentation mode. Linux CI and final same-version Windows Shipping, physical art, quality budgets and video remain pending; VIS stays 5/7. [Integration evidence](../../Apps/Showcase/evidence/Windows-V1-Visual-Local-2026-10-09/integration/acceptance.md).

Windows local continuation (2026-10-09): MSVC C2026 in generated Slang-to-HLSL storage is repaired
without changing shader bytes. Full Development build and DX12 native PBR recheck pass; the initial
95/99 CTest run's four failures all pass focused rechecks after canonical-LF, VS/Ninja environment
and unobscured capture corrections. Linux full gate, final same-version physical DX12/Vulkan art,
performance and tour delivery remain in progress; VIS stays 5/7.
[Evidence](../../Apps/Showcase/evidence/Windows-V1-Visual-Local-2026-10-09/core-fix/acceptance.md).

✅ Standard/High floating HDR environment intensity decreases from 2.4 to 1.8 to deepen the courtyard stone shadows while retaining the authored direct light. Basic still omits IBL. Original sky source/atlas, floating diffuse/specular/BRDF payloads, resource headers, HDR sun, key/point lights, crystal/mote radiance, bloom, geometry and shared animation clock remain intact. Fixed native shots retain before/after comparisons, with an open-sky region pixel-exact. Standard remains 62,557 vertices, 142,488 indices, 395 batches, 48 materials and 4,041 source foliage quads. Full Linux configure/build and 111/111 tests pass (141.78 s, core/sync validation). Frozen Shipping native acceptance, exact wind/reflection/occlusion restoration and a real 100-second animated tour pass (101.32 s wall time). Freeze `1dd920094dc339ddc90ce5955543447355d056ef`; evidence: `Apps/Showcase/evidence/VIS-IBL-Fill-Balance-Linux-2026-10-08/`. Reference parity and physical target acceptance remain open (VIS 5/7).

✅ Mote integration preserves accepted main `e05af4b9a102`, including Animation inertial pose blending and the Editor distinct-DPI evidence contract. The mote geometry source and all three fixed native art images retain the preceding mote version exactly. Full Linux configure/build and 111/111 tests pass (145.47 s, core/sync validation), together with the general Monolithic Shipping build, frozen Showcase Shipping native acceptance, exact wind/reflection/occlusion restoration and a real 100-second animated tour (101.29 s wall time). Final freeze `d01541bed0d4b4ec3c06135b121ab44bb627b8d9`; integrated evidence: `Apps/Showcase/evidence/VIS-Crystal-Mote-Scale-Linux-2026-10-08/integration/`. Earlier mote and sky production evidence remain independently retained. Reference parity and physical target acceptance remain open (VIS 5/7).

✅ Crystal mote cards shrink from 0.025 to 0.015 world-unit half-width and from 0.05 to 0.03 height for a finer luminous silhouette. The 24/48/96 counts, orbital and vertical trajectories, HDR radiance, texture, shared animation clock and native effects retain their original values. Fixed paused native before/after shots isolate the smaller motes and their existing reflection/bloom response. Standard remains 62,557 vertices, 142,488 indices, 395 batches, 48 materials and 4,041 source foliage quads. Full Linux configure/build and 110/110 tests pass (143.86 s, core/sync validation). Frozen Shipping native acceptance, exact wind/reflection/occlusion restoration and a real 100-second animated tour pass (101.03 s wall time). Freeze `b5d6120c26508f7f0e2236d640a8af6f50a00ee2`; evidence: `Apps/Showcase/evidence/VIS-Crystal-Mote-Scale-Linux-2026-10-08/`. Reference parity and physical target acceptance remain open (VIS 5/7).

✅ Visible sky emission uses a 0.65 multiplier instead of 1.0 for clearer authored cloud tonal separation; the reflected sky inherits the same value. Original sky PNG/atlas, floating HDR IBL, generated resource headers, geometric HDR sun, key light, crystal radiance, geometry and shared animation retain their original values. An opaque stone region remains pixel-exact in the fixed native comparison. Full Linux configure/build and 110/110 tests pass (138.94 s, core/sync validation); frozen Shipping native acceptance, exact wind/reflection/occlusion restoration and a real 100-second animated tour pass (101.38 s wall time). Standard remains 62,557 vertices, 142,488 indices, 395 batches, 48 materials and 4,041 source foliage quads. Freeze `f90613ed665fd769be1ea6ed03cdd91d65f7e48b`; evidence: `Apps/Showcase/evidence/VIS-Sky-Brightness-Balance-Linux-2026-10-08/`. The sky image is an authored LDR source; native RGBA16F HDR, geometric sun and crystal bloom remain active. Reference parity and physical target acceptance remain open (VIS 5/7).

✅ The crystal basin keeps its stone body while twelve existing three-segment ribs use the authored aged-bronze material. Separating the ranges adds one source and one reflected batch; positions, normals, tangents, indices, materials, lights and animation remain intact. Fixed native differences are bounded to the rib area and reflected foreground. Full Linux configure/build and 110/110 tests pass (139.01 s, core/sync validation); frozen Shipping native acceptance, exact wind/reflection/occlusion restoration and a real 100-second animated tour pass (101.15 s wall time). Standard retains 62,557 vertices, 142,488 indices, 395 batches, 48 materials and 4,041 source foliage quads. Freeze `2b10bf3cf387b8a97f9999add83b3b1e7c4434d7`; evidence: `Apps/Showcase/evidence/VIS-Basin-Bronze-Ribs-Linux-2026-10-08/`. Reference parity and physical target acceptance remain open (VIS 5/7).

✅ Climbing ivy on six arcade columns uses ten twelve-leaf vines instead of six seven-leaf vines; vertical spacing decreases from 0.62 to 0.36 world units. Original column positions, leaf dimensions, folded-card authoring, alpha texture, root-anchored wind, materials and other plants remain intact. The 468 additional leaf quads reuse native shadows and planar reflection. Full Linux configure/build and 110/110 tests pass (141.20 s, core/sync validation); frozen Shipping native acceptance, exact wind/reflection/occlusion restoration and a real 100-second animated tour pass (101.18 s wall time). Standard uses 62,557 vertices, 142,488 indices, 393 batches, 48 materials and 4,041 source foliage quads. Freeze `bdb418ce0da0f8de341857472bcaccf55bba2593`; evidence: `Apps/Showcase/evidence/VIS-Column-Ivy-Density-Linux-2026-10-08/`. Reference parity and physical target acceptance remain open (VIS 5/7).

✅ Bronze-collar release preserves accepted main `720dd5304ee3`, including synchronized TRS pose graphs and Windows Editor evidence recording. Full Linux configure/build and 110/110 tests pass (137.23 s, core/sync validation); Full Monolithic Shipping configure/build passes. Frozen Showcase Shipping native acceptance, exact wind/reflection/occlusion restoration and a real 100-second animated tour pass (101.00 s wall time). All three fixed native art PNGs remain byte-identical to the preceding collar candidate. Freeze `d9a7c63086456ef93508f83f3c9c100e0075ccf0`; evidence: `Apps/Showcase/evidence/VIS-Bronze-Collar-Width-Linux-2026-10-08/integration/`. Reference parity and physical target acceptance remain open (VIS 5/7).

✅ Four existing bronze device collars widen from 0.07 to 0.15 radians. Shared annular-wedge authoring recomputes positions and transformed normals; radial/depth dimensions, rivets, glyphs, materials, lighting, geometry counts, device yaw and reflection remain intact. Full Linux configure/build and 109/109 tests pass (137.21 s, core/sync validation); frozen Shipping native acceptance, exact wind/reflection/occlusion restoration and a real 100-second animated tour pass (101.04 s wall time). The first isolated native-window attempt failed before screenshots; diagnostics are retained and the same frozen executable passed the complete rerun. Freeze `d33e87094a673e74973ec886462ac6fcc9c39691`; evidence: `Apps/Showcase/evidence/VIS-Bronze-Collar-Width-Linux-2026-10-08/`. Reference parity and physical target acceptance remain open (VIS 5/7).

✅ Existing ceramic vessels move behind the foreground from XZ (-3.5,2.5)/(3.5,2.5) to (-4.7,0)/(4.0,0), with a 0.13-world-unit lift onto the paving. Bodies, handles, bands and motifs share translation; normals, tangents, geometry counts, materials and nearby vegetation remain intact. Full Linux configure/build and 109/109 tests pass (138.89 s, core/sync validation); frozen Shipping native acceptance, exact wind/reflection/occlusion restoration and a real 100-second animated tour pass (101.39 s wall time). Freeze `da703f33fa6c3a9320dbf607b061c518831a9859`; evidence: `Apps/Showcase/evidence/VIS-Vessel-Framing-Linux-2026-10-08/`. Reference parity and physical target acceptance remain open (VIS 5/7).

✅ Authored bronze uses base-color multiplier (1.0,0.95,0.85) instead of (0.8,0.65,0.4), revealing source gold/patina and metallic highlights. Metallic=1, roughness=0.4, textures, normals, lighting, HDR emission, geometry and reflected material inheritance retain their original values. Full Linux configure/build and 109/109 tests pass (137.43 s, core/sync validation); frozen Shipping native acceptance, exact wind/reflection/occlusion restoration and a real 100-second animated tour pass (100.95 s wall time). Freeze `9d7298bed7ccaff24609ae2184753f574948960b`; evidence: `Apps/Showcase/evidence/VIS-Bronze-Color-Balance-Linux-2026-10-08/`. Reference parity and physical target acceptance remain open (VIS 5/7).

✅ Worn-paving release preserves accepted Editor/Animation/Runtime main integration. Full Linux configure/build and 109/109 tests pass (134.89 s, core/sync validation); Full Monolithic Shipping configure/build passes. Frozen Showcase Shipping native acceptance, exact wind/reflection/occlusion restoration and a real 100-second animated tour pass (100.88 s wall time). All three fixed native art images remain byte-identical to the preceding paving candidate. Freeze `da9243961d1352176349aa48f0ed22fd98924f50`; evidence: `Apps/Showcase/evidence/VIS-Paving-Worn-Edges-Linux-2026-10-08/integration/`. Reference parity and physical target acceptance remain open (VIS 5/7).

✅ Shared paving prototypes widen the bevel from 0.035 to 0.07 world units and the deterministic corner-chip step from 0.006 to 0.018, exposing worn joints to native lighting/contact shading. Dry/wet instances retain their original placement, materials and counts. Frozen native wide/close/motion comparisons change only below rows 397/406/397 and retain the hero/background pixels above. Full Linux configure/build and 106/106 tests pass (135.57 s, core/sync validation); frozen Shipping native acceptance, exact wind/reflection/occlusion restoration and a real 100-second tour pass (100.98 s wall time). Freeze `dd6d1bb9cb278e4f1711a33f540750b7797f10d5`; evidence: `Apps/Showcase/evidence/VIS-Paving-Worn-Edges-Linux-2026-10-08/`. Reference parity and physical target acceptance remain open (VIS 5/7).

✅ Distant animated waterfalls widen their six shared ribbons and reveal the left stream through the background arch. The left site and supporting cliff move from (-17,-19) to (-11,-24) in XZ, with height 6.2→5.5; the right site keeps its position and height. Half-width 0.05→0.075 and spacing 0.17→0.25 preserve gaps and the downward ripple clock. Full Linux configure/build and 106/106 tests pass (136.14 s, core/sync validation). Frozen Shipping native acceptance, exact wind/reflection/occlusion restoration and a real 100-second animated tour pass (101.31 s wall time). Freeze `3dff93d9ba517e6d5e3787037c52f9227b8aaf81`; evidence: `Apps/Showcase/evidence/VIS-Waterfall-Framing-Linux-2026-10-07/`. Reference parity and physical target acceptance remain open (VIS 5/7).

✅ The fixed contact kernel uses guarded taps and one induction update to avoid native FXC X3511. All six Vulkan native fixture images remain byte-identical to the preceding implementation. The combined runtime preserves the landmark-cypress framing, 32–64 unit distance fade and accepted Animation integration. Full Linux configure/build and 106/106 tests pass (137.36 s, core/sync validation); Full Monolithic Shipping configure/build passes. Frozen Showcase Shipping native acceptance, exact wind/reflection/occlusion restoration and a real 100-second animated tour pass (101.15 s wall time). Freeze `5d566aa94aa708b1329d807c9ffaa53575b7807e`; evidence: `Apps/Showcase/evidence/VIS-Screen-Space-Occlusion-Linux-2026-10-07/loop-guards/`. At that point, acceptance required Windows CI. Reference parity and physical target acceptance remain open (VIS 5/7).

✅ Screen-space contact occlusion fades between 32 and 64 world units, preserving the distant sky as RGBA16F geometry distance loses contact precision. Native fixtures verify distant geometry remains identical when enabling occlusion, alongside contact darkening, planar stability, HDR preservation and exact restoration. The combined frozen runtime includes the landmark-cypress framing. Full Linux configure/build and 104/104 tests pass (133.38 s, core/sync validation). Shipping native acceptance, exact wind/reflection/occlusion restoration and a real 100-second animated tour pass (100.98 s wall time). Freeze `c8fd0ebc6b9fac467a7fa812bdc353c2c0e33a58`; evidence: `Apps/Showcase/evidence/VIS-Screen-Space-Occlusion-Linux-2026-10-07/distance-fade/`. Windows CI remains pending. Reference parity and physical target acceptance remain open (VIS 5/7).

✅ The landmark cypress moves from (-12.5,-9) to (-14.2,-9) in XZ, revealing its needle crown within the wide camera left arch. Its layered crown span increases from 5.22 to 5.85 world units. Trunk and crown share the placement; other trees retain their original placement and height. Existing needle cutout, wind, geometry counts, materials and lighting remain intact. Full Linux configure/build and 104/104 tests pass (134.70 s, core/sync validation). Shipping native acceptance, exact wind/reflection/occlusion restoration and a real 100-second animated tour pass (101.15 s wall time). Freeze `748e841427cfe22c1d99407ac122dfce45c9b47a`; evidence: `Apps/Showcase/evidence/VIS-Cypress-Aperture-Linux-2026-10-07/`. Reference parity and physical target acceptance remain open (VIS 5/7).

✅ Standard/High add optional bounded screen-space contact occlusion using native HDR geometry distance; Basic omits it and F11 toggles it. Four neighboring depths reconstruct a normal and twelve world-range/bias-rejected taps shade nearby contacts, capped at 32 physical pixels per axis. The shared Slang tone pass and copied 80-byte packet serve Vulkan, DX12 and Metal. Native fixtures verify contact darkening, planar stability, unchanged HDR highlights and exact absent/zero restoration. Thresholded bloom preserves original HDR radiance; UI remains after composition. This is a screen-space composition approximation with no hidden/offscreen geometry or ray-tracing claim. Full Linux configure/build and 104/104 tests pass (135.83 s, core/sync validation), including accepted Editor profiler import changes. Shipping native acceptance, exact wind/reflection/occlusion restoration and a real 100-second animated tour pass (101.08 s wall time). Freeze `60e6a54621fe3bcfedf4b6d5b3ccd8e5419b05b3`; evidence: `Apps/Showcase/evidence/VIS-Screen-Space-Occlusion-Linux-2026-10-07/`. Reference parity and physical target acceptance remain open (VIS 5/7).

✅ The courtyard device rotates -0.35 radians about its vertical axis; stone segments, bronze bands, glyphs and attached ivy retain their shared placement. Positions, normals and tangents rotate consistently. The crystal and basin remain on their original anchors. Geometry, materials, native wind and shared clock remain intact. Full Linux configure/build and 104/104 tests pass (130.34 s, core/sync validation). Shipping native acceptance, exact wind/reflection restoration and a real 100-second animated tour pass (101.10 s wall time). Freeze `bb20d2807e5cb83149875acf96163d15a348df82`; evidence: `Apps/Showcase/evidence/VIS-Device-Ring-Yaw-Linux-2026-10-07/`. Reference parity and physical target acceptance remain open (VIS 5/7).

✅ Cypress crowns use an original authored needle spray and a separate cutout material, retaining shared wind, two-sided lighting, alpha clipping and planar reflection. The source PNG is hash-verified and reproducibly cooked to a root-aligned 256-pixel card. Existing geometry/foliage counts, ivy, lighting, shader packets and stable ABIs remain unchanged; Standard has 24 source and 24 mirrored materials. Room contracts verify mask coverage, distinct textures, cypress reflection and exact wind restoration. Full Linux configure/build and 104/104 tests pass (132.49 s, core/sync validation). Shipping native acceptance, exact wind/reflection restoration and the 100-second animated tour pass (100.95 s wall time). Freeze `56b2e509a376de5f5c40d644a2fb7ee8ae725d0e`; evidence: `Apps/Showcase/evidence/VIS-Cypress-Crown-Linux-2026-10-07/`. Standard uses 60,685 vertices, 139,680 indices, 393 batches and 48 materials. Reference parity and physical target acceptance remain open (VIS 5/7).

✅ The aligned native HDR sun, key/shadow direction, skybox and floating IBL use the authored direction (-18, 5, -19.2). A small left-canopy opening omits five vine roots and their leaves, revealing the sunset while preserving other ivy. Original images, solar/key radiance, BRDF LUT and animation clock remain unchanged. This final package includes the separately verified foreground foliage framing and gentler focus. Full Linux configure/build and 104/104 tests pass (128.43 s, core/sync validation). Shipping native acceptance, exact wind/reflection restoration and the 100-second animated tour pass (101.16 s wall time). Freeze `c25b4c460948c34c12bd28b3857f506c2b5127b0`; evidence: `Apps/Showcase/evidence/VIS-Courtyard-Sun-Window-Linux-2026-10-07/`. Standard uses 60,685 vertices, 139,680 indices, 393 batches and 46 materials. Reference parity and physical target acceptance remain open (VIS 5/7).

✅ Standard/High focus strengths are reduced from 0.65/0.8 to 0.35/0.5, retaining clearer background towers, waterfalls and stone detail around the focal device. Focus distance, geometry depth, sample radii, HDR bloom, lighting and geometry remain unchanged. This package also includes the separately validated foreground foliage framing. Full Linux configure/build and 104/104 tests pass (128.41 s, core/sync validation). Shipping native acceptance, exact wind/reflection restoration and the 100-second animated tour pass (100.96 s wall time). Freeze `37b40b8005942805507bfc5f57fc061afe7e8b75`; evidence: `Apps/Showcase/evidence/VIS-Courtyard-Focus-Clarity-Linux-2026-10-07/`. Standard uses 60,865 vertices, 140,070 indices, 393 batches and 46 materials. Reference parity and physical target acceptance remain open (VIS 5/7).

✅ Two existing foliage banks are repositioned to frame the wide and close courtyard approach. Their original alpha mask, sprig counts, leaf shape, material and GPU wind remain unchanged; no new geometry is added. Full Linux configure/build and 104/104 tests pass (128.50 s, core/sync validation). Shipping native acceptance, exact wind/reflection restoration and the 100-second animated tour pass (101.15 s wall time). Freeze `236bf29ef11091ed6a405b3ae5fb40252b426ff0`; evidence: `Apps/Showcase/evidence/VIS-Foreground-Bank-Placement-Linux-2026-10-07/`. Standard uses 60,865 vertices, 140,070 indices, 393 batches and 46 materials. Reference parity and physical target acceptance remain open (VIS 5/7).

✅ Original sandstone maps use 0.4 repeats/metre instead of 1.1 across foreground/background masonry and wet paving, exposing broader erosion cracks. Source images, cooked maps, roughness, normal amplitudes, lighting, geometry and animation remain unchanged. Full Linux configure/build and 104/104 tests pass (125.60 s, core/sync validation). Shipping native acceptance, exact wind/reflection restoration and the 100-second animated tour pass (101.14 s wall time). Freeze `c80496cff0fd991093cbe48d43d4ebff8e93112c`; evidence: `Apps/Showcase/evidence/VIS-Stone-Weathering-Scale-Linux-2026-10-07/`. Standard uses 60,865 vertices, 140,070 indices, 393 batches and 46 materials. Reference parity and physical target acceptance remain open (VIS 5/7).

✅ The faceted crystal shell and internal core are widened by 50% in X/Z to better match the reference silhouette. Shell normals use the corresponding inverse-transpose scale; height, hover clearance, refraction, emission and shared animation clock remain unchanged. Full Linux configure/build and 104/104 tests pass (126.28 s, core/sync validation). Shipping native acceptance, exact wind/reflection restoration and the 100-second animated tour pass (101.14 s wall time). Freeze `62da0c38f9e82cd797fba8ae5dd62d28eac803a9`; evidence: `Apps/Showcase/evidence/VIS-Crystal-Silhouette-Linux-2026-10-07/`. Standard uses 60,865 vertices, 140,070 indices, 393 batches and 46 materials. Reference parity and physical target acceptance remain open (VIS 5/7).

✅ Solar elevation integrates accepted main `deab1c965704`, preserving all 18 PoseSearch/build/documentation paths and byte-identical owned Showcase sources. Full Linux configure/build and 104/104 tests pass (123.68 s, core/sync validation); general linux-shipping Full/Monolithic build also passes. The frozen `5ee0a10628bc` Shipping executable passes native acceptance, exact wind/reflection restoration and a real 100-second animation recording (101.22 s wall time). Original `be4fb04` evidence remains intact; matching integration evidence: `Apps/Showcase/evidence/VIS-Solar-Elevation-Linux-2026-10-07/main-integration/`. VIS remains 5/7; reference parity and physical target acceptance remain open.

✅ Golden-hour solar elevation is raised with aligned native HDR sun, key light, skybox and recooked floating IBL, producing clearer foreground light and shadow. Original image sources, radiance factors and animation clocks remain unchanged. Full Linux configure/build and 102/102 tests pass (123.38 s, core/sync validation). Shipping native acceptance, exact wind/reflection restoration and the 100-second animated tour pass (101.15 s wall time). Freeze `be4fb04edf382692c5a5903f571c2afad5ae20a1`; evidence: `Apps/Showcase/evidence/VIS-Solar-Elevation-Linux-2026-10-07/`. Standard uses 60,865 vertices, 140,070 indices, 393 batches and 46 materials. HDR, skybox and shared-clock animation remain active. Reference parity and physical target acceptance remain open (VIS 5/7).

✅ Vessel-side shrubs use smaller layered olive leaves supported by woody stems; brighter leaf reflectance retains the original source texture and zero emission. Full Linux configure/build and 102/102 tests pass (123.25 s, core/sync validation). Shipping native acceptance, exact wind/reflection restoration and the 100-second animated tour pass (101.37 s wall time). Freeze `d95b337dd41ffe42f736bc3bb91428f0f211cd1d`; evidence: `Apps/Showcase/evidence/VIS-Layered-Shrubs-Linux-2026-10-07/`. Standard uses 60,865 vertices, 140,070 indices, 393 batches and 46 materials. HDR, skybox and shared-clock animation remain active. Reference parity and physical target acceptance remain open (VIS 5/7).

✅ The original crystal basin upper profile and radial ribs rise by 0.15 world units while its foot and footprint remain fixed. An actual shared-clock hover-trough geometry test confirms the crystal clears the basin rim. Full Linux configure/build and 102/102 tests pass (122.48 s, core/sync validation); Shipping isolated native acceptance, exact wind/reflection restoration and a real 100-second tour pass (101.23 s wall time). Freeze `586d14295ad3b70a44e2a59083f8f398fe86ef33`; evidence: `Apps/Showcase/evidence/VIS-Crystal-Basin-Linux-2026-10-07/`. Standard retains 60,097 vertices, 138,150 indices, 389 batches and 46 materials; HDR, skybox, wind and animation remain active. Reference parity and physical target-GPU/display acceptance remain open (VIS 5/7).

✅ Native grass integration preserves accepted main `27bc395f6bb3`, including Editor journal/recovery updates. Full Linux configure/build and 102/102 tests pass (126.02 s, core/sync validation). Showcase source remains byte-identical to the retained `c17e9cf` Shipping/100-second freeze; original evidence is preserved. Latest integration logs: `Apps/Showcase/evidence/VIS-Native-Grass-Integration-Linux-2026-10-07/main-integration/`. VIS stays 5/7; final reference-art parity and physical target-GPU/display acceptance remain open.

✅ Native tapered grass now grows among courtyard paving with root-anchored GPU wind, two-sided PBR, thin-leaf transmission, native shadows and planar reflection. Mineral core faces group by height; restrained rune radiance and aged bronze retain crystal HDR bloom and the shared animation clock. Latest accepted main, including native device provenance and quality benchmarking, is preserved. Full Linux configure/build and 101/101 tests pass (119.84 s, core/sync validation); Shipping isolated native acceptance, exact wind/reflection restoration and a real 100-second tour pass (101.15 s wall time). Freeze `c17e9cfb5a1365fbca8f43fce12941bca61f3206`; evidence: `Apps/Showcase/evidence/VIS-Native-Grass-Integration-Linux-2026-10-07/`. Standard: 60,097 vertices, 138,150 indices, 389 batches, 46 materials and 3,534 source foliage quads. Reference parity and physical target-GPU/display acceptance remain open; VIS stays 5/7.

✅ Rune emission (0.012, 0.32, 0.4) and roughness 0.22 now retain turquoise detail with restrained brightness; bronze reflectance (0.8, 0.65, 0.4) and roughness 0.4 give collars/rivets a matte aged response. Full Linux 97/97 tests pass (123.56 s, core/sync validation), Shipping isolated native acceptance and a 100-second shared-clock movie pass (100.91 s wall time). Freeze `5a7c665266fe34d18ad33dc1804a41f600786e68`; evidence: `Apps/Showcase/evidence/VIS-Restrained-Runes-Linux-2026-10-06/`. Standard remains 58,249 vertices, 135,378 indices, 387 batches and 44 materials; texture/geometry, crystal HDR and the shared pulse are preserved. VIS stays 5/7.

✅ Crystal inner mineral faces now group by authored height: sixteen lower bright HDR triangles, sixteen middle triangles and sixteen dark upper triangles. Positions, normals, UVs, radiance constants and animation remain unchanged. Full Linux 97/97 tests pass (121.63 s, core/sync validation), Shipping isolated native acceptance and a 100-second shared-clock movie pass (100.91 s wall time). Freeze `5f9104f71677df263f45078e0b894a8e045170ad`; evidence: `Apps/Showcase/evidence/VIS-Crystal-Core-Gradient-Linux-2026-10-06/`. Standard remains 58,249 vertices, 135,378 indices, 387 batches and 44 materials; VIS stays 5/7.

✅ Native device provenance delivery: Vulkan/DX12 reports retain the selected device name, vendor/device IDs and observed raw driver version; Metal retains its selected device name with unavailable IDs/driver. Decimal strings preserve DXGI 64-bit precision. Quality benchmarks retain identity in JSON/Markdown and reject differing observed devices/drivers; historical reports remain explicitly unidentified. Seven policy tests pass in normal and optimized Python. Build 1778 (source `46eac3a50f83`) passes all 18 jobs, Linux 145/145, Windows 128/128 and macOS 127/127, native Shipping gates and three quality measurements with actual llvmpipe/driver observations. Quality-benchmark GPU timestamps and display refresh remain unavailable; VIS stays 5/7 with physical GPU budgets and final art acceptance open. [Acceptance evidence](../../Apps/Showcase/evidence/VIS-M6-Native-Device-Provenance-CI-2026-10-07/acceptance.md).

✅ VIS-M6 measurement tooling: a shared native DX12/Vulkan Shipping benchmark captures Basic/Standard/High sequential repeats, exact build identity, executable/report SHA-256, raw logs and JSON/Markdown. Defaults are three 360-frame processes per quality, each with 60 discarded warm-up frames and 300 measured samples at the frozen activated wide shot. Evidence policy rejects fallback/pacing, incomplete/stale reports, invalid metrics, mixed builds and same-quality scene drift, including under Python optimization. Five policy tests pass in both modes; Build 1755 (source `2bfdee501726`) passes Linux 143/143, Windows 126/126, macOS 125/125, native Shipping acceptance and all nine full Linux measurements. [Evidence](../../Apps/Showcase/evidence/VIS-M6-Quality-Benchmark-CI-2026-10-07/acceptance.md). Branch CI uses three 160-frame smoke processes; tags and direct invocation retain three 360-frame repeats per quality. GPU timestamps/driver/refresh observations are not invented. This supports VIS-M6 delivery without accepting target-hardware performance or VIS-M3 art; progress stays 5/7.

✅ The visible HDR sun and key direction now align with the panorama at (-18, 4, -19.2); the left arcade and attached ivy move outward to clear the stone-column occlusion. Float diffuse/specular IBL is rebaked; BRDF LUT and original images remain unchanged. Full Linux 97/97 tests pass (121.07 s, core/sync validation), Shipping isolated native acceptance and a 100-second shared-clock movie pass (101.23 s wall time). Freeze `899958d93d53819bc169a1c04520e77b43a8774f`; evidence: `Apps/Showcase/evidence/VIS-Sunset-Alignment-Linux-2026-10-06/`. Standard remains 58,249 vertices, 135,378 indices, 387 batches and 44 materials; VIS stays 5/7.

✅ Nine original fallen sandstone blocks now frame the courtyard approach through three shared weathered profiles, keeping central device and puddle views open. Full Linux 97/97 tests pass (120.57 s, core/sync validation), Shipping isolated native acceptance and a 100-second shared-clock movie pass (100.99 s wall time). Freeze `d484e7e2d75cfaab539e020d30cdf3c2bbecdecd`; evidence: `Apps/Showcase/evidence/VIS-Foreground-Rubble-Linux-2026-10-06/`. Standard has 58,249 vertices, 135,378 indices, 387 batches and 44 materials. HDR, sky, wind, textures and clocks are preserved; VIS stays 5/7.

✅ Original single-leaf ivy replaces whole-sprig cards, with smaller hanging/climbing and foreground cards retaining wind and attachment roots. Full Linux 97/97 tests pass (118.92 s, core/sync validation), Shipping isolated native acceptance and a 100-second shared-clock movie pass (101.04 s wall time). Freeze `61235ecdef9adb8ab57215afd0a9f27df861726c`; evidence: `Apps/Showcase/evidence/VIS-Single-Leaf-Linux-2026-10-06/`. Standard remains 57,961 vertices, 134,982 indices, 384 batches and 44 materials; original sprig and sky/HDR payloads are preserved. VIS stays 5/7.

✅ Skybox now retains cloud detail in six 256-square faces (768×512 RGBA8 atlas). The original panorama and float HDR IBL payloads remain unchanged; native HDR sunlight, bloom and shared-clock animation remain active. Full Linux 97/97 tests pass (122.80 s, core/sync validation), with Shipping isolated native acceptance and a 100-second movie (101.06 s wall time). Freeze `2b2be9d670c9c691e2f333ce0efa2821c9539f78`; evidence: `Apps/Showcase/evidence/VIS-Detailed-Sky-Linux-2026-10-06/`. Geometry remains 57,961 vertices, 134,982 indices, 384 batches and 44 materials. VIS stays 5/7.

✅ Courtyard foliage now uses olive reflectance factors (0.42, 0.52, 0.30), retaining ambient light, texture alpha, two-sided lighting, wind and warm transmission. Full Linux 97/97 tests pass (119.89 s, core/sync validation), with Shipping isolated native acceptance and a 100-second shared-clock movie (100.93 s wall time). Freeze `db4d3f38de133ec6a22e4d142cac7ea6e100ac5b`; evidence: `Apps/Showcase/evidence/VIS-Olive-Foliage-Linux-2026-10-06/`. Geometry remains 57,961 vertices, 134,982 indices, 384 batches and 44 materials. VIS stays 5/7.

✅ Distant towers now frame narrow upper apertures with broad stone piers, shared front/back arches and crown lintels; crossing mountain folds add sloping rock faces. Full Linux 97/97 tests pass (120.62 s, core/sync validation), with Shipping isolated native acceptance and a 100-second shared-clock movie (101.04 s wall time). Freeze `94b7f09807e4dae93b931776d530bc51a855dc56`; evidence: `Apps/Showcase/evidence/VIS-Tower-Ridges-Linux-2026-10-06/`. Standard: 57,961 vertices, 134,982 indices, 384 batches, 44 materials. VIS stays 5/7.

✅ Ceramic diamond inlays now fill all twelve arcade pillar borders with existing material 3. Full Linux 97/97 tests pass (119.52 s, core/sync validation), and Shipping isolated native acceptance plus a 100-second shared-clock movie pass (101.22 s wall time). Production freeze `2c7d68a0c8bfe4393f8051e4c94356e34b93cd46`; evidence: `Apps/Showcase/evidence/VIS-Arcade-Inlays-Linux-2026-10-06/`. Standard: 56,713 vertices, 133,266 indices, 371 batches, 44 materials. VIS stays 5/7.

✅ Native clean-view synchronization now requires the actual navigation overlay to disappear after F4. The retained CI failure replay, full Linux 97/97 gate (118.49 s, core/sync validation), and isolated Shipping bloom change/exact restoration pass. Evidence: `Tests/Showcase/evidence/Native-Clean-Frame-Linux-2026-10-06/`. Comparison deadlines remain unchanged; VIS stays 5/7.

✅ Linux Development full 97/97 tests passed (117.48 s, Khronos core/sync validation), including 99 native PBR frames. Shipping/Full isolated native acceptance and an actual 100-second shared-clock tour passed (100.82 s wall time). Production freeze `d04ef3db67707511b62e64385151dbf6af22ef3b`; evidence: `Apps/Showcase/evidence/VIS-Planar-Receiver-Linux-2026-10-06/`. VIS remains 5/7; reference parity and physical-display acceptance remain open.

Planar water now retains its real stone receiver: native adapters first render a separate HDR mirror, then mix reflected radiance with existing floor radiance through Fresnel. Foreground depth occludes water; focus retains the receiver distance. Mirror and main glass use separate opaque snapshots in sequence. Six native reflection fixtures verify floor color, motion, occlusion and exact restoration. One frame-owned HDR color target is added; private shader packet sizes and stable ABIs remain unchanged.

✅ Linux Development full 97/97 tests passed (113.49 s, Khronos core/sync validation). Shipping/Full isolated native acceptance and an actual 100-second shared-clock tour passed (101.05 s wall time). Production freeze `ee8837eb3d55db9f0892f468ab70773cbc968809`; evidence: `Apps/Showcase/evidence/VIS-Background-Shadows-Linux-2026-10-06/`. VIS remains 5/7; reference parity and physical-display acceptance remain open.

Background shadow iteration: Standard/High enable real shadow casting for masonry and woody stems, while ridges remain excluded. The 48-by-30 world-unit light frustum and 80-unit far plane include distant crowns. Both tiers stay within the native 2048-pixel ceiling; Basic retains its foreground frustum, 512-pixel map and background exclusions. Standard preserves horizontal texel size over twice the width; High shares this expanded map. The left ruin moves to (-24,-26) to keep the sunset corridor open. Tests verify caster eligibility, crown coverage and the exact CLI quality contract. Shader packets, stable ABIs and cooked art remain unchanged.

✅ Linux Development full 97/97 tests passed (110.68 s, Khronos core/sync validation). Shipping/Full isolated native acceptance and an actual 100-second shared-clock tour passed (100.74 s wall time). Production freeze `972ceb59e264c4ad132cb9d98125f4e4dc86e1d2`; evidence: `Apps/Showcase/evidence/VIS-Refined-Sandstone-Linux-2026-10-06/`. VIS remains 5/7; reference parity and physical-display acceptance remain open.

Refined sandstone iteration: new authored albedo/height inputs reduce dark speckling; original sandstone PNGs remain unmodified archives. Reproducible cooking updates stone color/normal/ORM. Foreground base factors are 0.8/0.8/0.8 and background factors 0.7/0.68/0.62. IBL source-hash metadata is regenerated while all three IBL texture hashes stay unchanged. The first full test run rejected stale metadata; the corrected full run passes 97/97. Engine sunlight, sky, HDR, wind, shaders and stable ABIs remain unchanged.

✅ Linux Development full 97/97 tests passed (115.01 s, Khronos core/sync validation). Shipping/Full isolated native acceptance and an actual 100-second shared-clock tour passed (100.82 s wall time). Production freeze `b6814267f3bb43fca17e3cde0e65fa7b7c6a7082`; evidence: `Apps/Showcase/evidence/VIS-Curved-Foliage-Linux-2026-10-06/`. VIS remains 5/7; reference parity and physical-display acceptance remain open.

Foliage geometry iteration: bounded folds and deterministic lean give leaf cards real depth variation, with analytical surface normals and tangents. Original UVs, cutout art, vertex/index counts and shared-clock wind remain intact; small mote cards stay flat. Tests verify noncoplanar cards, unit/orthogonal normals and tangents, and outward orientation. The rejected larger-scale stone prototype was removed before full validation. Standard: 56,665 vertices, 133,194 indices, 336 batches, 44 materials.

✅ Linux Development full 97/97 tests passed (109.78 s, Khronos core/sync validation). Shipping/Full isolated native acceptance and an actual 100-second shared-clock tour passed (100.76 s wall time). Production freeze `b88e22c7b24aa6f63b697783c0c9d64b241b135a`; evidence: `Apps/Showcase/evidence/VIS-Weathered-Blocks-Linux-2026-10-06/`. VIS remains 5/7; reference parity and physical-display acceptance remain open.

Weathered block iteration: deterministic bounded offsets deform shared physical corners of bevelled masonry and boxed device details. Geometric face normals follow the deformation. Tests verify 24 physical points, 66 closed edges used exactly twice, noncollapsed triangles and outward normals. Original 96-vertex/132-index block topology, shaders, stable ABIs and cooked art remain unchanged. Standard: 56,665 vertices, 133,194 indices, 336 batches, 44 materials.

✅ Linux Development full 97/97 tests passed (111.23 s, Khronos core/sync validation). Shipping/Full isolated native acceptance and an actual 100-second shared-clock tour passed (100.96 s wall time). Production freeze `029a500a781711b09c78ad4f4df8be93083c63c0`; evidence: `Apps/Showcase/evidence/VIS-Wet-Paving-Linux-2026-10-06/`. VIS remains 5/7; reference parity and physical-display acceptance remain open.

Puddle-edge paving iteration: selected stones around the two existing puddles use a new nonmetallic wet material (base 0.507/0.507/0.507, roughness 0.25, AO 0.55). Dry and wet draws share the original tile vertices with separate contiguous index ranges; all 432 unique transforms remain intact. The palette expands from 21 to 22 authored slots (44 with planar copies). Wet floor is a receiver and excluded from recursive mirrors; mineral exceptions are bounded to slots 18–20. Tests retain dry instancing, verify wet proximity/roughness/zero metalness and derive mirrored particle IDs from the actual palette, including their active and inactive states. Standard uses 56,665 vertices, 133,194 indices and 336 batches. Linux configure/build and full 97/97 tests passed (111.23 s, Khronos core/sync validation). Shipping isolated native acceptance and shared-clock recording passed; reference parity and physical-display acceptance remain open (VIS 5/7).

✅ Linux Development full 97/97 tests passed (116.67 s, Khronos core/sync validation). Shipping/Full isolated native acceptance and an actual 100-second shared-clock tour passed (101.06 s wall time). Production freeze `cbf8d651248ad28f8c077d10336366f460e308d2`; evidence: `Apps/Showcase/evidence/VIS-Crystal-Radiance-Linux-2026-10-06/`. VIS remains 5/7; reference parity and physical-display acceptance remain open.

Crystal HDR radiance and cypress iteration: rune rail base/emission are restrained while the brightest contained mineral faces reach linear radiance 1.8/1.35 before bloom/ACES. Local point radiance becomes 0.2/3/4 with the same shared-clock pulse, position and radius. The left cypress moves into the current wide arch opening; eight original tapered shared-profile trunks and woody stem material use existing detail maps. Far-background shadow eligibility, foliage/root wind, refraction packets and cooked originals remain unchanged. Standard uses 56,665 vertices, 132,870 indices, 330 batches and 42 materials. Linux configure/build and full 97/97 tests passed (116.67 s, Khronos core/sync validation). Shipping isolated native acceptance and shared-clock recording passed; reference parity and physical-display acceptance remain open (VIS 5/7).

✅ Linux Development full 97/97 tests passed (113.60 s, Khronos core/sync validation). Shipping/Full isolated native acceptance and an actual 100-second shared-clock tour passed (100.70 s wall time). Production freeze `2d4989e49d5109ddb8f7b7d073a7b20ac718321b`; evidence: `Apps/Showcase/evidence/VIS-Ruin-Masonry-Linux-2026-10-06/`. VIS remains 5/7; reference parity and physical-display acceptance remain open.

Background masonry iteration: nine distant arches use 24 shared original chamfered wedge meshes with real stone joints, replacing tube segments. A positive X/Y bend includes the radius-dependent normal transform while retaining the original four side-arcade bends. Five far towers now have four corner piers across their upper four courses; lower carvings end below the genuine openings. Standard uses 55,473 vertices, 127,014 indices, 330 batches and 42 materials. Linux configure/build and full 97/97 tests passed (113.60 s, Khronos core/sync validation), including actual wedge winding and all quality geometry budgets. Shipping isolated native acceptance and shared-clock recording passed; reference parity and physical-display acceptance remain open (VIS 5/7).

✅ Linux Development full 97/97 tests passed (111.59 s, Khronos core/sync validation). Shipping/Full isolated native acceptance and an actual 100-second shared-clock tour passed (100.92 s wall time). Production freeze `f105c7877a2bedc694643aab945345ce8cdcbc3d`; evidence: `Apps/Showcase/evidence/VIS-Floor-Medallions-Linux-2026-10-06/`. VIS remains 5/7; reference parity and physical-display acceptance remain open.

Courtyard floor and ceramic iteration: two original shallow concentric stone medallions add real native geometry, lighting and shadows. Shared lathe profile rows retain the UV wrap seam while freeing 8,502 duplicate vertices; outward triangle winding, normalized neighboring profile normals and the flute angular slope are verified against actual stone/ceramic/paint faces. The revised smooth normals also affect UV selection and derived tangents. Existing ceramic material 3 uses worn cool factors (0.24/0.36/0.43), roughness 0.78 and the original stone texture set, retaining warm painted ornaments and 42 materials. Standard uses 54,609 vertices, 128,946 indices and 301 batches. Linux configure/build and full 97/97 tests passed (111.59 s, Khronos core/sync validation). Shipping isolated native acceptance and shared-clock recording passed; reference parity and physical-display acceptance remain open (VIS 5/7).

✅ Linux Development full 97/97 tests passed (111.27 s, Khronos core/sync validation). Shipping/Full isolated native acceptance and an actual 100-second shared-clock tour passed (101.21 s wall time). Production freeze `5cf914eda65f35faeb3cf937f55c049d296b1ccc`; evidence: `Apps/Showcase/evidence/VIS-Waterfall-Ribbons-Linux-2026-10-06/`. VIS remains 5/7; reference parity and physical-display acceptance remain open.

Waterfall authoring iteration: six narrow shared-row ribbons per site retain genuine gaps, an uneven silhouette, downward advected ripples and analytic flow normals. Corrected outward triangle winding is verified against actual face normals; restrained material radiance and 0.78 opacity expose the supporting rock. Standard uses 61,679 vertices, 122,994 indices and 42 materials. Linux configure/build and full 97/97 tests passed (111.27 s, Khronos core/sync validation). The paused/replayed scene clock, shaders, cooked assets and stable ABIs remain unchanged. Shipping isolated native acceptance and shared-clock recording passed; reference parity and physical-display acceptance remain open (VIS 5/7).

✅ Linux Development full 97/97 tests passed (110.65 s, Khronos core/sync validation). Shipping/Full isolated native acceptance and an actual 100-second shared-clock tour passed (100.78 s wall time). Production freeze `47675e7db75b669398368c902928c52866820a28`; evidence: `Apps/Showcase/evidence/VIS-Camera-Framing-Linux-2026-10-06/`. VIS remains 5/7; reference parity and physical-display acceptance remain open.

Courtyard framing iteration: the wide preset moves from radius 8/pitch 0.20 to radius 9/pitch 0.30, with slightly elevated secondary presets and matching start/end tour framing. This reveals more native paving, stairs and puddles while retaining absolute orbit-camera ownership and deterministic replay. Linux configure/build and full 97/97 tests passed (110.65 s, Khronos core/sync validation), including the MSVC naming correction. Shipping isolated native acceptance and shared-clock recording passed; reference parity and physical-display acceptance remain open (VIS 5/7).

Windows CI naming correction: rename the rivet-loop local to `rivetRadius` to resolve MSVC C4458 without changing numeric values or operations. Native movie/package evidence is frozen before this naming-only change; merge still requires full current-head cross-platform CI.

✅ Linux Development full 97/97 tests passed (110.96 s, Khronos core/sync validation). Shipping/Full isolated native acceptance and an actual 100-second shared-clock tour passed (100.76 s wall time). Production freeze `22df5bbb911907aa8bcd495e6da99532d75b9d79`; evidence: `Apps/Showcase/evidence/VIS-Canopy-Puddles-Linux-2026-10-06/`. VIS remains 5/7; reference parity and physical-display acceptance remain open.

Canopy and puddle iteration: denser original arcade/device ivy, six climbing column coverings, layered cypress foliage and foreground banks retain root-anchored shared-clock wind. Reframed puddles mask the direct sky as well as the floor so the mirrored sky receives Fresnel attenuation instead of being depth-occluded by an unreflected bright background. Standard remains within the 16-bit geometry budget (61,655 vertices, 121,842 indices, 42 materials, 3,072 leaf cards). Linux Development configure/build and full 97/97 tests passed (110.96 s, Khronos core/sync validation). Shipping isolated native acceptance and shared-clock recording passed; reference parity and physical-display acceptance remain open (VIS 5/7).

✅ Linux Development full 97/97 tests passed (111.61 s, Khronos core/sync validation). Shipping/Full isolated native acceptance and an actual 100-second shared-clock tour passed (100.69 s wall time). Production freeze `79540805777114ab26d77dadda2258db39d43046`; evidence: `Apps/Showcase/evidence/VIS-Device-Inlays-Linux-2026-10-06/`. VIS remains 5/7; reference parity and physical-display acceptance remain open.

Hero device detail iteration: original bronze dome rivets and rune frames, corrected annular triangle winding, contained irregular mineral facets with geometry-derived normals, clearer glass and warm ceramic ornament. Original cooked assets, shader packets, stable ABIs and shared-clock animation remain stable. Linux Development configure/build and full 97/97 tests passed (111.61 s, Khronos core/sync validation); Shipping verification passed. VIS remains 5/7; reference parity and physical-display acceptance remain open.

✅ Linux Development full 97/97 tests passed (112.34 s, Khronos core/sync validation). Shipping/Full isolated native acceptance and an actual 100-second shared-clock tour passed (100.84 s wall time). Production freeze `d5676eea058ecb999979120119f2ac36c6d5bad9`; evidence: `Apps/Showcase/evidence/VIS-Background-Depth-Linux-2026-10-06/`. VIS remains 5/7; reference parity and physical-display acceptance remain open.

Background scenery iteration: genuine upper-story tower apertures, a welded continuous ridge grid with 6,791 freed vertices, and more readable stone/atmosphere depth. Material AO remains uniform; this does not add spatial contact shadows. Existing shared-clock animation, HDR features, texture IDs and native shader contracts remain stable. Accepted main Editor changes are preserved. Linux Development configure/build and full 97/97 tests passed (112.34 s, Khronos core/sync validation); Shipping verification passed. VIS remains 5/7; reference parity and physical-display acceptance remain open.

✅ Linux Development full 97/97 tests passed (110.56 s, Khronos core/sync validation). Shipping/Full isolated native acceptance and an actual 100-second shared-clock tour passed (100.73 s wall time). Production freeze `5615a2d816db60f099792eb8abe2ba09585427c3`; evidence: `Apps/Showcase/evidence/VIS-Arcade-Stones-Linux-2026-10-06/`. VIS remains 5/7; reference parity and physical-display acceptance remain open.

Arcade geometry follow-up: four side arches share 20 original jointed bevelled wedge meshes, and the columns carry courtyard-facing relief. The positive bend retains outward winding and correct normals. Linux Development configure/build and full 97/97 tests passed (110.56 s, Khronos core/sync validation); Shipping verification passed. VIS remains 5/7; reference parity and physical-display acceptance remain open.

✅ Linux Development full 97/97 tests passed (110.29 s, Khronos core/sync validation). Shipping/Full isolated native acceptance and an actual 100-second shared-clock tour passed (100.81 s wall time). Production freeze `040a3acf7c07351b98b13f2e0c5c89e4d1d3584b`; evidence: `Apps/Showcase/evidence/VIS-Crystal-Proportions-Linux-2026-10-06/`. VIS remains 5/7; reference parity and physical-display acceptance remain open.

Crystal presentation proportions and stone ambient response are being verified against the reference: slimmer shell, narrower contained core, transformed normals and aligned light/focus anchors. The existing uniform material occlusion control is tuned for stone, and the comparison menu exposes F10 anti-aliasing. Original cooked assets and native shader contracts remain stable. Linux Development configure/build and full 97/97 tests passed (110.29 s, Khronos core/sync validation); Shipping verification passed. VIS remains 5/7; reference parity and physical-display acceptance remain open.

✅ Linux Development full 97/97 tests passed (109.50 s, Khronos core/sync validation). Shipping/Full isolated native acceptance and an actual 100-second shared-clock tour passed (100.89 s wall time). Production freeze `19899040d0c70d3ba2053bd918cae03230bed88f`; evidence: `Apps/Showcase/evidence/VIS-Courtyard-Coping-Linux-2026-10-06/`. VIS remains 5/7; reference parity and physical-display acceptance remain open.

Linux Development configure/build and full 97/97 tests passed (109.50 s, Khronos core/sync validation). Shipping acceptance passed for courtyard coping and shadows: 72 original annular stones replace smooth pedestal rims, and the directional projection includes both side-arcade crowns. Existing native resolutions, light orientation, materials, asset/shader contracts and animation ownership remain stable. VIS remains 5/7; photoreal reference parity and physical-display acceptance remain open.

✅ Linux configure/build and full 97/97 tests passed (108.23 s, Khronos core/sync validation), including nine evidence-policy tests and 600 actual native camera frames. Isolated original Shipping acceptance passed. Interaction synchronization now waits for complete Lab JSON/Markdown export, holds D through the fixed 600-frame camera run, and requires stable foreground pixels at the resized viewport scale before shutdown. The resize-generation, camera-movement, pixel-restoration, frame-count and timeout gates remain in force. Runtime/movie freeze remains c815263b; evidence: `Apps/Showcase/evidence/VIS-Courtyard-Valley-Linux-2026-10-05/interaction-synchronization/`. VIS remains 5/7; reference parity and physical-display acceptance remain open.

Release-verifier diagnostic follow-up: failed native/headless subprocesses now print a bounded stderr tail and the structured failure result to CI logs. Acceptance gates, exit status, runtime and the recorded Shipping/movie freeze are unchanged. Linux configure/build and full 97/97 tests passed (104.27 s) with Khronos core/synchronization validation; the original Shipping package passed isolated native acceptance. Evidence: `Apps/Showcase/evidence/VIS-Courtyard-Valley-Linux-2026-10-05/release-diagnostics/`. VIS remains 5/7; preview parity and physical-display acceptance remain open.

MSVC compiler follow-up: foreground sprigs use `sprigRadius` to avoid camera-member
shadowing under /WX. Exact source comparison after identifier normalization is unchanged.
✅ Linux configure/build and full 97/97 pass (102.71 seconds), including 85 native PBR
frames with core/sync validation. Evidence: `VIS-Courtyard-Masonry-Linux-2026-10-05/msvc-member-shadowing/`.
Existing Shipping/movie keep their recorded production freeze; Windows CI recheck is pending.


> Version: v0.2
>
> Date: 2026-10-04
>
> Status: ✅ VIS-M0–M2 and VIS-M4–M5 accepted (5/7); VIS-M3 art and VIS-M6 target-hardware acceptance remain open.
>
> Theme: a stylized ruins courtyard.
>
> Traditional Chinese edition: [V1 Visual Identity Showcase Roadmap](../zh-TW/V1-Visual-Identity-Roadmap.md).

## 1. Goal

Build an explorable stylized ruins courtyard that establishes Nexora's visual identity through materials, lighting, and environmental motion. With all text and counters hidden, one screenshot or ten seconds of footage should still communicate the engine's visual capabilities.

This plan follows the [V1 Visual Showcase Demo Long-Term Plan](V1-Visual-Showcase-Long-Term-Plan.md), reusing NexoraShowcase, its asset pipeline, tours, and packaging foundations. VIS milestones are tracked independently: they do not change existing V1 portable-contract completion or establish final V1 platform acceptance.

### Three visual strengths

| Strength | Visual treatment | How viewers inspect it |
| --- | --- | --- |
| Material quality | Stone, metal, ceramics, emissive runes | Compare under the same lighting; orbit to inspect reflection, roughness, and normal detail |
| Lighting style | Warm sunlight, cool shadows, controlled tonal separation | View spatial depth in a wide shot; compare basic and stylized lighting |
| Living environment | Wind-driven vegetation, activating rune device, moving particles | Play, pause, and replay the motion sequence |

## 2. Existing foundations and integration gaps

These are planning inputs, not acceptance evidence for new VIS milestones.

- Native presentation already supports indexed geometry, directional light, depth testing, basic textures, hardware instancing, and an Offscreen → Main → UI → Present RenderGraph.
- The shared shader library includes PBR/IBL, Stylized, Anime, vegetation wind/transmission, shadow, and post-process helpers, with compilation contracts for representative shaders.
- Showcase already visualizes procedural terrain, vegetation geometry, animation blending, CPU deformation, and particle positions.
- The native showcase path still uses basic materials. Shared helpers need real scene integration and visual acceptance. Multiple materials, normal/ORM maps, IBL, HDR, and real shadows are the main engineering gaps.
- Existing scene batches share lighting, texture, and base material. Multiple-material integration requires a new scene/material binding boundary.
- Recorded GTX 960 frame times are observations from simple scenes, not performance commitments for this plan.

Sources: [Shader library](../../Shaders/README.md), [Renderer](../../Engine/Renderer/README.md), [Presentation](../../Engine/Presentation/README.md), [Showcase](../../Apps/Showcase/README.md).

## 3. Scene and shots

Use a courtyard with a central statue/rune device, surrounded by stone walls, metal fixtures, ceramic ornaments, and vegetation. The palette combines warm sunlight, cool shadows, and one rune accent color.

| Shot | Content | Capability demonstrated |
| --- | --- | --- |
| Material close-up | Stone carving, metal, ceramics, rune surfaces | Normals, roughness, reflections, emission, and detail density |
| Courtyard wide shot | Angled sunlight, architectural shadows, vegetation, foreground/midground/background | Lighting style, real shadows, spatial depth, and composition |
| Motion finale | Camera approaches the device; vegetation moves, runes activate, particles flow | Environmental motion, effect timing, and replayability |

VIS-M0 records asset authors, sources, licenses, redistribution conditions, and production cost. Track engineering models separately from final art assets.

### Confirmed art direction

✅ The user approved the following generated preview in this conversation on 2026-10-04. Use it as the art-direction reference for asset selection, composition, materials, and lighting.

![Approved stylized ruins courtyard concept; AI-generated, not an engine screenshot](../art/V1-Visual-Identity-Concept.png)

- **Mood and palette:** a calm, mysterious sanctuary; golden late-afternoon sunlight, warm ochre sandstone, cool blue shadows, muted green foliage, and one turquoise rune accent.
- **Focal point:** a weathered stone ring with aged-bronze fittings around a floating faceted crystal, raised on a carved pedestal. The central rune mechanism defines the scene's identity.
- **Architecture and composition:** modular broken arches, thick columns, worn paving, and ceramic props; a readable foreground, central device in the midground, and ruins behind it.
- **Material treatment:** stylized PBR with intentional silhouettes, stone surface detail, varied roughness, restrained metal highlights, and matte ceramics. Free assets must be adapted to this look rather than dictate a different style.
- **Motion and effects:** gentle foliage wind, vegetation backlighting, rune activation, sparse floating particles, and controlled emissive bloom.
- **V1 scope:** the approved target includes the full concept courtyard, background scenery, skybox, reflective puddles, distant waterfalls, depth-aware focus, matching golden-hour lighting, HDR bloom/glow, wind and shared-clock animation. Final native reference parity remains an acceptance requirement; see section 25 for the expanded scope.

The preview was created with the image-generation tool and is a visual target, not a rendered Nexora scene, production model, texture map, or performance result. The original PNG is retained unchanged; SHA-256: `ad4cd12a0331e9c30b4a2e54d2773ee0718a63bdf2791a65743f38e1bd7a9b3b`.

The user also requested free online models and textures. Prioritize freely downloadable assets with redistribution permission, preferably CC0; avoid paid packs. See the bilingual [free-asset shortlist and source checks](../art/Free-Asset-Sourcing.md). Art-direction confirmation alone did not complete VIS-M0; adopted-asset and baseline acceptance is now recorded in section 11.

## 4. Milestones

✅ VIS-M0 is accepted within its baseline scope; the remaining milestones are planned. Mark milestones complete only after their acceptance gates pass and evidence is retained.

| ID | Work | Visible outcome | Acceptance |
| --- | --- | --- | --- |
| ✅ VIS-M0 | Art direction, asset inventory, greybox, fixed shots, initial performance capture | Complete composition and tour route | Three shots work; a representative asset loads through Import → Cook → Bundle → Runtime; retain baseline screenshots |
| ✅ VIS-M1 | Shared PBR shader integration, multiple materials, normal/ORM/emission, tangents, IBL, linear color, HDR output | Material close-up | Materials differ under identical light; orbit preserves correct normals/reflections; missing-map fallbacks work; no duplicate gamma conversion |
| ✅ VIS-M2 | Directional shadow map, PCF, bias controls, stylized tonal separation and shadow tint | Lighting wide shot | Moving objects update shadows; the fixed route has no obvious flicker, shadow acne, or floating shadows; retain lighting comparisons |
| VIS-M3 | Central ruins, ground and surrounding content; exposure, tone mapping, color, restrained bloom | First finished hero image | Composition survives hidden UI; close shots have detail and wide shots a clear subject; target-hardware screenshots pass visual review |
| ✅ VIS-M4 | Vegetation wind, alpha cutout, back-light transmission, rune particles, device activation | Living courtyard | Continuous wind; correct edges and occlusion; pause/replay works; particle and transparency costs are observable |
| ✅ VIS-M5 | 90–120-second visual tour, free camera, feature comparisons, screenshot mode | Complete viewing and interaction | Replayable tour; clear feature differences; default view has only necessary controls; screenshots omit diagnostic overlays |
| VIS-M6 | Optimization, quality tiers, DX12/Vulkan validation, packaging, video, performance report | Shareable V1 Visual Showcase | Fixed-route performance meets the confirmed budget; both backends pass visual acceptance; isolated package launches; video/screenshots/report match one version |

### Technical decisions before VIS-M1 expansion

- Multiple-material binding, mesh/material identities, and GPU resource lifetimes.
- Vertex tangents, normal-map conventions, ORM channel packing, and texture color spaces.
- IBL environment sources, irradiance/prefilter/BRDF LUT generation and packaging.
- HDR render targets, exposure, tone mapping, and UI output composition order.
- Resource retirement on resize, scene changes, asset reload, and shutdown.

Record decisions in the relevant contract or ADR before expanding scene content. Successful helper compilation does not replace native pixel tests or target-hardware visual acceptance.

## 5. Execution order and ownership

Main sequence: VIS-M0 → VIS-M1 → VIS-M2 → VIS-M3 → VIS-M4 → VIS-M5 → VIS-M6.

Performance capture begins at VIS-M0 and continues with each effect; VIS-M6 provides final convergence. Art preparation can start after VIS-M0, but material appearance is confirmed after VIS-M1 stabilizes color and shading.

| Area | Primary responsibility |
| --- | --- |
| Renderer/shared shader library | Materials, lighting, shadows, post-processing, RenderGraph, backend-neutral descriptions |
| RHI/native adapters | GPU resources, pipelines, bindings, barriers, backend operations |
| Presentation | Windows, swapchains, output composition, resize, surface lifecycle |
| Runtime/asset pipeline | Scenes, material resources, import, cook, packaging, version lifetimes |
| Showcase/content | Courtyard, cameras, tour, interaction, feature comparisons, display UI |

New visual features should reuse shared rendering capabilities rather than duplicate shading in Showcase or each Presentation backend. Actual module/public-interface changes still require architecture and compatibility review.

## 6. Three deliveries

| Delivery | Scope | Outputs |
| --- | --- | --- |
| Look Preview | VIS-M0–VIS-M3 | Finished fixed hero shot, material close-up, free orbit, baseline screenshots |
| Living Scene | Add VIS-M4 | 20–30-second motion demonstration and replayable environmental effects |
| V1 Visual Showcase | Finish VIS-M5–VIS-M6 | Complete tour, interactive executable, highlight video, screenshots, performance report |

Estimate the schedule after VIS-M0 inventories assets and VIS-M1 engineering gaps are confirmed. This draft makes no calendar-date commitment.

## 7. Performance and platform acceptance

### Candidate performance baseline

- GTX 960 at 1280×720 and 60 FPS (16.7 ms per frame) is a candidate baseline, to confirm or revise after VIS-M1/VIS-M2 measurements.
- Record CPU, GPU, driver, backend, build ID, resolution, quality, VSync, and display refresh rate.
- Benchmarks use fixed cameras, random seeds, and effect timelines, with warm-up and repeated runs. Disable VSync/FPS caps for performance capture; presentation mode may use VSync.
- Report average FPS, P95/P99 frame time, valid separate CPU/GPU timings, and memory use. Mark GPU timing unavailable until GPU timestamps exist; do not substitute overall frame time.
- Basic/Standard/High tiers control shadows, IBL resources, vegetation density, particles, and post-processing. Hold other conditions constant in feature comparisons.

### Acceptance scope

- Windows DX12 is the first complete visual-delivery target.
- Windows Vulkan independently validates the same scene, reviewing color, materials, shadows, and effects for backend differences.
- Linux Vulkan automation can validate contracts, native pixels, interaction, and lifecycle. Software-rasterizer results do not establish GTX 960 performance.
- Full physical Metal visuals/interaction remain pending and deferred under existing instructions. VIS-M6 acceptance is explicitly limited to the DX12/Vulkan showcase; it does not establish final cross-platform V1 acceptance.

Retain fixed-shot images, effect comparisons, build provenance, and test results at every stage. Implementation changes run the repository's full Linux Development gate; linkage-boundary changes also validate Shipping. Target-platform native visuals have separate acceptance.

## 8. Later extensions

Water, SSR, volumetric fog, complete characters, GPU skinning, large worlds, and high-object-count stress scenes are later candidates. Finish materials, lighting, and environmental motion first, then select extensions based on visual benefit and measured cost.

## 9. Final completion criteria

- Hiding diagnostics preserves composition and a consistent art style.
- Three shots separately demonstrate materials, lighting, and environmental motion.
- Tour, free exploration, comparisons, and screenshot mode work.
- Visuals and performance come from the delivered native executable version.
- The package launches in isolation and includes asset sources and licensing information.
- Every completed milestone has traceable acceptance evidence; unaccepted platforms and effects retain explicit status.

## 10. VIS-M0 first implementation slice (2026-10-05)

The native Showcase now accepts `--scene=courtyard` / `9`, with an original engineering blockout
for paving, broken architecture, the central ring device, and ceramic/vegetation placeholders.
`B` cycles three deterministic shot framings; `F4` hides all diagnostic UI while preserving the
Offscreen → Main → UI → Present schedule. The crystal placeholder uses the existing active
cooked/bundled mesh, with a procedural fallback when the asset pipeline is compiled out.
The report retains shot/UI state and representative asset provenance.

Inventory: [engineering sources and replacements](../../Apps/Showcase/content/Courtyard-Greybox.md).
This begins VIS-M0; final free-asset adoption, art review and target-hardware acceptance remain open.
Material/motion shot names describe intended future demonstrations, not delivered PBR or wind.

✅ First-slice Linux validation: 84/84 Development tests with no skips; native fixed-shot replay,
UI hiding/restoration and representative asset loading verified. [Baseline evidence](../../Apps/Showcase/evidence/VIS-M0-Linux-Greybox-2026-10-05/acceptance.md).

## 11. VIS-M0 accepted baseline (2026-10-05)

✅ Three CC0 KayKit architectural meshes and the palette atlas are adopted through the Runtime
asset generation, with original source/license/hash/replacement inventory retained and packaged.
Three native fixed shots, exact replay and diagnostic-free startup are verified. Performance
reports expose warm-up, average FPS, P95/P99, process CPU time and peak resident bytes; GPU timestamps
remain unavailable. Three idle-host lavapipe runs provide an initial software baseline, not a
GTX 960 performance promise. Full Linux Development passes 87/87 without skips; isolated
Development packaging passes. [Evidence](../../Apps/Showcase/evidence/VIS-M0-Linux-AdoptedAssets-2026-10-05/acceptance.md).

VIS-M0 acceptance does not accept final materials/art, VIS-M1–M6 or target-hardware visuals.

## 12. VIS-M1 material submission foundation (2026-10-05)

Per-batch opaque colors and texture generations are implemented for Vulkan, DX12 and Metal.
Courtyard geometry now selects six material slots, preserving adopted atlas UVs for architecture.
Native material pixel and rejection/recovery tests cover Vulkan and Metal source paths; execution
results are recorded separately. [Ownership and PBR/HDR direction](ADR-0004-Showcase-Materials-HDR.md).
This is an in-progress VIS-M1 slice. Shared PBR, tangents, normal/ORM/emission, IBL, linear color and
HDR acceptance remain open; milestone progress remains 1/7.

✅ Material binding slice: Linux 87/87 without skips and native material pixels passed.
[Evidence](../../Apps/Showcase/evidence/VIS-M1-Linux-MaterialBindings-2026-10-05/acceptance.md).

## 13. VIS-M1 shared direct-light PBR (2026-10-05)

The native entry now imports `Nexora.Common` and generates pinned Slang 2026.18 SPIR-V/HLSL/MSL
artifacts. Vulkan, DX12 and Metal bind base/normal/ORM/emission maps, camera and per-material factors.
Renderer generates unit tangents and mirrored UV handedness without changing Runtime mesh wire data.
Courtyard geometry caches owning prepared vertices and defaults to shared direct-light PBR;
`P` switches the same fixed scene to Lambert and back. Linear factors, single sRGB map decoding,
shared ACES and a single target transfer establish the color path. Targets remain RGBA8.

Native Vulkan cases check independent emission, normal-map lighting, ORM, missing-map fallbacks,
single sRGB decoding, mirrored model tangent handedness, frame reuse, direct/offscreen draws and
resize/re-upload. Equivalent Metal tests and Windows courtyard captures exercise the host paths in CI.
IBL resources, floating-point HDR composition and final material/reflection acceptance remain open.
The milestone remains 1/7; direct-light PBR alone does not complete VIS-M1.

✅ Linux direct-light PBR slice: 91/91 without skips, Monolithic Shipping build and isolated package launch passed.
[Evidence](../../Apps/Showcase/evidence/VIS-M1-Linux-SharedPBR-2026-10-05/acceptance.md).

## 14. VIS-M1 linear color filtering (2026-10-05)

PBR base/emission use hardware sRGB texture views with decoding before filtering; normal/ORM and
legacy Lambert retain linear UNORM sampling. Vulkan, DX12 and Metal own paired views under the
existing immutable-generation/fence lifetime. Shared shaders no longer decode sampled color a
second time. Native black/white midpoint tests compare base/emission against linear 0.5 factors
and verify that ORM and legacy sampling remain linear. A calibrated per-frame emission marker rejects
stale X11 presentation pixels. Vulkan candidate allocation completes before recording texture copies;
failed candidates release their storage before publication.

✅ Linux color-filtering slice: 92/92 without skips, all nine rooms and fixed-camera/comparison replay
passed. Three retained software-renderer runs measured 47–48 FPS; hardware performance remains open.
[Evidence](../../Apps/Showcase/evidence/VIS-M1-Linux-LinearColor-2026-10-05/acceptance.md).
IBL and floating HDR remain open and the milestone stays 1/7.

## 15. VIS-M1 cooked IBL resources (2026-10-05)

The pinned CC0 Forest Slope HDRI produces bounded linear RGBA16F irradiance, seven GGX prefilter
levels and a split-sum BRDF LUT with deterministic 128-sample Hammersley integration. Source, license,
attribution, converter and derived hashes are retained. Each cooked float asset depends on cooked
source/license/conversion metadata in the same verified Runtime generation. Vulkan, DX12 and Metal
bind actual float environment resources through seven explicit sampled resources and an 80-byte
private material packet. Public C++ consumers rebuild; NXAB/stable C/Zig schemas remain compatible.

Native fixtures verify radiance above 1.0, diffuse/metal separation, roughness levels, reflection
rotation/view/seam, IBL disable and resize/re-upload; descriptors reject bad mip counts, half values,
missing resources and texture-type aliases. `O` compares IBL/direct light and restores the fixed shot.

✅ Linux IBL slice: 94/94 without skips, Monolithic Shipping build, isolated headless package launch,
nine-room interaction, all fixed shots and exact PBR/IBL comparison restoration pass. Three retained
lavapipe runs measured 35–37 FPS; physical performance remains open.
[Evidence](../../Apps/Showcase/evidence/VIS-M1-Linux-IBL-2026-10-05/acceptance.md).
Native Windows/Metal execution is required through manual CI. Targets remain RGBA8; floating HDR
composition and final VIS-M1 material acceptance remain open. Milestone progress stays 1/7.

## 16. VIS-M1 floating HDR composition (2026-10-05)

✅ Linux native shared PBR renders into frame-owned RGBA16F and Main applies exposure, shared ACES
and one display transfer before UI. Pixel oracles distinguish radiance 4/1, exposure 1/0.125/0.25,
UI color invariance, frame reuse and resize. Legacy direct/offscreen RGBA8 and Lambert comparisons
remain covered. E switches courtyard exposure with exact fixed-camera restoration. External graph
metadata identifies RGBA16F and ShaderRead without exposing resources or silently changing native
RHI triangle allocation. Public C++ consumers rebuild; stable C/Zig and NXAB remain compatible.

✅ Linux Development full gate: 95/95 without skips. Native Windows DX12 and Metal pixel oracles,
Windows Vulkan package replay and Shipping packaging require the exact-source CI before milestone
acceptance. Evidence is retained under `Apps/Showcase/evidence/VIS-M1-Linux-HDR-2026-10-05`.
This slice does not accept bloom, final art, physical visuals or the GTX 960 budget. VIS-M1 remains
open until cross-platform acceptance; milestone progress is still 1/7.

## 17. VIS-M2 directional shadows and tonal separation (2026-10-05)

✅ Linux native PBR records a directional shadow prepass into frame-owned R32Float/D32Float
resources and applies shared four-tap PCF, normal/slope bias, stylized ramp and shadow/light tint.
The 30-submission pixel oracle covers horizontal/vertical caster movement, partial PCF edges,
map resolution/reuse, camera/resize changes, disabled shadows and styled/neutral light.
F6/G/brackets expose bounded comparisons; exact fixed-camera restoration is tested.
✅ Linux Development full gate passes 95/95 without skips. The private packet grows to 208 bytes
and main binds eight sampled maps; stable C/Zig and persistent content schemas remain unchanged.
Evidence: `Apps/Showcase/evidence/VIS-M2-Linux-Shadows-2026-10-05`. Windows DX12/Metal execution
and Windows Vulkan package replay require exact-head CI; fixed-route visual review and final
hardware budget remain open. This Linux slice alone does not accept VIS-M2.

## 18. VIS-M1 cross-platform acceptance

✅ Shared PBR/material maps, tangent/orbit normals, cooked IBL, hardware sRGB filtering and
linear RGBA16F composition are accepted. HDR PR #322 head
`79270136894a7ed00ebf7d48db5044d1ebb5ecc0` passed all 18 checks in Build 1430
(run 37278711512), including Windows DX12/Metal native pixel gates, exact generated shaders,
Windows DX12/Vulkan isolated packages and Linux full/native interaction gates. Merge:
`ef8c305f30e4f01e97ad2cbbd812bd5d0171c83c`. Prior pending notes in sections 12–16 describe
those intermediate slices; this acceptance supersedes them. Progress is 2/7.
Final art, physical target-hardware visuals and the GTX 960 performance budget remain later gates.

## 19. VIS-M2 cross-platform acceptance

✅ Shadow PR #324 head `a66f568af38954b665b16abc7fd15814bfc9ab7a` passed all 18 checks
in Build 1439 (run 37280731307). DX12/Metal native movement/PCF/bias/reuse/tint pixels and
Windows DX12/Vulkan comparison/package replay passed. Native fixed captures retain exact
restoration; Linux wide and shadow-off images were reviewed. Merge:
`dcd44ad1bfed81ce60ee59108ca80461003c79de`. Earlier pending slice notes are superseded;
progress is 3/7. This does not accept final VIS-M3 art or target-hardware performance.

## 20. VIS-M3 hero art, bloom and color implementation

Original Runtime-loaded crystal/detail maps, a broken stone/bronze rune device, round plinths,
ceramic profiles, sky and reframed fixed shots are implemented. GPU tone composition adds bounded
thresholded neighborhood bloom and shared color grade before UI; K and G retain comparisons.
Native pixel cases verify halo spread, threshold rejection, disable, grayscale and UI invariance.
✅ Linux Development passes 96/96 without skips; Shipping packaging and native 34-frame pixels pass.
Evidence is retained under `Apps/Showcase/evidence/VIS-M3-Linux-Hero-2026-10-05`.
Cross-platform execution and final target-hardware hero/close-up visual approval remain open.
Original maps remain distinct from the adopted online CC0 resources. VIS-M3 is not yet accepted.

## 21. VIS-M4 living courtyard implementation

Shared GPU wind, main/shadow alpha cutout and thin-leaf transmission are implemented across native
adapters. Original cooked leaf/mote masks replace vegetation placeholders; activation adds 48
emissive cutout motes and a pulsing crystal/rune device. Space pauses explicitly, R replays time
and fixed camera, N/M compare wind/transmission. F4 remains a UI-only control. Native fixtures
cover cutout shadow agreement, wind movement, exact replay and back-light color. Cross-platform
CI and native motion/interaction evidence remain required before VIS-M4 acceptance.
✅ Linux Development passes 96/96 without skips; Shipping, native 42-frame pixels and pause/replay/comparison interaction pass. Evidence: `Apps/Showcase/evidence/VIS-M4-Linux-Living-2026-10-05`.

## 22. VIS-M5 tour and exploration implementation

The native default entry is the courtyard with a compact control strip. `--tour=visual` renders a
100-second five-segment camera route (wide, material approach, orbit and activation finale),
pauses camera/effects together and supports deterministic replay. The existing 210-second
engineering tour remains separate. C enables actual eye translation and mouse look; B/R restore
fixed framing. H exposes named comparisons; F1–F3 opt into diagnostics and F4 removes all UI.
A full headless CLI timeline gate is separate from native tour recording/interaction evidence.
Native execution/video and exact-head cross-platform CI remain required before VIS-M5 acceptance.

✅ Linux Development: 97/97; Shipping package verification and native free-camera/fixed-shot restoration pass. Evidence: `Apps/Showcase/evidence/VIS-M5-Linux-Tour-2026-10-05`. PR #327 living effects passed all 18 checks (run 37288122626) and merged. Target-hardware final acceptance remains open.

## 23. VIS-M6 quality and optimization implementation

Actual Basic / Standard / High quality selects 512/1024/2048 shadows, 32/64/128 foliage
quads and 24/48/96 active motes. Basic disables IBL/bloom; Standard/High preserve bounded
post-processing. Q changes real geometry and GPU settings; reports retain effective settings.
One original Runtime-loaded gradient replaces 24 sky batches. Emission-only sky/motes bypass
lighting and shadow casting; native fixtures verify bright non-casters and lit receivers.
Sequential repeatable measurements, matching-version packages/video and exact-head platform CI
are in progress. Physical DX12/Vulkan art approval and confirmed performance budget remain open.

## 24. Living/tour acceptance and matching-version release evidence

✅ VIS-M4: PR #327 head 9040f0c7644db448f5c0e819dc7d1fc15f315f3d passed all 18 checks
(run 37288122626); the retained actual native tour plus 25-second living finale and exact
pause/replay/comparison captures supply continuous motion evidence.
✅ VIS-M5: PR #328 head 4c944fca96bee9863b652940cc41f00a408ae406 passed all 18 checks
(Build 1471, run 37292103114), including native DX12/Vulkan isolated packages and Metal pixels.
Merge f016aa2a51b04475ae47657a6af042a0282b02ee. Stable native baseline acquisition preserves all
exact comparison assertions. Earlier pending notes in sections 21–22 are superseded.

The VIS-M6 release code 3047d5c68de939c6ead3bfceb8a47c5d6ccf3524 passes Linux 97/97,
Shipping/Full isolated native acceptance and 43 native pixel cases. One packaged executable
produces the 100.7-second video, five screenshots and nine quality measurements. Software
Vulkan averages: Basic 27.45–28.20 FPS; Standard 17.56–17.86; High 12.99–13.11. P95/P99,
CPU and memory are retained; GPU timestamps are unavailable. Evidence and physical instructions:
`Apps/Showcase/evidence/VIS-M6-Linux-Release-2026-10-05`. Compiled ZIP remains a workspace
deliverable; hashes/manifests are tracked. The production sources are unchanged by later evidence
commits. Progress is 5/7: physical hero/material art review and the confirmed DX12/Vulkan hardware
budget remain open. Earlier physical GTX 960 reports do not accept the new effects.

## 25. Golden-hour background, HDR and reference parity

The user expanded the approved concept target to include background scenery, a skybox,
matching light direction, visible HDR bloom/glow, wind and animation. The earlier reduced
background scope no longer bounds this work. Actual native geometry now includes mountain
ridges, upper ruins, arcades, cypresses, rooted hanging vines, rippling reflective puddles and
animated falls. A six-face camera-centred skybox and HDR solar disc share golden-hour authoring
with the key light and linear IBL. Bevelled/fluted original stone and 256x256 detail maps replace
the simpler shapes; emissive rune rails, crystal hover/rotation and orbiting splinters are live.

The shared HDR compositor now supports bounded depth-aware focus before bloom/ACES, preserving
sharp post-composite UI. Native tests require visible focus/bloom differences, exact restoration
and deterministic animation pause/replay. Acceptance requires Shipping and manual DX12/Vulkan/Metal
validation on the same commit. This is implementation progress, not concept-image parity acceptance.
The procedural art is not identical to the reference; crystal refraction and richer
asset detail remain unresolved. Keep VIS-M3/M6 open and progress at 5/7 until reference art and
target hardware/budget acceptance are supported by matching-version evidence.

✅ Linux Development passes 97/97 (54.23s, no skips), including 45 native PBR frames with
depth-aware focus/UI checks and exact focus/bloom/wind/pause/replay input captures.

✅ Golden-hour source `97b20cdeb1a6e6ea035d639d2752fc9daa8c4144` passes full Linux 97/97
(53.10s), Shipping/Full and Minimal, isolated native launch, 45 PBR frames and a real 100.27s
movie with nine same-executable quality runs. Evidence: `Apps/Showcase/evidence/VIS-Background-HDR-Linux-2026-10-05`.
Software FPS: Basic 11.94–12.16; Standard 7.31–7.59; High 6.47–6.78. These are neither GPU
timestamps nor physical target acceptance. The user goal/reference parity remains open.

### Reference material iteration

The follow-up art source adds retained image-assisted sandstone/ivy authoring with deterministic
cooking, original foreground paving, chamfered ring wedges, larger reference framing, wind-bent
teal pennants and decorated ceramic vessels. Linux development validation passes 97/97 tests;
matching-source release captures are retained. This remains VIS-M3 refinement, with final scene
reflection refinement, crystal optics and final reference parity open; the milestone count remains 5/7.


### Planar mirror iteration

The courtyard now submits bounded horizontal mirror instances for the focal device, crystal,
vessels, foliage, pennants and sky. Shared Slang clipping removes receiver top/underside faces
inside two water regions; source-space wind, light and shadows remain coherent. V toggles the
reflection and Basic retains the cheaper environment-only water path. Four additional native
PBR fixtures check floor occlusion, source-driven movement and exact restoration (49 total).
Acceptance requires full release and cross-platform evidence. Crystal refraction, shoreline
refinement and concept-image parity remain open; this does not accept VIS-M3 or VIS-M6.


### Tinted crystal transparency iteration

The crystal and floating splinters use tinted linear HDR surface blending, depth-testing against
opaque geometry and retaining nearest-layer camera distance for focus. U switches transparency
for native comparisons. Six extra PBR fixtures check opaque/half/zero coverage, restoration,
focus and colored transmission (55 total). Acceptance requires full Shipping and cross-platform
validation. Refraction and final visual fidelity remain open; VIS acceptance remains 5/7.


### Sky and surface projection iteration

Retained original cloud-panorama authoring now drives the visible sky and linear HDR IBL,
with aligned azimuth/elevation and the existing above-one sun radiance. World-projected base/ORM
maps remove stretched stone detail; shared shadow cutout preserves visible-mask agreement.
Four additional native fixtures verify mesh UVs, source-world movement and restoration (59 total).
Bounded water contours, thinner bronze straps, camera framing and pedestal relief refine the
reference composition. Linux Development passes 97/97 tests (89.18 seconds) and all 59 native PBR frames.
Shipping/cross-platform evidence and concept parity remain open; VIS stays 5/7.


### Distance atmosphere iteration

Shared linear HDR distance haze gives the upper ruins and landscape depth, with F7 comparison.
Sky/unlit emitters retain original radiance; reflection distance remains coherent. Six native
fixtures check disabled/half/full haze, restoration, unlit exclusion and a clear near-field
range (65 PBR frames). Sun direction and sky panorama orientation move together to refine the
reference lighting. Linux Development passes 97/97 tests (88.81 seconds), including native F7 change/restoration;
all 65 PBR frames pass. Shipping/cross-platform evidence and concept parity remain open; VIS stays 5/7.


### Living art and shared-column iteration

Four fluted columns reuse one immutable mesh through native affine instances, preserving
source-world stone projection and directional shadows while freeing vertex budget. Identity
world geometry and the appended planar-mirror instance retain separate batch ranges. Additional
ground-cover patches/climbing ivy use the original cutout mask and shared GPU wind/replay clock.
Foliage counters count actual source quads. Warm painted ceramics and a wider pedestal base
refine the composition. Linux Development passes 97/97 (89.00 seconds), including all three geometry budgets and native effect replay. Shipping/cross-platform validation and final reference parity remain open (5/7).

Crystal diffuse/backlight fill is reduced to retain transmitted background and sharper facets;
stronger linear rune radiance feeds HDR bloom. Original column relief and distant tower fluting
add geometric detail within the existing native vertex budget.


### World-projected normal detail

Existing stone normal maps now supply bounded projected surface gradients, avoiding mesh-UV
stretching while retaining source-world base/ORM/reflection agreement. Zero strength preserves
geometry normals; default zero world scale preserves legacy UV normal mapping. Four native
cases check flat/projected normals, zero strength and exact restoration (69 PBR frames).
No texture/pass/packet expansion occurs. Linux Development passes all 97 tests (92.68 seconds),
including the 69 native cases. Shipping/reference acceptance remains open; VIS stays 5/7.
### Carved architecture and shared paving


Eight original chipped paving meshes now share 432 native affine instances. Deterministic
stone heights/widths and source-world PBR maps remain coherent; identity/column/paving/mirror
ranges are retained across cached frames and quality changes. The reclaimed vertex budget
supports a sculpted central basin/ribs, bevelled pedestal lips, staggered arcade masonry and
raised geometric column relief. Layered cutout tree crowns share GPU wind and leaf lighting.
The fixed activated Standard shot contains 51,790 vertices and 1,338 source foliage quads.
Linux full validation passes 97/97 (95.21 seconds), including all three vertex budgets and native
instance/wind/effect replay. Shipping evidence and final reference parity remain open (VIS 5/7).


### Bounded crystal refraction

Bounded screen-space crystal refraction now samples a private opaque linear-HDR snapshot before
transparent rendering. Shared Slang projects bent camera rays through an authored slab; each
axis is limited to 24 pixels, with nearer-foreground rejection. Standard/High crystal uses
index 1.46 and 0.65 world-unit thickness, while Basic/defaults retain ordinary tint coverage.
Native Vulkan/DX12/Metal adapters preserve opaque depth and own snapshot lifetime through frame
fences/resize. Six native checks cover bending, reversal, exact replay, zero thickness and
foreground rejection (75 PBR frames). Linux full validation passes 97/97 (92.94 seconds), including all 75 PBR frames and native F8
change/exact restoration. Shipping/reference validation remains open (VIS 5/7). This model
excludes offscreen and multiple transparent layers.


Vulkan synchronization validation now covers opaque-HDR refraction. Swapchain acquisition and
the copied HDR color transition include attachment-load reads; compatible HDR clear/load
passes share color/depth read dependencies. This preserves pipeline/framebuffer compatibility
while loading opaque depth and color for the glass phase. Khronos core/synchronization validation
passes all 75 native PBR frames. The full Linux configure/build/test rerun passes 97/97
(95.08 seconds) with validation layers enabled. Release rerun remains pending.

### Color-correct stone mip filtering

Lit scene texture generations now build bounded native mip chains: linear-light sRGB colors,
linear ORM data and normalized-vector normal maps. Cutout masks, unlit atlases, ambiguous
roles and UI remain single-level. Vulkan/DX12/Metal upload the same private CPU chain into
existing generation-owned textures, reducing distant stone aliasing without changing source
assets, passes, constant packets or C/Zig ABI. CPU semantic checks and two native checker/gray
minification cases cover the new filtering (77 PBR frames). Linux full validation passes 97/97
(96.26 seconds), with native effect replay and all quality budgets. Shipping/reference validation
remains open; VIS stays 5/7.


Closed courtyard crystals now opt into front-surface-only refraction. Shared Slang rejects
rear geometric facets using the source normal and real/virtual reflection camera, so a later
back face cannot replace the front face with another opaque-HDR sample. General glass stays
two-sided by default. The flag requires active lit translucent HDR refraction and uses private
packet offset 78; the 368-byte packet and stable C/Zig ABI stay unchanged. F8/U/Basic restore
default behavior. Two native cases compare rear-face rejection with unchanged double-sided
refraction, plus CPU validation/packing checks (79 PBR frames). Linux full validation passes 97/97 (98.20 seconds); release validation is
pending; final reference parity and physical target acceptance remain open. VIS stays 5/7.


The courtyard art pass now maps stone at 1.1 repeats per world unit with restrained normal
strength, so authored pores read as surface detail rather than large mottled patches. Pedestal,
basin and ceramic lathe profiles use 48 radial segments; columns retain 64 fluted segments.
Brighter bronze factors, lower roughness and 0.8 IBL intensity expose the sun/IBL response.
Distant ridges share restrained world-projected stone detail. Extra deterministic
ground cover and right-hand ring ivy share the existing wind, pause/replay and reflection
clock. The fixed activated Standard shot contains 60,662 vertices and 1,764 source foliage
quads. Linux full validation passes 97/97 (101.60 seconds) with core/sync validation enabled,
including all three quality budgets and 79 PBR frames. Release/reference and physical target
acceptance remain open. VIS stays 5/7.


A bounded HDR crystal point source now adds real local PBR illumination to nearby stone,
bronze and transparent surfaces before bloom/ACES. Shared Slang uses smooth finite-radius
inverse-square falloff; source-world positions keep planar reflections coherent, and unlit
sky/emitters remain unchanged. Standard/High activation follows crystal lift and the shared
pause/replay clock; F9 compares the local light. Basic/inactive/default scenes omit it. The
optional copied ScenePointLight validates finite position, radiance [0,32] and radius [0.1,64].
The private packet grows to 400 bytes, fitting the existing DX12 768-byte aligned pair; C/Zig
ABI is unchanged. CPU bounds/packing and six native movement/replay/disable/unlit cases are
passing (85 PBR frames). Linux full validation passes 97/97 (105.31 seconds) with core/sync
validation enabled, including native F9 changes/exact restoration. Release/reference and
physical target acceptance remain open; VIS stays 5/7. This one source has no point-shadow map.


Crystal point-light Shipping evidence: [Apps/Showcase/evidence/VIS-Crystal-Light-Linux-2026-10-05](../../Apps/Showcase/evidence/VIS-Crystal-Light-Linux-2026-10-05). Production freeze `aec18172a4e6`; actual 100.33-second movie (100.71-second wall time), isolated native F9 comparison/restoration and all 85 native PBR cases pass. Final reference/physical-target acceptance remains open.


Courtyard art now shares exact bevel profiles for repeated tower/arcade blocks, retaining
world-space mapping and inverse-transpose normals while reducing uploaded geometry. Distant
towers use masonry courses and raised diamond relief; three foreground banks add 288 wind
cards. Leaf shading uses the original alpha/color mask without emissive fill. The basin is
shifted forward for a readable silhouette; warmer ceramic glaze responds to the sunset.
The authored crystal has five staggered rings with an outward convex triangulation check.
Three internal emissive mineral fissures share crystal rotation/lift and appear through the
opaque HDR snapshot; rune/fissure radiance is restrained before bloom/ACES. These are authored
geometry, not volumetric scattering. Standard/High atmosphere uses strength 0.6 at 18–58 units.
This art iteration does not accept final reference parity or target performance; VIS stays 5/7.

Linux native integration: ✅ full configure/build and 97/97 tests pass (103.93 seconds) with Khronos core/synchronization validation, including 85 PBR frames and all three geometry budgets. The fixed activated Standard frame has 50,166 vertices and 2,052 source foliage quads. Shipping/Full isolated native acceptance and an actual 100.27-second movie (100.80-second wall time) pass; final reference/target acceptance remains open.

Evidence: [VIS-Courtyard-Masonry-Linux-2026-10-05](../../Apps/Showcase/evidence/VIS-Courtyard-Masonry-Linux-2026-10-05). Production freeze `e5bb13119ba1`; exact source and package hashes are retained.


Optional `SceneMaterial::twoSidedLighting` makes lit PBR sheets face the viewer before tangent
normal mapping and BRDF/IBL evaluation. Leaves and pennants opt in; defaults preserve existing
surface lighting. Source-world shadow masks and mirrored virtual cameras remain coherent,
while closed-crystal front-facet filtering still precedes the flip. Unlit and Lambert use
reject this flag. Private material float 79 uses the reserved slot; the 400-byte packet,
backend bindings and stable C/Zig ABI are unchanged. Back faces no longer lose diffuse IBL
through a negative view cosine. This is sheet lighting, not a thick-material volume model.

✅ Linux Development configure/build and all 97 tests pass (106.20 seconds), including 89 native PBR frames with Khronos core/synchronization validation. Four sheet fixtures retain default rear-face behavior and reproduce the front-facing colors exactly when enabled; CPU rejects unlit/Lambert use and verifies slot 79. All native geometry budgets and wind/pause/replay interactions pass. Shipping/Full isolated native acceptance and an actual 100.33-second movie (100.79-second wall time) pass; final reference/target acceptance remains open.

Evidence: [VIS-Two-Sided-Linux-2026-10-05](../../Apps/Showcase/evidence/VIS-Two-Sided-Linux-2026-10-05). Production freeze `248791c4b51a`; exact source and package hashes are retained.


The courtyard waterfall ribbons now share authored cliff sites, keeping their geometry in
front of the supporting rock and visible through the wide camera's arch openings. Thin
water-sheet transmission follows the existing M comparison; flowing ribbons retain the
shared pause/replay clock. The left cypress is placed beneath the sun in the open arch and
retains wind/alpha lighting. The distant ridge grid grows from 16×64 to 24×96; no new map,
shader packet or stable ABI is introduced. Final reference/target acceptance remains open.

✅ Linux Development configure/build and all 97 tests pass (103.28 seconds) with Khronos core/synchronization validation enabled, including 89 native PBR frames and all three geometry budgets. The activated Standard frame has 55,382 vertices and 2,052 source foliage quads; wind/flow and exact paused replay remain validated. Shipping/Full isolated native acceptance and an actual 100.20-second movie (100.85-second wall time) pass; final reference/target acceptance remains open.

Evidence: [VIS-Courtyard-Valley-Linux-2026-10-05](../../Apps/Showcase/evidence/VIS-Courtyard-Valley-Linux-2026-10-05). Production freeze `c815263b5f87`; exact source and package hashes are retained.


MSVC fixture portability follow-up: point-light fill and two-sided normal conditionals use
floating literals. ✅ Linux configure/build and full 97/97 pass (102.21 seconds), including
89 native PBR frames with core/sync validation. Test values and runtime sources are unchanged;
retained Shipping evidence keeps its production freeze. Windows CI recheck is pending.


Crystal mineral core supporting status: 144 contained opaque mineral corners replace the
internal wire veins and share the shell rotation/lift clock. Three HDR material responses
are visible through the front-filtered refractive shell and in its planar reflection. Shared
IBL intensity is 1.1. ✅ Linux configure/build and all 97 tests pass (104.78 seconds), including
89 native PBR frames with core/sync validation and all three geometry budgets. Shipping/Full
packaging and isolated native interaction pass; the same Shipping executable records an
actual 100.27-second wind/animation tour (100.63-second wall time, zero overlays). Evidence
is retained in `VIS-Crystal-Facets-Linux-2026-10-05`. No volumetric/recursive-glass claim,
new native binding or ABI change is introduced. Reference parity and physical-target
performance remain open; VIS stays 5/7.


Upstream point-light, masonry and two-sided MSVC fixture evidence and merge ancestry are
synchronized; each stage retains its full Linux gate and exact logs/hashes in `msvc-literals/`.
This synchronization changes only documentation/evidence. The mineral-core runtime sources,
97/97 gate and Shipping/movie source freeze remain unchanged.


Foliage filtering supporting status: lit shared half-cutoff masks use alpha-weighted
linear-color mip chains and the closest available authored silhouette coverage per level.
Other cutoffs, unlit atlases and ambiguous/mixed uses keep one level. Original upload bytes
and immutable generation ownership remain unchanged; visible/shadow passes share the chain.
✅ Linux configure/build and full 97/97 pass (104.47 seconds), including 89 native PBR frames
with core/sync validation, coverage/color-fringe/role checks and all three geometry budgets.
Shipping/Full packaging and isolated native interaction pass; the same executable records
an actual 100.20-second wind/animation tour (100.86-second wall time, zero overlays).
Evidence is retained in `VIS-Foliage-Mipmaps-Linux-2026-10-05`. No public material field,
native binding, shader packet or C/Zig ABI change. Discrete tiny levels may have unavoidable
coverage error. Reference parity and physical-target performance remain open; VIS stays 5/7.

Spatial HDR anti-aliasing implementation: Standard/High courtyard applies a bounded shared
linear-radiance edge filter before focus/bloom/ACES, with F10 comparison and exact restoration.
Basic omits it. The public C++ draw flag defaults off; native tone constants are now 64 bytes.
Vulkan diagonal-edge/constant-interior/restoration fixtures pass with core/sync validation;
✅ Full Linux configure/build and 97/97 tests pass (106.93 seconds); Shipping/Full
packaging, isolated native F10 comparison/restoration and the actual 100-second animated
tour pass. Evidence: `Apps/Showcase/evidence/VIS-HDR-Anti-Aliasing-Linux-2026-10-05`. VIS-M3 reference parity and VIS-M6 hardware acceptance remain open.

Courtyard lighting/glass iteration: stronger authored IBL reveals leaf shadow detail; a
closer, higher-aimed wide camera frames the device, and stone/core radiance is restrained.
The crystal opts into thin dielectric Fresnel transmission using the existing bounded
HDR snapshot. Its shared-clock rotation/hover, wind, bloom, skybox and local light remain
active. ✅ Linux configure/build and 97/97 tests pass (104.97 seconds), including 97 native
PBR frames with core/sync validation. Shipping/Full isolation, exact native comparison
restoration and an actual 100-second animated movie pass. Evidence: `Apps/Showcase/evidence/VIS-Dielectric-Glass-Linux-2026-10-05`; reference parity and physical-target
acceptance remain open (VIS 5/7).

Native release diagnostic follow-up: failed headless/native subprocesses now print at
most 8 KiB of stderr and the structured failure reason. Exit codes, timeouts and all
acceptance checks are unchanged. ✅ Full Linux configure/build and 97/97 pass (103.21
seconds); the frozen Shipping executable passes isolated native acceptance with the
updated verifier. A controlled subprocess failure remains FAIL/exit 1 and prints its
bounded reason. Follow-up evidence is in `VIS-Dielectric-Glass-Linux-2026-10-05/release-diagnostics/`;
the recorded runtime/movie production freeze remains unchanged.

✅ Dielectric/native interaction integration: Linux configure/build and full 97/97 tests passed (111.31 s, Khronos core/sync validation), including 97 native PBR frames and nine evidence-policy tests. The original checksum-verified Shipping executable from 4933fbc passed isolated acceptance with the synchronized export, held camera input and presented-resize checks. Runtime sources, frozen executable and movie are unchanged. Evidence: `Apps/Showcase/evidence/VIS-Dielectric-Glass-Linux-2026-10-05/interaction-synchronization/`. VIS remains 5/7; preview parity and physical-display acceptance remain open.

✅ Coping/native interaction integration: Linux configure/build and full 97/97 tests passed (110.58 s, Khronos core/sync validation), including 97 native PBR frames and nine evidence-policy tests. The original checksum-verified Shipping executable from 1989904 passed isolated acceptance with the synchronized export, held camera input and presented-resize checks. Runtime sources, frozen executable and movie are unchanged. Evidence: `Apps/Showcase/evidence/VIS-Courtyard-Coping-Linux-2026-10-06/interaction-synchronization/`. VIS remains 5/7; preview parity and physical-display acceptance remain open.


## Blender source-art draft archive (2026-10-12)

✅ The current editable Blender draft, its concept reference, matching CPU preview,
rebuild tools, original draft backup and asset provenance are retained under
[Arts/ShowcaseScene](../../Arts/ShowcaseScene/readme.md). A scene-only copy reopened
and rendered at 836 × 470 in Blender 5.1.2 on Windows with Cycles CPU, 32 samples,
16 packed images and no linked Blender libraries. The snapshot includes the masonry
normal corrections used by the reviewed preview. Exact scene/render hashes and
portability checks are in [validation.json](../../Arts/ShowcaseScene/evidence/validation.json).
This is an archive of unfinished source art: sky orientation, lighting, background
arrangement and surface/ornament detail still differ from the concept. Full-resolution
final art acceptance and native Showcase integration remain open; VIS stays 5/7.
