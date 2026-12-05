# Paragraph edit presentation validation

Status: implementation authored; exact-source native/manual acceptance pending. No local native
configure/build/CTest/font/shaping/SDK or actual GPU/display/OS IME acceptance is claimed.

`runtime_text.paragraph_edit_view` shapes actual supplied DejaVu fonts with ICU/HarfBuzz/FreeType.
A separate font owner supplies independent Latin/RTL advances for selection extents. An independent
consumer reads only final UiDrawData indexed quads, commands, texture bytes and tint/source-over
rules to verify solid background pixels, real glyphs painting above selection, caret color and
physical scissor. Pure RTL, discontiguous mixed-bidi selection, shared-byte bidi/wrap affinity and
partial native ligature selection/caret must preserve actual cluster edges and unselected gaps.
Range IME display projection/underline/caret must leave committed buffer/selection/history unchanged;
old previews own bytes/ranges after later updates, foreign preedit refuses, and all native/solid
uploads remain valid after fonts/layout/editor/buffer destruction.

`runtime_text.paragraph_edit_view_limits` checks eleven invalid texture/style cases, full reserved
run-range collision and exclusive-end admission, actual visible-rectangle quota refusal and exact
one-rectangle acceptance. Native options/line failures retain TextError and old packets. Fully
clipped decoration produces no white upload/pixels; an empty native line draws exactly one1×32
caret, and an empty committed buffer can preview preedit without committing. Source/selection/
history and earlier owning packets must survive every validation/capacity/native refusal.

The manual four-profile matrix selects110 client/43 headless cases per linkage,306 required
executions with zero selected skips/failures/errors. Both clients must retain actual view/pixel/
limits proofs; headless must retain null execution and ten actual configured optional graphs.
Current graph checks require three layout sources/private ICU/no reverse Runtime edge and
Shipping/headless/prerequisite stripping. Exact source/recipe/JUnit/SDK/font identities and ten
selected presentation input hashes must independently match. Earlier paragraph-edit, Input/UI,
state/layer/codec/navigation/network proofs stay required; the older editing graph marker now reports
three sources at this current source, while its original302-case receipt retains its prior scope.

CPU indexed-packet composition does not certify native GPU/display pixels. Logical deletion and
visual whole-shaping-cluster highlight intentionally have different granularity. Actual OS IME
caret/subrange attributes, blink/focus/input routing, visual keyboard navigation, newline-selection
markers, rich styles/clipboard/redo, physical/mobile and complete V2-M9 remain open.
