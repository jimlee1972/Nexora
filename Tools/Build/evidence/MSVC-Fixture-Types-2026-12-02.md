# MSVC fixture integer-type validation

The main33aeba3f baseline fails Windows Development `/WX` compilation in existing test
fixtures. SourceAnimationTests compares `optional<uint32_t>` with signed integer constants,
instantiating a signed/unsigned comparison inside the standard library. GameSpriteSessionTests
passes `size_t` to a C ABI event-capacity parameter of type `uint32_t`.
The optional packaged sprite fixture has the same event-capacity conversion in two calls.

Use `1U`/`7U` for the optional comparisons and explicitly convert the four-element event array's
size to `std::uint32_t`, including both packaged-sprite calls. The array capacities are representable. Assertion values, control flow and
production implementation remain unchanged; no warnings are suppressed. The original two-fixture
corrections also appear in the larger PR825; this isolated repair includes the additional packaged
sprite calls and unblocks
independent cloud-priority validation without depending on that feature's delivery.

Observed baseline evidence includes Windows workflow jobs143325731602 and143330310811:
`optional(910)` reports warning-as-error C2220, and GameSpriteSessionTests.cpp:580 reports the
same warning-as-error policy for the narrowing event count. Windows job143343422917 subsequently
exposed C4267 at PackagedSpriteReimportTests.inl:268 and:324 after the first corrections compiled.

Validation on Cloud Linux, 2026-12-02:

| Commands | Result |
| --- | --- |
| `cmake --preset linux-development` | PASS |
| `cmake --build --preset linux-development` | PASS |
| `CTEST_PARALLEL_LEVEL=4 ctest --preset linux-development` | PASS: 287 registered, 269 passed, 18 environment skips, zero failures |
| `twod.source_animation` and `twod.game_sprite_session` within the full gate | PASS |
| Touched C++ clang-format and `git diff --check` | PASS |

The 18 skips concern unavailable display/Vulkan cases and the optional font-bake tool. This change
adds no feature, native dependency, linkage or workflow/preset modification. No delivered roadmap
capability changes. The default Linux preset does not build the optional EditorImGui packaged-sprite fixture; its
compilation remains part of fresh hosted Windows CI. Hosted MSVC CI must still pass before merge; the Linux build is not evidence
that Windows execution ran. After this repair merges, dependent feature PRs must update to the
new main base and run their own applicable validation again.
