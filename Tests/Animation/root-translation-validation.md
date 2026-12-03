# CPU root translation and target warping — selected Linux acceptance

✅ `animation.v2_m8_root_translation_track` passed in both client Modular and Monolithic Linux
profiles at source `6401bd554ea569140d8901dd1fe90d2825c70d4f` in
[Action 47047092059](https://github.com/jimlee1972/Nexora/actions/runs/47047092059). Both profiles
passed exactly 27 required tests with no skips/failures. The four-profile source/recipe/JUnit and
feature-stripping checks are recorded in the [native acceptance receipt](../Hardening/cloud-native-acceptance-2026-12-03.md).

`RootTranslationTrack` owns bounded piecewise-linear translation keys and extracts displacement
from explicit monotonic unwrapped intervals across loop seams. The native case covers nonzero
origins, interpolation, exact endpoints, multiple loops, stationary/reverse displacement, maximum
cycle admission, interval partition consistency, owned input, transactional failed rebinding,
malformed time/key data and overflow. It feeds extracted displacement into the actual
CharacterPoseRuntime, checking bootstrap/reset suppression and in-place visual root translation.

`RootTranslationWarp` owns a frozen curve/window/looping policy and fixed world yaw. It distributes
endpoint error by clamped smoothstep differences, preserving subsequent authored deltas and motor
collision authority. The same native case additionally covers a nonzero world origin, independent
quarter-window weight, window edges/endpoints, partitioning, invalid binds/clocks/target/yaw,
source ownership, cross-loop windows, fixed 90-degree yaw, a target behind the character, output
overflow and the actual CharacterPoseRuntime consumer. Existing character-motor integration is
covered by a separate selected case, not a complete warp-to-collision/gameplay integration proof.

Initial static checks also passed: C++ formatting, 31-module graph, 60 component snapshots,
27/16 client/headless registration, 16 documentation-routing tests, Markdown targets/bilingual
pairing, Python AST, exact Animation CMake/profile-verifier source agreement and whitespace.
The profile verifier configures builds and was not run locally; all native execution above ran
through the explicitly requested manual GitHub Action. See [ownership/numeric contract](../../Engine/Animation/README.md).

This accepts the bounded authored translation/window primitive in two selected Linux link modes.
Rotation-track/adaptive warping, compressed clip-root extraction, production state/event/cook,
collision feedback, GPU execution and complete V2-M8 remain open. It provides no 24h/device/
thermal or full V2 acceptance. Original PR845/847 and the preflight repair PR849 are merged.
