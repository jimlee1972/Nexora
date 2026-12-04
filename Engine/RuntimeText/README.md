# Runtime text backend contract

`NexoraRuntimeText` is an optional client adapter over existing Runtime UI and Presentation draw
contracts. Enable `NEXORA_ENABLE_RUNTIME_TEXT` (OFF by default); it requires client Runtime and
`NEXORA_ENABLE_WINDOW_PRESENTATION`, FreeType ≥2.10 and HarfBuzz ≥3.0 with FreeType integration.
CMake uses `Freetype::Freetype` and `harfbuzz::harfbuzz` (config package or pkg-config fallback).
Both external dependencies and Runtime/Presentation edges are declared in modules.json. Disabled
builds do not find/link these packages or add the module/tests. Headless or missing Presentation
with the feature enabled rejects explicitly. Runtime has no reverse dependency on this adapter.

✅ Selected Linux native explicit-run shaping/raster/packet tests and optional stripping passed both
client link modes in [Cloud Action 47274392323](https://github.com/jimlee1972/Nexora/actions/runs/47274392323)
at `c9fb3875`. See [source-bound validation](../../Tests/RuntimeText/runtime-text-validation.md).
The focused [Runtime Text Action](../../.github/workflows/runtime-text.yml) remains an alternative
manual entry; ordinary default-OFF Build cannot certify the enabled backend. Paragraph layout,
GPU/display/mobile and full V2-M9 remain open.

## Font and shaping ownership

`Font::Create` copies 1 byte–16 MiB of caller-supplied font bytes, selects Unicode cmap on a scalable
face (index 0..31) and owns its FreeType library/face and referenced HarfBuzz font. Caller bytes may
be destroyed immediately. Factory/provider/font rejection returns null; there is no synthetic glyph
or host system-font fallback. Font files and licenses come from the application; none are bundled.
Use trusted application fonts with maintained native libraries. These limits bound adapter-owned
inputs/output, not every internal allocation or parser operation in native font libraries.

All Font methods run serially on their caller thread; there are no background jobs, shared global
atlas caches or file reads. Independent Fonts own independent FreeType state. Ordinary allocation
exceptions propagate; native/options/UTF8/shape/raster/capacity failures return `BuildResult` with a
specific error and no partial packet. Failed requests do not invalidate earlier owning packets.

`Build` accepts one explicit horizontal direction/script/language run: LTR or RTL, four ASCII script
letters, a nonempty ASCII language label up to 35 letters/digits/hyphens, 8..128 physical pixel height,
finite baseline, bounded nonempty physical scissor and a caller-provided nonreserved texture ID.
The complete UTF8 run is at most 4,096 bytes / 1,024 codepoints. Overlong sequences, surrogate codepoints,
out-of-range scalars and truncated/stray continuation bytes reject. Line breaks, tabs, C0/C1 and
paragraph-direction controls reject. Known script mismatches reject; Common/Inherited/unknown-script
scalars may shape within a supplied run, with glyph zero rejected as MissingGlyph. Paragraph bidi
resolution, script itemization, wrapping and multi-font fallback are supplied by optional
[RuntimeTextLayout](../RuntimeTextLayout/README.md). This explicit-run API retains its supplied
script/font contract; richer style layout remains open.

HarfBuzz uses explicit direction/script/language, default OpenType shaping and monotone grapheme
clusters. Default ignorables influence shaping and are removed from output. GlyphPlacement preserves
native glyph IDs, UTF8 **byte** clusters and signed 26.6-pixel offsets/advances converted to floats.
RTL output follows HarfBuzz visual order; the supplied physical baseline is the pen origin, not an
automatic right-edge anchor. FreeType size changes notify HarfBuzz; both use no-hinting/no-embedded-bitmap
loads. Native kerning/ligatures/joining/mark placement are kept. IME's existing codepoint-indexed
`TextEditBuffer` is unchanged; byte clusters are not automatically caret/grapheme-editing policy.

## Raster and draw packets

FreeType rasterizes normal grayscale outline coverage. Only positive-pitch 256-level gray bitmaps
are accepted. Metric/bitmap dimensions are capped at 256 pixels, unique raster glyphs at 512, raw
coverage at 2 MiB and shaped output at 2,048 glyphs. Cumulative pen/offset/advance magnitudes are
bounded to 65,536 pixels. Color/bitmap-only fonts, vertical runs, arbitrary negative-pitch formats,
SDF, subpixel LCD and native color emoji are not provided by this profile.

A deterministic shelf atlas has 1,024-pixel width, power-of-two height ≤1,024 and one-pixel empty
borders. It owns at most 4 MiB of tightly packed straight-alpha RGBA8: white RGB with measured gray
coverage in alpha, including white transparent borders to avoid dark filtering fringes. Each visible
glyph becomes an indexed quad using HarfBuzz offsets and FreeType bearings. Packed linear RGBA tint,
scissor, texture ID and indexed geometry use existing UiVertex/UiDrawCommand/UiTextureUpload types.
Empty/space-only text keeps shaped advances but emits no texture/draw when it has no ink.

`TextPacket` is noncopyable/nonmovable and owns glyphs, vertices, indices, commands and atlas bytes.
Its unique ownership address remains stable; `View()` borrows those arrays only while the packet
lives. It remains usable after Font destruction. No pointer references FreeType's reusable glyph slot.
UI uploads are immutable, linear-filtered generations; changing pixels requires a fresh ID from the
embedding host's texture namespace. Cache/reuse unchanged packets rather than reshaping every frame.
Dropping a packet does not release a native image: call the existing surface `ReleaseSpriteTextures`
for its immutable UI IDs between acquired frames, and refresh uploads after surface recreation.
Native surface fence/copy/retirement ownership stays authoritative. Combine all UI in its existing
single RenderUi call per acquired frame; this adapter neither owns a surface nor submits extra passes.
Native GPU/display acceptance is still pending, even though the packet uses the existing native path.

## Existing Runtime document adapter

`BuildElement` consumes a const, already-laid-out `UIDocument` Label/Button and its current `text`.
Call Runtime's `RefreshLocalization` and `Layout` first; no second localization table or text cache
is introduced. Disabled documents or ancestors and fully clipped bounds produce an empty successful
packet. Missing elements, invalid bounds, unsupported kinds or parent chains deeper than 256 reject.
The document adds only an inline read-only `Enabled()` query, with no layout/storage change.

The reference clips to the intersection of the element, ancestors and viewport; it does not add an
overflow-visible policy. `pixels_per_unit` (0.25..8) maps logical coordinates to physical UI pixels
and rounds the logical font height to the supported physical 8..128 range. The baseline is the
element's physical top plus that font height; scissor rounds inward. Caller must supply the actual
framebuffer density/extent and re-layout after resize; no display backend is queried. The run's
baseline/scissor are derived here; direction/script/language/color/texture ID remain explicit style
inputs. ✅ Optional RuntimeTextLayout accepted bounded CPU paragraph bidi, script-run font fallback,
wrapping and cluster-caret mapping in both selected Linux client link modes. StyleSheet/RichText
itemization, broader typography/editing and target-device rendering remain further gates.

```cpp
// Application owns licensed fontBytes and a noncolliding immutable texture generation.
auto font = nexora::runtime::text::Font::Create(fontBytes);
if (!font) return; // Report an unusable font through the embedding application.
document.RefreshLocalization(localization);
document.Layout();
nexora::runtime::text::ElementOptions options;
options.run.texture_id = nextTextureGeneration;
options.run.script = "Latn";
options.run.language = "en";
auto result = font->BuildElement(document, labelId, options);
if (result.packet) {
  auto draws = result.packet->View();
  // Borrow draws through this frame's one RenderUi, or merge into the complete owning UI packet.
}
```


## Shared measurement and optional paragraph consumer

`Font::Shape` returns owned native glyph/byte-cluster/advance data without raster/atlas allocation;
Font::Build uses that exact path before rasterizing, preserving the existing run contract.
`HasGlyph` checks a Unicode scalar through the owned cmap. Both remain caller-serialized and use
only the existing HarfBuzz/FreeType SDKs. `ResolveTextElement` exposes the same validated localized
element geometry/ancestor clip/density preparation used by BuildElement; absent run with no error
means disabled/clipped. The optional higher-level [RuntimeTextLayout](../RuntimeTextLayout/README.md)
uses these APIs for explicit-font paragraph bidi, script-run fallback, greedy wrapping and shaped-
cluster caret geometry. RuntimeText gains no ICU/layout dependency. Its [native composition cases](../../Tests/RuntimeTextLayout/paragraph-validation.md)
passed ✅ both selected Linux client link modes; GPU/display and broader paragraph/style/editing production gates remain open.
