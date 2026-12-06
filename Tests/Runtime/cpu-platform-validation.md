# Hosted CPU animation Runtime validation

Status: implementation/static preparation complete; manual compiled/native cloud acceptance pending.

The focused manual GPU reference workflow previously disabled Gameplay Simulation, stripping the
AnimationIntegration consumer. It now explicitly enables both features and builds nine existing
CPU producers on Linux, Windows and macOS, in Modular and Monolithic linkage. No native GPU/device
is required for these CPU cases; existing software GPU/offline Metal cases retain their own scope.

| Existing producer | Model/process coverage |
| --- | --- |
| RootRotation | Canonical owned tracks, raw compressed NPS1, noncommuting matrix interval oracle |
| RotationWarp | Frozen source, left correction, target windows and exact outside intervals |
| OrientedCharacter | One root authority, compressed CPU pose, actual collision and full palette |
| RotationRetarget | C0 retarget, unchanged deadline, latest target and independent matrix reference |
| ContinuousRotation | C1 body correction rate, Lie-Hermite and numerical matrix derivative |
| TransformRetarget | Paired translation/rotation transaction, independent deadlines and motor |
| AuthoredRotation | Selected compressed/separate root rotation, stripping, events and transitions |
| StateRotation | Typed scalar graph, priority/residency/markers/triggers, actual motor/World |
| StateWorld | Transactional root World publication, actual root/child affine and sibling metadata |

Each producer contributes its existing model and independent separate-process case:18per profile,
108new executions over six profiles. Expected total1556=1194regular+362focused; focused native
70per Linux/Windows link profile, offline-Metal41per macOS link profile. All previous52/23focused
cases, regular Linux392client/205headless per link, limit/allocation sweeps and eight stripping
graphs remain required. New profiles never run a fake allocation limit case or relabel skipped
tests as passed: executable operator-new hooks cannot by themselves certify non-Linux DLL/dylib
allocations. Non-Linux allocation-fault acceptance remains open.

The collector requires exact no-skip JUnit/registry/proof sets,71CPU domain source hashes, actual
configured C++ compiler ID/version and version probe/driver hash, and nine native producer hashes.
The receipt must retain all ten source-bound artifacts/recipes/jobs/JUnit/raw logs/SDK/old proofs,
new native CPU proofs and canonical LF or documented Windows checkout hashes. No local configure,
compiler, CTest, fixture generation or packaging. After actual acceptance, update four contracts
and paired roadmaps, then audit original logs at the final documentation head before docs merge.

Process models use their existing bounded zero visual blends; native controls separately cover
active history/interruption/additive paths. Root World publication is root-only, externally
serialized and host identity-associated. Actual position/orientation and preserved scale remain
the publication authority; descendant matrices include nonuniform mirrored shear. Physical GPU,
mobile heat, production animation graphs/cook/catalogs, nonroot adapters, general allocation fault
interception, GPU matching/authority, full V2-M8 and broad parent acceptance remain open.


The first manual source98a63267/run47673899966 exposed actual portability errors. libc++ does
not declare optional<T> forwarding value construction noexcept: both oriented Tick and typed
state/World Tick now prepare owning optionals before the last actor/World publication gate and
require nothrow optional move construction plus frame assignment after publication. No guarantee
or warning is suppressed; state/world rollback, fields, outputs and native oracles stay unchanged.
The ContinuousRotation limit fixture renames only a shadowed local target for MSVC /W4 /WX.
The exact existing [PR988](https://github.com/jimlee1972/Nexora/pull/988) GameplayAudio capacity
split (source16aac112, header SHA256 c3720f005fcd28bb32275ed38134d66d8c8a2ad4b56b91c0435b865348db4690)
is integrated for the actual Windows DLL build. Types/expressions/export/all other header bytes
remain exact; its original Beads claim/PR is untouched. The diagnostic run is not acceptance;
full corrected-source cloud regression and independent artifact verification remain required.


The corrected a3b29af7/run47674789640 passed both macOS profiles and Windows Monolithic, then
Windows Modular reached actual Runtime DLL linking and exposed two unavailable asset-key hash
symbols with Asset Pipeline OFF. Move only the unchanged AssetUuidHash and ResidentKeyHash
function bodies from optional AssetPipeline.cpp to always-built Runtime.cpp. The two source
bodies/hash results, public declarations/layouts, all remaining file bytes and stripped asset
feature are preserved. No asset I/O, new source/module or dependency is enabled. The full next
source must rerun all1556executions; this diagnostic remains a failed run, not acceptance.


The next e2804cd6/run47675445744 links the actual asset-stripped Windows Runtime DLL, then
MSVC diagnoses C2487 in the exported AuthoredCharacterStateMachine constant group. Split the
four static constexpr size_t declarations individually, preserving values64/64/256/8, class
export and every other header byte. Audit all Animation/AnimationIntegration static constexpr
statements: this was the sole remaining comma-separated declaration. Keep the diagnostic and
require the complete final-head matrix; never suppress C2487 or /W4 /WX.
