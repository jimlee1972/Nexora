# CPU authored root translation: pending native validation

`RootTranslationTrack` owns a bounded piecewise-linear translation curve with explicit duration
and monotonic unwrapped clock intervals. End-minus-start displacement handles loop seams and
multiple cycles without reapplying the nonzero curve origin. The caller retains world-orientation,
event, seek and character-motor authority. No source clip root is silently inferred from visual
pose output. See [contract](../../Engine/Animation/README.md).

Authored CTest `animation.v2_m8_root_translation_track` covers nonzero origins, interpolation,
exact loop endpoints, multiple loops, stationary/reverse displacement, maximum cycle admission,
partition-invariant displacement, owned inputs, transactional failed rebinding, finite/order/size/
time-range checks and overflow. It also feeds an extracted cross-loop displacement into the actual
`CharacterPoseRuntime`, checking bootstrap/reset suppression and in-place root translation.

The client combined acceptance recipe adds this case (27 required client tests, 16 headless),
using the existing Animation module; renderer-free headless builds do not acquire Animation.
Known reviewed production snapshot adjustments from pending PR845 are retained so the source
gate can examine this candidate; PR845 remains open and its deferred execution decision stands.
Neither that snapshot repair nor this source addition establishes native acceptance.

Only static checks are performed. No configure/build/CTest, manual Action or new native result
is claimed. Root rotation, motion warping, compressed clip-root extraction, production clip/state/
event/cook integration and complete V2-M8 remain open. Existing manual-only build and CI-before-
merge requirements apply; no automatic Build is dispatched.

Static verification passed: formatting checks for the three new C++ files, the 31-module acyclic
dependency graph, 60 recorded component snapshots, exact 27/16 client/headless recipe counts,
native-case source registration, 16 existing documentation-routing tests, changed Markdown/local
targets and bilingual pairing, Python AST and diff whitespace checks. The Animation profile
verifier's expected native source set includes the new source; that verifier configures builds and
was therefore **not executed**. No native test is claimed passed from these checks.
