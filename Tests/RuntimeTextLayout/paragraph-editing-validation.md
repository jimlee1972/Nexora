# Paragraph editing and IME validation

Status: implementation authored; exact-source native/manual acceptance pending. Static validation
alone does not execute local configure/build/CTest/fonts/ICU/shaping or certify this reference.

`runtime_text.paragraph_editing` uses actual ICU extended-grapheme boundaries and real supplied
DejaVu fonts/HarfBuzz/FreeType paragraph packets. Mixed Hebrew/Arabic/Latin/numbers, wrapping,
combining marks and ligature hits must preserve original byte edges and source ownership after font/
layout destruction. Logical selection/movement, modifier/flag/ZWJ/combining deletion, joining-caret
snap, range preedit updates/commit/cancel, single undo, source/foreign-preedit refusal and explicit
host recovery run through the existing Runtime TextEditBuffer. A512-step independent UTF8 token
sequence/range-edit/selection/history oracle compares actual text/caret/bounds after every action.

`runtime_text.paragraph_editing_limits` exercises exact4096 bytes/1024 scalars/64 retained records,
one-past/history options, eight malformed/control inputs, prospective IME replacement and history
retention/exhaustion. Core tests retain original multi-byte one-point insertion and80-record legacy
history, explicit bounded no-op/range trimming, actual selected-range IME/undo and malformed range/
UTF8 rejection. Unsupported host text/undo targets and foreign active/preedit replacements must
refuse without consuming history or publishing edits; owner destruction cancels only its unchanged
pending composition. Native allocation-free/performance or simulated allocation-fault results are
not claimed. Existing `runtime.v1_m7_input_ui_localization` is required as a separate core regression.

The manual matrix selects108 client/43 headless cases per linkage,302 required executions with zero
selected skips/failures/errors. Both clients must retain actual edit/limits proof packets; headless
must retain null edit execution and ten actual configured optional graphs proving two layout sources,
private ICU, no reverse Runtime dependency and Shipping/headless/prerequisite stripping. Exact source/
recipe/JUnit/SDK/font identities and ten selected editing input hashes must independently match;
all prior paragraph/state/layer/codec/navigation/network integration proofs remain required.

Only exact source-content freshness is checked; host viewport/font/layout generation, visual bidi
arrow affinity, internal-ligature positions, highlight/preedit rendering, input/focus/OS IME,
clipboard/redo/rich styles, physical/mobile and complete V1/V2 UI milestones remain open.
