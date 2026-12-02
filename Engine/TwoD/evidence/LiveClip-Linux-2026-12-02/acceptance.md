# Live Clip and asset dependency updates — Linux acceptance

✅ Configured Play accepts changed Clip content and expanded/shrunken Sprite asset closures
without restarting Play. Local validation passed on 2026-12-02; hosted CI and delivery remain
separate. [receipt.json](receipt.json) identifies the exact source inputs and retained artifacts.
This supporting feature does not change TwoD 9/11, Editor 0/8 or ED-WF/physical-host verdicts.

## Resulting behavior

Unchanged Clips keep exact animation state. Changed Clips preserve normalized current-cycle
progress, speed and pause while updating the current Sprite binding for the candidate frame.
Migration emits no skipped events; later Advance emits replacement events at newly crossed
boundaries. Completed nonloops remain complete; changing one to a loop resumes at its start.
Source/legacy region modes, frame counts, durations, events and dependencies can change.

The configured host recaptures current scene-source/selected-Clip dependencies plus nonanimated
entity and live pool roots. Hidden pool values still retain their assets. Dependencies can
retire after gameplay releases them and a relevant Content reimport occurs. Destroyed metadata
is reconciled before collecting these roots. Missing/corrupt/stale data, common-ID type changes,
missing playing Clips and capacity/native failures retain the previous admitted asset generation.
The exact native frame succeeds before allocation-free catalog/playback/Sprite publication.

World, API context, scene/entity and pool identities remain stable. Pools retain values/addresses;
Sprite styling, affine anchors, camera and colliders are preserved. Asset/codecs/C/Zig tables and
the module graph are unchanged. Runtime scene catalog and Build Settings root selection remain
frozen. This adds no game-side registration API or automatic animation advancement.

## Checks and exact scope

- Standard Linux Development configure/build/full CTest: **302/302**, zero failures/skips,
  **509.17 s**. Slang/native Vulkan enabled; graphical shell and Zig gameplay build option off.
  The installed Zig 0.14.0 compiler is discovered by six additional SDK/Player checks, which pass.
- Final graphical targets: **5/5**, zero failures/skips, **3.27 s**. These include the owning
  Editor Content/capture/native-admission transaction and the destroyed-root regression,
  `editor.game_view_preview` at 1x/2x, and three repeated CPU/native Clip checks.
- Linux Shipping Minimal Monolithic configure/build passes. Two consumers link the actual
  Shipping archives with their original **O2/LTO/Werror** flags: complete SourceAnimation CPU
  fixture and the new native live-Clip fixture. Both compile and execute successfully.
- Real Linux/X11/Vulkan verifies five live stages: original red frame, retained red after
  discard, new green dependency before commit, red after the preserved clock crosses a new
  event boundary, and red after dependency retirement. **2,880 independent RGB samples** and
  **20 compact GPU instances** pass in Development and Shipping. Captures/launch receipts remain.

```sh
cmake --preset linux-development -DNEXORA_ENABLE_EDITOR_GRAPHICAL_SHELL=OFF
cmake --preset linux-development
cmake --build --preset linux-development
ctest --preset linux-development
cmake --preset linux-shipping -DNEXORA_ENABLE_SLANG=ON
cmake --build --preset linux-shipping -j 2
cmake --preset linux-development -DNEXORA_ENABLE_EDITOR_GRAPHICAL_SHELL=ON \
  -DFETCHCONTENT_SOURCE_DIR_NEXORA_IMGUI=/workspace/.nexora-tools/imgui
cmake --build --preset linux-development \
  --target NexoraPackagedSpritePlayTests NexoraGameViewPreviewTests -j 4
ctest --test-dir build/linux-development --output-on-failure \
  -R '^(editor.packaged_sprite_play|editor.game_view_preview|twod.source_animation|twod.game_sprite_session|twod.live_clip_native)$'
```

The final host reconciliation regression and two reused Windows portability repairs follow the
full core cohort. All **12** compiled core/test/build inputs remain byte-identical; the final
graphical build/checks qualify the changed host/test inputs. The receipt records all **17** final
source hashes and that boundary. No full graphical-suite claim is made for the 302-case cohort.
Installed tool/library paths and writable XDG storage are supplied outside the repository;
no preset file, warning policy, existing deadline or CI trigger was changed.

The selected device is **llvmpipe (LLVM 19.1.7, 256 bits)**, Vulkan CPU device type 4, on Xvfb.
This is software native backend correctness, not physical-GPU performance or a physical display.
No Windows/DX12, macOS/Metal or full native Editor user-flow acceptance ran in this Linux cohort.

## Retained failures and follow-up repairs

The first fixture compilation used an ordered set for UUIDs without an ordering operator;
the root set now uses the existing UUID hash and an explicit deterministic final sort. Another
fixture initially used the source table for a parent-table destroy operation. The first
native witness incorrectly assumed the scene ID was an entity; centering now uses its actual
mapped source entity. Original failed build/test logs are retained; no oracle was weakened.

The new destroyed-transient regression first fails with the unchanged host root collection:
the removed object's stale metadata incorrectly requires a now-unused missing source file.
Reconcile-before-capture makes the same fixture pass, while retaining the actual gameplay World
and all live hidden pool references. Original failure and successful final receipts are retained.

The initial external consumer helper expected O3; the repository's actual Shipping compilation
uses O2/LTO/Werror. The helper now preserves those exact original flags, and its initial assertion
failure is retained. No compiler option was weakened or overridden.

The identifier-only Windows rename-helper shadow fix and full diagnostic-log newline expectation
are byte-identical to the previously validated repairs in [PR #818](https://github.com/jimlee1972/Nexora/pull/818).
They are included so this independent feature can validate from main. The final Linux graphical
test passes; hosted exact-head Windows checks are still required before merging.
