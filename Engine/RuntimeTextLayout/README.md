# Runtime paragraph layout contract

`Nexora::RuntimeTextLayout` is an optional CPU composition above RuntimeText, enabled with
`NEXORA_ENABLE_RUNTIME_TEXT_LAYOUT=ON` (default OFF). RuntimeText remains its existing HarfBuzz/
FreeType boundary; Runtime gains no reverse layout dependency. The layout source/target and its
ICU67+ uc/i18n discovery are omitted when disabled. Missing RuntimeText, headless and Shipping
Minimal/Dedicated force layout OFF; Shipping Full supports explicit ON/Monolithic. Configured SDK
tests are separately opt-in through `NEXORA_RUNTIME_TEXT_LAYOUT_PROFILE_TESTS` or an enabled layout,
so ordinary default-OFF tests do not require ICU/font fixtures. Parent SDK providers retain their
own package dependencies; the new layout's i18n dependency never leaks into RuntimeText/Runtime.

`ParagraphLayout::Create` owns1–8 explicitly supplied scalable Unicode fonts in fallback order.
Each uses Font::Create's16MiB/face-index bounds; aggregate font input is at most64MiB. Input spans
may be destroyed immediately. No system-font fallback, path lookup, callbacks or new localization
store is added. Fonts/native parsers must be maintained and trusted; these quotas do not sandbox
native font-library memory/computation. Objects and methods are synchronous, single-caller-thread-only,
non-reentrant and externally synchronized.

`Build(utf8, options)` accepts at most4096 UTF8 bytes/1024 scalar values. ICU conversion is strict:
overlong/surrogate/out-of-range/truncated input rejects, and a UTF16→original-UTF8-byte boundary map
is retained while building. LF is the supported hard paragraph break, including empty/trailing
paragraphs. Other C0/C1 controls, tabs/CR/Unicode line/paragraph separators and explicit bidi controls
are outside this profile and return InvalidOptions; no invisible embedding state is silently dropped.
No normalization rewrites source byte identity.

ICU resolves UAX9 once per LF-delimited paragraph with automatic first-strong (default LTR), explicit
LTR or explicit RTL base. Each measured/rendered line uses ubidi_setLine on that original paragraph,
including line-level trailing-whitespace reset; wrapped numeric-only lines retain the original base.
Visual bidi runs are split only at ICU grapheme boundaries into script runs. Common/Inherited clusters
adopt the previous strong script in that logical bidi run, or its next strong script, or Latin.
A grapheme containing conflicting strong scripts rejects rather than splitting it. This explicit
script policy is not full Script_Extensions/rich-style itemization.

The first supplied font covering every non-default-ignorable scalar in a resolved script run is
selected for the whole run. This preserves joining/ligatures and never changes fonts inside a
combining grapheme or joining run. No covering font returns MissingGlyph, even when unrelated fonts
could cover pieces of that run. Native Shape/Build errors are retained; color/bitmap/emoji-specific,
vertical and other raster profiles remain outside RuntimeText's grayscale outline contract.
HarfBuzz emits each selected run in its native visual order with original UTF8 byte clusters.

Line breaking uses ICU root-locale UAX14 opportunities and a greedy first-overflow policy. The
furthest legal break before the first measured overflow is used; a too-wide first word falls back
to ICU grapheme boundaries. Every final line is reshaped at its boundary. A single too-wide grapheme
returns Capacity instead of clipping/splitting it. Spaces are preserved and counted in advance;
there is no whitespace collapsing, hyphenation or ellipsis. Language is an explicit HarfBuzz label;
ICU breaks do not consult the host default locale. Font::Shape supplies the same native glyph/advance
path as Font::Build without raster/atlas work, avoiding texture construction during measurement.

Pixel height is8–128; maximum width1–16384 physical pixels; line height is pixel height–512. Origin,
width and conservative line-position bounds must stay within NativeText's±1,000,000 coordinates;
physical scissor stays within16384×16384. Alignment may be logical Start/End, Left/Right or Center.
Start/End follows the resolved paragraph base. Baselines are line-top+pixel-height with explicit
line spacing; automatic cross-font ascent/descent or typographic line-height policy is not inferred.
Only horizontal runs with nonnegative total X advance and zero Y advance are admitted.

Options bound lines≤64, final script/direction runs≤128, aggregate glyphs≤2048 and atlas bytes≤64MiB
(default16MiB). Measurement/final-shape work counts UTF16 units passed to native run shaping, including
repeated candidate prefixes (default1,048,576; hard cap8,388,608). A native over-capacity candidate
can trigger shorter grapheme wrapping; exhausted global work/line/run/glyph/atlas budgets reject the
whole build. Worst-case greedy work may be quadratic in input; bounds are not a wall-time guarantee.
Standard allocation exceptions may propagate. Validation/native/capacity failures publish no partial
packet and never invalidate an earlier owning result.

`ParagraphPacket` owns final native TextPackets and aggregate vertices, rebased32-bit indices,
commands, texture-upload views, glyph metadata, lines and shaped-cluster caret stops. Child packets
own their immutable RGBA atlases; upload spans remain valid after fonts/layout destruction while
this aggregate lives. The host reserves [texture_id_base,base+maximum_runs) for fresh immutable
texture generations and retires them through its existing surface/fence owner. Changed layout/pixels
must use a fresh range. Build only prepares CPU data; combine it into the frame's single RenderUi.
No GPU allocation/submission or native texture release is performed here.

Line/glyph/caret source positions are original UTF8 byte offsets. Caret stops are shaped-cluster
edges, including merged ligatures, not fabricated interior-ligature or per-codepoint positions.
HitTest accepts finite points inside the paragraph block and physical scissor, picks the line and
nearest visual stop, and chooses the lower source byte on an exact tie. Bidi boundaries may have
multiple visual stops for one logical offset. This is a bounded geometry/source map; IME's existing
codepoint TextEditBuffer, editing policy, affinity, selection and accessibility remain host authority.

`BuildElement` reuses RuntimeText's shared ResolveTextElement for a current laid-out Label/Button:
existing LocalizationTable refresh supplies text; document bounds derive physical width/origin/clip,
and pixels_per_unit0.25–8 scales rounded font height and line spacing. Disabled/clipped elements
produce an empty owning packet; missing/kind/ancestor/depth/bounds errors preserve rejection.
It never mutates the document, generates input, reflows other elements or creates another text store.

[Native bidi/font/wrap/caret and CPU document packet validation](../../Tests/RuntimeTextLayout/paragraph-validation.md)
passed ✅ both selected Linux client link modes at `23afae99`. All four profiles passed ten configured
optional graphs (150 total required executions, zero skips/failures/errors). The manual cloud matrix records actual ICU/library/font hashes, tests linked runtime
version and keeps existing single-run shaping cases required. Native GPU/display/mobile, full
Script_Extensions/controls/rich styles/font-metric/caret-editing profiles, production quality and
full V2-M9 remain open.
