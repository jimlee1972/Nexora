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

## Grapheme-safe editing over the Runtime buffer

`ParagraphTextEditor::Create(buffer, maximum_undo)` borrows one host-owned TextEditBuffer and owns
an exact committed-source snapshot, logical UTF8 byte selection and ICU root-locale extended-
grapheme/scalar boundary maps. The buffer must outlive the bridge; serialize all host/buffer/editor
calls on the caller thread. No jobs, input dispatch, clipboard, font lookup, surface or OS IME calls
are introduced. Multiple independently created bridges must explicitly Refresh after another
changes the source. The bridge is noncopyable and does not become a second authoritative text store.

Accepted committed/prospective text is at most4096 UTF8 bytes/1024 scalars, with the paragraph's
strict UTF8/LF/control policy and no normalization. Editing does not require font coverage or run
shaping; Build reports missing glyph/script/capacity separately afterward. Native ICU grapheme
boundaries keep combining marks, emoji modifiers, regional-indicator pairs and ZWJ families intact.
SetSelection takes original byte boundaries; reversed anchor/focus is valid. Insert replaces the
selected range; Backspace/DeleteForward remove whole selected or adjacent graphemes. A newly joined
grapheme can absorb a proposed post-edit caret, which snaps forward to its next complete boundary.
MoveLogical accepts-1/+1 in logical grapheme order, optionally extending the anchor; collapsing a
selection moves to its requested end without an extra step. Visual bidi arrow/affinity policy and
selection-highlight rendering remain host work. Boundary no-ops create no undo record.

ParagraphPacket now owns Source(), at most its original4096-byte input, alongside existing native
geometry. PlaceCaret calls its real HitTest and accepts only an exact committed-source match and
an ICU grapheme boundary. Shaped ligatures retain the native cluster edges; no internal-ligature
pixel position is invented. Packets retain source/glyph/caret ownership after fonts/layout die.
Hosts still supply the desired current layout/density/viewport packet; source equality does not
infer resize/geometry freshness. Disabled/clipped packets have no editable hit geometry.

Current compares the host committed text, composition state, selected source range and preedit
against the bridge's exact snapshot. A material host mutation, foreign preedit replacement or
source-mismatched packet refuses edits/caret movement without modifying buffer/selection/history.
Refresh explicitly adopts supported committed host text and collapses at end; active composition
must first be cancelled by its actual owner. Exact same source bytes remain logically compatible,
including after undo; there is no hidden content generation, normalization or ownership capability.

BeginComposition reserves the current selected codepoint range in the existing buffer; repeated
UpdateComposition validates the full prospective replacement against text limits while leaving
committed source and history untouched. Commit replaces once and produces one undo record; Cancel
retains original source/selection/history. Other editor mutations/Undo refuse during composition.
Destruction cancels only this bridge's unchanged pending composition; host-replaced preedit stays
host-owned. The host controls real platform event routing, preedit display, focus and redraw.

The explicit undo limit is1..64 (default32). New range operations retain that many recent records;
no-op range edits can trim old history without creating a record. Undo restores text and collapses
the clamped old focus forward to a grapheme boundary; it does not restore visual affinity/selection
history or offer redo. An old host undo target outside this text profile refuses without consuming
it. Source, maps, core buffer/history and caret publication stage all potentially throwing copies
before committing; validation/native ICU/quota failure preserves the whole prior edit. Standard
allocation exceptions propagate. Tick-free editing is bounded allocating synchronous work, not an
allocation-free/realtime or sandboxed native-parser claim. Pre-existing host history remains host-
owned and may affect staged copy cost before bounded edits; no global process-memory cap is inferred.

Runtime keeps codepoint-only methods and no ICU/layout dependency. Its new range APIs retain legacy
one-point insertion/history semantics and expose explicit cancellation/composition-range/history
queries. Public C++ consumers must rebuild for the changed TextEditBuffer/ParagraphPacket layouts;
stable C ABI and serialized formats do not change. [Editing/IME validation](../../Tests/RuntimeTextLayout/paragraph-editing-validation.md)
passed ✅302 required executions at `1df33e3c` in [manual Action 47450762774](https://github.com/jimlee1972/Nexora/actions/runs/47450762774), zero selected skips/failures/errors.
The [source-bound receipt](../../Tests/Hardening/paragraph-editing-native-acceptance-2026-12-05.json) retains four independently verified ZIP/source/
recipe/JUnit/SDK/font/proof identities and25 selected hashes, including all ten editing inputs.
Physical/mobile/display/OS IME, rich styles, selection rendering, broader editing and full V2-M9
remain open.

## Owning edit presentation packets

`ParagraphTextEditor::Snapshot()` captures a current owning display projection. Outside composition,
it contains committed source and logical selection. During composition it replaces the old selected
range with the current preedit, reports that display byte range and collapses display focus at its
end. Committed TextEditBuffer text/history and the editor's original range remain untouched. A
material host/preedit mismatch returns no snapshot; captures allocate before publication and require
the same external serialization. Snapshot display bytes may join adjacent graphemes; shaping decides
actual visual edges rather than inventing a cursor inside a newly joined cluster.

`BuildEditPresentation(layout, editor, options, style)` shapes that snapshot through the actual
ParagraphLayout and returns one owning ParagraphEditPacket. Existing ParagraphPacket now retains
exact logical source intervals and leading/trailing X edges for every native HarfBuzz cluster.
Selections intersect those intervals and highlight the **whole** intersected shaping cluster;
logical edits retain their existing grapheme range. Visual intervals merge only when touching or
overlapping on one line, preserving unselected gaps in mixed bidi text. Zero-width clusters and LF
alone have no area; no synthetic newline-selection marker or interior-ligature position is added.

Upstream affinity chooses the native ending source edge; Downstream chooses its beginning edge.
This selects the previous/next native line at a soft wrap and the distinct visual sides at bidi
boundaries. A logical focus inside a merged ligature resolves to the exposed earlier/later native
cluster edge. Empty/ignorable runs fall back to actual CaretStops; ResolvedCaret reports the chosen
byte/line/X/baseline and can differ from logical focus. This explicit visual resolution does not
implement automatic visual keyboard navigation, platform IME cursor/subrange attributes or blink.
The host supplies current focus/visibility/timing/style and desired viewport/layout options.

The packet concatenates selection backgrounds, the existing native glyph draw data, projected
preedit underlines and the caret in that painter order. All indexes are32-bit and rebased into one
owning vertex/index buffer; at most one solid-color batch per decoration kind is added. Underlines
use the bottom of each configured line-height box, not inferred font descent metrics. Caret/underline
thickness is finite0.5..8 physical pixels. Glyph and decoration commands share the physical scissor;
visible decoration metadata is clipped before publication. The explicit visible-rectangle quota is
1..4096. Hidden/clipped decorations consume no rectangle slot. Invalid style, texture admission,
current editor, native shape or capacity produces a specific error and no partial packet, without
changing the source/selection/preedit/history or earlier packets. Native TextError remains available.
Standard allocation exceptions propagate before output publication; work is synchronous and bounded
by existing input/shape/atlas counts plus cluster sorting, with allocations and no realtime claim.

The host admits a nonreserved solid_texture_id outside **all** [texture_id_base,base+maximum_runs)
reserved glyph IDs. The packet owns one white1×1 tightly packed immutable linear RGBA upload when
any solid quad is visible; identical white generations may reuse a host-admitted ID. Changed glyph
pixels still require fresh glyph ranges. Native child packets own glyph atlases; the stable owning
edit packet keeps every upload span valid after layout/fonts/editor/buffer destruction. View borrows
only this packet through the host's existing single frame RenderUi. GPU allocation, submission,
texture namespace/retirement/recreation and release remain the surface/host authority. No Renderer/
Runtime reverse dependency, new feature/module/SDK, shader, stable C ABI or serialized format is added.

[Edit presentation validation](../../Tests/RuntimeTextLayout/edit-presentation-validation.md) passed ✅306
required executions at `6d58541a` in [manual Action 47454913365](https://github.com/jimlee1972/Nexora/actions/runs/47454913365), zero selected skips/failures/errors.
The [source-bound receipt](../../Tests/Hardening/paragraph-edit-presentation-native-acceptance-2026-12-05.json) retains four independently verified ZIP/source/
recipe/JUnit/SDK/font/proof identities and28 selected hashes, including all ten presentation inputs.
Existing302-execution edit acceptance remains source-bound; the current presentation matrix selects
306 cases and ten configured three-source layout graphs. Actual GPU/display/mobile/OS IME, visual
keyboard policy, styled/rich preedit attributes, selection newline markers and complete V2-M9 stay open.

## Visual caret navigation and retained native affinity

`ParagraphPacket::ResolveCaret(byte, affinity)` centralizes the existing cluster-edge policy and
returns an actual owned native stop. Invalid byte/continuation/affinity refuses. `MoveVisual(packet,
move, extend)` supports physical Left/Right/Up/Down/LineLeft/LineRight on the current committed
source. It uses finite, grapheme-safe native stops sorted by line/X/source byte/baseline and deduplicated
by their complete tuple. Same-pixel distinct bytes and same-byte distinct visual edges remain separate,
so zero-distance steps are possible. This deterministic bounded policy is not a complete platform
keyboard/UAX caret policy; hosts map Home/End, input, focus and shortcuts themselves.

The editor retains at most8192 native stops, with exact vector equality for geometry compatibility,
and actual anchor/focus tuples. PlaceCaret retains its actual HitTest edge; shift movement preserves
the logical anchor. Horizontal nonshift selection collapse chooses the requested visual end without
another step. A logical caret inside a ligature first snaps to the requested exposed native edge.
Vertical movement chooses nearest X on the adjacent line, with leftmost/lower-byte ties, preserving
its original goal across short/empty lines. At outer lines it stays put. Physical line ends use that
line's first/last ordered stop. Logical edits, SetSelection, Refresh, undo and committed IME clear
retained geometry; active composition refuses navigation. Cancel preserves committed geometry.
A changed exact stop vector resets sticky X and resolves anchor/focus from source using affinity.
Hosts still choose the current viewport/density/layout packet; source equality is not a freshness token.

Noncomposition Snapshot optionally owns the retained native focus; preedit never exports the old
committed tuple. Presentation honors that focus only when its byte matches and the **exact tuple**
exists in the newly shaped paragraph. Otherwise the shared resolver uses style affinity. Set
`use_editor_caret=false` for an explicit style override. This makes clicked bidi/wrap sides render
consistently while refusing stale geometry. Geometry cache staging allocates before publication;
failed source, command, geometry, quota or composition admission preserves selection and cache.
Navigation makes no TextEditBuffer or undo-history writes and retains no borrowed font/packet spans.
C++ consumers must rebuild; stable C ABI, module/dependency and serialized formats are unchanged.

[Visual navigation validation](../../Tests/RuntimeTextLayout/visual-navigation-validation.md) passed ✅310
required executions at `68980847` in [manual Action 47457804148](https://github.com/jimlee1972/Nexora/actions/runs/47457804148), zero selected skips/failures/errors.
The [source-bound receipt](../../Tests/Hardening/paragraph-visual-navigation-native-acceptance-2026-12-05.json) retains four verified ZIP/source/recipe/
JUnit/SDK/font/proof identities and29 selected hashes, including all ten navigation inputs. Both
112-case clients and43-case headless profiles passed in each link mode, including actual client
fonts/bidi/wrap/ligature/vertical/click/render tests and an independent1024-step visual-stop walk.
Earlier302/306 receipts remain pinned to their tested sources.
Physical/GPU/display/OS IME, rich preedit attributes, platform keyboard/accessibility policy and full
V2-M9 remain open.
