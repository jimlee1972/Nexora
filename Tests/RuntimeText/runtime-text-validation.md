# Runtime text backend — selected Linux native acceptance ✅

✅ Manual [Cloud Action 47274392323](https://github.com/jimlee1972/Nexora/actions/runs/47274392323) at `c9fb3875da6d092732f43bbfc724b9bde4c0d15b` passed the selected Linux client Modular/Monolithic native case and optional-module stripping. The142-case matrix had zero skips/failures/errors; [source-bound evidence](../Hardening/media-decoder-native-acceptance-2026-12-04.json) retains its exact source/recipe/artifacts. This accepts explicit single-run CPU shaping/raster/UiDrawData, not paragraph/GPU/display or full V2-M9.

The optional module owns actual FreeType/HarfBuzz state and exports existing Presentation UI packets
from bounded explicit script/direction runs and already-localized Runtime document labels. See the
[contract](../../Engine/RuntimeText/README.md). The [manual Runtime Text workflow](../../.github/workflows/runtime-text.yml)
remains an alternative executable enabled/disabled manual path. Ordinary
Build presets leave the feature disabled and cannot certify this backend.

✅ `runtime_text.native_shaping_packets` passed both selected client link modes:

- Invalid native font and face-index rejection; real supplied DejaVuSans.ttf; caller font bytes
  destroyed after creation; packet remains independently consumable after native Font destruction.
- Latin standard ligature/kerning input, deterministic real-font atlas/output, combining accent
  byte-cluster integrity, Arabic joining/lam-alef substitution and RTL visual cluster order.
- An independent small CPU packet consumer samples actual FreeType coverage through generated
  UiVertex/texture/scissor data using source-over alpha; visible pixels and outside-clip zeroing
  are asserted. These executions prove a CPU contract; GPU/native display execution remains open.
- Empty and space-only advances without synthetic ink; strict UTF8/byte/codepoint limits;
  direction/script/line controls, missing glyph, options and cumulative advance-cap rejection;
  successful recovery after errors.
- Existing UIDocument Layout/LocalizationTable refresh changes shaped text; 2x density changes
  raster/geometry together; disabled parent/document and missing element handling.

The test uses a real external DejaVuSans.ttf fixture with known Latin/Arabic coverage/substitutions.
Missing unspecified fixture returns skip 77 with a reason; an explicitly configured unreadable/wrong
font or failed native provider fails. The manual Linux Action installs the fixture and requires
exactly one JUnit test with no skip/failure/error. It builds Modular and Monolithic modes and a
feature-OFF Runtime, then checks that disabled target lists contain no RuntimeText. It has only
workflow_dispatch, no implicit trigger or packaging/publish step. Cross-platform compilation and
native UI submission remain separate acceptance requirements.

Static checks performed:

- `clang-format --dry-run --Werror` for RuntimeText header/source, InputUi header and new test.
- `cmake -DROOT=/workspace/Nexora -P Tools/Build/ValidateModuleGraph.cmake`: **36 modules, no cycles**.
  This is read-only graph validation, not CMake configure/build.
- Python AST parsing of the two embedded Action checks and manual-only entrypoint inspection.
- `git diff --check`, changed-document local Markdown targets and root README preservation.

The selected source has successful manually initiated native evidence and source/recipe guards.
Future source changes still require applicable explicit manual CI. This document authorizes no local
build/CTest or automatic workflow dispatch. Complete paragraph bidi/script/font
itemization, fallback, line layout, richer document styles/carets, GPU/display/mobile rendering and
production V2-M9 acceptance remain open. Native library limits and supported single-run/raster profile
must not be described as general multilingual paragraph completion.
