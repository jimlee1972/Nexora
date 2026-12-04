# Runtime paragraph layout — selected Linux native acceptance ✅

The optional [RuntimeTextLayout module](../../Engine/RuntimeTextLayout/README.md) composes actual ICU
bidi/script/grapheme/line breaks with existing native HarfBuzz/FreeType fonts, shared non-raster
measurement, owning run textures, aggregate UI geometry and original UTF8 cluster/caret mapping.

`runtime_text.paragraph_layout` uses real explicit DejaVuSerif/DejaVuSans bytes. It checks native
measurement/raster glyph and advance agreement, cmap scalar bounds, owned font inputs, mixed Latin/
Arabic fallback, independent Hebrew/LTR-digit/Latin visual order, auto/forced paragraph base and
alignment. Measured word wrapping preserves source spaces; emergency breaks and caret stops never
split combining graphemes. Wrapped numeric-only lines retain original RTL base; hard/empty lines,
byte boundaries and finite in-block hit tests are checked. Invalid UTF8/control/profile/font/width/
line/run/glyph/atlas/work requests return no partial result, preserve prior packets and recover.
Actual ICU runtime version is printed for SDK receipt comparison. No native test is skipped.

`runtime_text.paragraph_cpu_packets` independently consumes aggregate command offsets/rebased indices,
per-run immutable texture IDs and actual native atlas coverage into a CPU alpha canvas. Multiple
fonts/runs, ink, outside-scissor zeroing and packet lifetime after font destruction are required.
An actual UIDocument/LocalizationTable label is laid out, shaped, refreshed into RTL text, scaled at
2x, clipped through ancestors and disabled without a second text authority. It proves CPU packet/
source ownership, not GPU display or IME editing.

`build.runtime_text_layout_profiles` checks ten actual configured File API/source graphs: default
OFF, ON Modular/Monolithic, explicit OFF, missing parent, parent only, Shipping Minimal/Full/
Dedicated and headless. It checks source/target/own SDK isolation, expected linkage, parent/Runtime
independence and renderer-free headless removal. SDK profile tests are explicitly opt-in for cloud
headless; ordinary default-OFF tests require no ICU/font fixtures. Existing native single-run
`runtime_text.native_shaping_packets` remains required in both client closures after its shared-path refactor.

The strict recipe is 51 client/24 headless per link mode (150 required executions). Native validation
passed ✅ at source `23afae9998ecba14251be32f065bce6300f84a37` in manual [Cloud Action 47280017991](https://github.com/jimlee1972/Nexora/actions/runs/47280017991):
51client/24headless per link mode, 150 required executions, zero skips/failures/errors. Both client
link modes passed real ICU/font/caret and independent CPU packet/document cases; all four passed
ten configured optional SDK graphs. Downloaded JSON/JUnit matched exact source/recipe/test names,
ONNX/FFmpeg SDK receipts and client stripping. Both actual ICU process version lines matched retained
SDK/library/font receipts. The unselected 2D diagnostics job was skipped.
[PR871](https://github.com/jimlee1972/Nexora/pull/871) merged as `96f29a6fb58745614bb0d5e871ceadeb57aceb99` with the identical tested tree.
The [durable receipt](../Hardening/paragraph-native-acceptance-2026-12-04.json) retains verified
artifact/SDK/font identities and evidence hashes. The earlier [142-case receipt](../Hardening/media-decoder-native-acceptance-2026-12-04.json)
retains its own source/recipe. No local configure/build/CTest, native font/ICU execution or fixture
parsing runs. Actual SDK/font identities are retained by manual cloud CI; no fonts or native binaries
are committed. GPU/display/mobile, production quality, richer script/style/metric/editing profiles
and full V2-M9 remain open.
