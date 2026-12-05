#include "Nexora/RuntimeTextLayout/Presentation.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <tuple>
using namespace nexora::runtime;
using namespace nexora::runtime::text;
using namespace nexora::runtime::text::layout;
namespace {
void Require(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}
std::vector<std::byte> Read(const char *path) {
  std::ifstream file(path, std::ios::binary | std::ios::ate);
  Require(file.good(), "supplied font exists");
  auto size = file.tellg();
  Require(size > 0 && size <= static_cast<std::streamoff>(MaximumFontBytes), "bounded native font");
  std::vector<std::byte> result(static_cast<std::size_t>(size));
  file.seekg(0);
  file.read(reinterpret_cast<char *>(result.data()), static_cast<std::streamsize>(result.size()));
  Require(file.good(), "complete native font");
  return result;
}
std::unique_ptr<ParagraphLayout> Layout(const char *font) {
  auto bytes = Read(font);
  const std::array<FontSource, 1> fonts{{{bytes, 0}}};
  auto result = ParagraphLayout::Create(fonts);
  Require(result != nullptr, "actual owning native font layout");
  return result;
}
ParagraphOptions Options() {
  ParagraphOptions o;
  o.maximum_width = 480;
  o.origin_x = o.origin_y = 8;
  o.texture_id_base = 100;
  o.clip = {0, 0, 1024, 1024};
  return o;
}
std::unique_ptr<ParagraphPacket> Build(ParagraphLayout &layout, std::string_view text,
                                       ParagraphOptions o = Options()) {
  auto result = layout.Build(text, o);
  Require(result.error == TextError::None && result.packet, "native paragraph built");
  return std::move(result.packet);
}
CaretStop Focus(const ParagraphTextEditor &editor) {
  auto snapshot = editor.Snapshot();
  Require(snapshot && snapshot->preferred_caret.has_value(), "actual retained native focus");
  Require(snapshot->preferred_caret->utf8_byte_offset == snapshot->selection.focus,
          "source focus identity");
  return *snapshot->preferred_caret;
}
// Public geometry oracle, independent of editor's retained state and command implementation.
std::vector<CaretStop> Ordered(const ParagraphPacket &packet) {
  std::vector<CaretStop> stops(packet.Carets().begin(), packet.Carets().end());
  std::ranges::sort(stops, [](const auto &a, const auto &b) {
    return std::tuple(a.line, a.x, a.utf8_byte_offset, a.baseline_y) <
           std::tuple(b.line, b.x, b.utf8_byte_offset, b.baseline_y);
  });
  stops.erase(std::unique(stops.begin(), stops.end()), stops.end());
  Require(!stops.empty(), "native visual geometry exists");
  return stops;
}
void WalkAndBidi(ParagraphLayout &layout) {
  TextEditBuffer buffer;
  buffer.Set("abc אבג 123 xyz");
  auto editor = ParagraphTextEditor::Create(buffer);
  Require(editor != nullptr, "bridge");
  auto packet = Build(layout, buffer.Text());
  auto stops = Ordered(*packet);
  Require(editor->SetSelection(stops.front().utf8_byte_offset, stops.front().utf8_byte_offset) &&
              editor->MoveVisual(*packet, VisualCaretMove::LineLeft),
          "visual start");
  Require(Focus(*editor) == stops.front(), "first actual stop");
  std::size_t at = 0;
  std::uint32_t random = 0x519fa1;
  bool reversed = false, duplicate_byte = false;
  for (std::size_t i = 1; i < stops.size(); ++i)
    reversed |= stops[i].utf8_byte_offset < stops[i - 1].utf8_byte_offset;
  for (const auto &a : stops)
    for (const auto &b : stops)
      duplicate_byte |= a.utf8_byte_offset == b.utf8_byte_offset && a.x != b.x;
  Require(reversed && duplicate_byte, "actual native bidi topology exercised");
  const auto history = buffer.UndoDepth();
  for (unsigned step = 0; step < 1024; ++step) {
    random = random * 1664525U + 1013904223U;
    const bool right = (random >> 30) != 0;
    at = right ? std::min(at + 1, stops.size() - 1) : (at ? at - 1 : 0);
    Require(editor->MoveVisual(*packet, right ? VisualCaretMove::Right : VisualCaretMove::Left) &&
                Focus(*editor) == stops[at],
            "1024 independent canonical native-stop walk");
  }
  Require(buffer.Text() == packet->Source() && buffer.UndoDepth() == history,
          "navigation never edits source/history");
  // Mouse hit's actual tuple survives capture and the newly shaped display, including shared bytes.
  bool clicked = false;
  for (const auto &stop : stops) {
    auto hit = packet->HitTest(stop.x, packet->Lines()[stop.line].y + 1);
    if (!hit || hit->utf8_byte_offset != stop.utf8_byte_offset)
      continue; // Same-pixel tie policy chooses one native byte.
    auto other = packet->ResolveCaret(hit->utf8_byte_offset);
    if (!other || *other == *hit)
      continue;
    Require(editor->PlaceCaret(*packet, stop.x, packet->Lines()[stop.line].y + 1) &&
                Focus(*editor) == *hit,
            "click retains bidi side");
    EditPresentationStyle style;
    style.solid_texture_id = 500;
    auto view = BuildEditPresentation(layout, *editor, Options(), style);
    Require(view.packet && view.packet->ResolvedCaret() == hit,
            "render retains clicked native side");
    style.use_editor_caret = false;
    auto overridden = BuildEditPresentation(layout, *editor, Options(), style);
    Require(overridden.packet && overridden.packet->ResolvedCaret() == other,
            "explicit affinity override");
    clicked = true;
    break;
  }
  Require(clicked, "actual ambiguous bidi click covered");
  Require(editor->MoveVisual(*packet, VisualCaretMove::LineLeft), "collapse start");
  auto anchor = Focus(*editor);
  for (unsigned i = 0; i < 5; ++i)
    Require(editor->MoveVisual(*packet, VisualCaretMove::Right, true), "shift right");
  Require(editor->Selection().anchor == anchor.utf8_byte_offset && Focus(*editor) == stops[5],
          "stable shift anchor");
  Require(editor->MoveVisual(*packet, VisualCaretMove::Left) && Focus(*editor) == anchor,
          "selection collapses without extra step");
  Require(editor->MoveLogical(1) && !editor->Snapshot()->preferred_caret,
          "logical movement clears affinity");
}
void VerticalAndGeometry(ParagraphLayout &layout) {
  TextEditBuffer buffer;
  buffer.Set("abcdefghij\nx\n\nabcdefghij");
  auto editor = ParagraphTextEditor::Create(buffer);
  auto o = Options();
  auto packet = Build(layout, buffer.Text(), o);
  Require(packet->Lines().size() == 4 && editor && editor->SetSelection(8, 8), "hard/empty lines");
  auto original = packet->ResolveCaret(8);
  Require(original.has_value() && editor->MoveVisual(*packet, VisualCaretMove::Down),
          "down to short line");
  Require(Focus(*editor).line == 1 && Focus(*editor).x < original->x, "short line clamps position");
  Require(editor->MoveVisual(*packet, VisualCaretMove::Down) && Focus(*editor).line == 2,
          "empty line");
  Require(editor->MoveVisual(*packet, VisualCaretMove::Down) && Focus(*editor).line == 3 &&
              std::abs(Focus(*editor).x - original->x) < .001F,
          "sticky X survives short/empty lines");
  Require(editor->MoveVisual(*packet, VisualCaretMove::Up, true) &&
              editor->MoveVisual(*packet, VisualCaretMove::Up, true) &&
              editor->MoveVisual(*packet, VisualCaretMove::Up, true) && Focus(*editor) == original,
          "shift vertical preserves preferred X");
  Require(editor->MoveVisual(*packet, VisualCaretMove::LineRight) &&
              Focus(*editor).utf8_byte_offset == 10,
          "physical line right");
  Require(editor->MoveVisual(*packet, VisualCaretMove::LineLeft) &&
              Focus(*editor).utf8_byte_offset == 0,
          "physical line left");
  // Reflow invalidates the complete retained geometry and sticky coordinate, without text changes.
  Require(editor->SetSelection(8, 8) && editor->MoveVisual(*packet, VisualCaretMove::Down),
          "establish sticky goal");
  o.origin_x += 200;
  auto moved = Build(layout, buffer.Text(), o);
  Require(editor->MoveVisual(*moved, VisualCaretMove::Down) &&
              editor->MoveVisual(*moved, VisualCaretMove::Down) &&
              Focus(*editor).x < original->x + 200,
          "changed geometry resets sticky X to current short-line focus");
  o = Options();
  o.maximum_width = 70;
  buffer.Set("one two three four five");
  Require(editor->Refresh(), "adopt wrap source");
  auto wrapped = Build(layout, buffer.Text(), o);
  Require(wrapped->Lines().size() > 1, "actual soft wrap");
  auto byte = wrapped->Lines()[1].utf8_begin;
  auto upstream = wrapped->ResolveCaret(byte, CaretAffinity::Upstream);
  auto downstream = wrapped->ResolveCaret(byte, CaretAffinity::Downstream);
  Require(upstream && downstream && upstream->line + 1 == downstream->line,
          "shared wrap byte has two native sides");
  Require(editor->SetSelection(byte, byte) && editor->MoveVisual(*wrapped, VisualCaretMove::Left),
          "wrap left");
  Require(Focus(*editor).line == upstream->line, "left starts on upstream side");
  Require(editor->SetSelection(byte, byte) &&
              editor->MoveVisual(*wrapped, VisualCaretMove::LineLeft) &&
              Focus(*editor) == *downstream,
          "line left uses downstream wrap side");
  // Earlier owned packet remains valid after layout/editor and source change.
  Require(wrapped->Source() == buffer.Text() && packet->Source() != buffer.Text(),
          "owned historical source");
}
void Ligatures(const char *serif) {
  auto layout = Layout(serif);
  TextEditBuffer buffer;
  buffer.Set("office é");
  auto editor = ParagraphTextEditor::Create(buffer);
  auto packet = Build(*layout, buffer.Text());
  bool exercised = false;
  for (const auto &cluster : packet->Clusters()) {
    if (cluster.utf8_begin >= 5 || cluster.utf8_end - cluster.utf8_begin < 2)
      continue;
    const auto inside = cluster.utf8_begin + 1;
    Require(editor->SetSelection(inside, inside) &&
                editor->MoveVisual(*packet, VisualCaretMove::Left) &&
                Focus(*editor).utf8_byte_offset == cluster.utf8_begin,
            "ligature first snaps left");
    Require(editor->SetSelection(inside, inside) &&
                editor->MoveVisual(*packet, VisualCaretMove::Right) &&
                Focus(*editor).utf8_byte_offset == cluster.utf8_end,
            "ligature first snaps right");
    exercised = true;
    break;
  }
  Require(exercised, "actual native ligature present");
  Require(!editor->SetSelection(8, 8), "combining interior refuses");
  Require(editor->SetSelection(7, 7) && editor->MoveVisual(*packet, VisualCaretMove::Right) &&
              Focus(*editor).utf8_byte_offset == buffer.Text().size(),
          "combining grapheme stays whole");
  auto snapshot = editor->Snapshot();
  layout.reset();
  editor.reset();
  Require(snapshot && packet->Source() == buffer.Text() && !packet->Carets().empty(),
          "native stops and snapshot survive owners");
}
void Limits(ParagraphLayout &layout) {
  TextEditBuffer buffer;
  buffer.Set("abc");
  auto editor = ParagraphTextEditor::Create(buffer);
  auto packet = Build(layout, buffer.Text());
  Require(editor && editor->SetSelection(1, 1) &&
              editor->MoveVisual(*packet, VisualCaretMove::Right),
          "retained valid focus");
  auto before = Focus(*editor);
  const auto selection = editor->Selection();
  const auto depth = buffer.UndoDepth();
  Require(!editor->MoveVisual(*packet, static_cast<VisualCaretMove>(255)) &&
              Focus(*editor) == before,
          "invalid command preserves state");
  Require(!packet->ResolveCaret(4) && !packet->ResolveCaret(1, static_cast<CaretAffinity>(255)),
          "resolver admission");
  auto utf8 = Build(layout, "é");
  Require(!utf8->ResolveCaret(1), "resolver refuses UTF8 continuation");
  auto foreign = Build(layout, "xyz");
  Require(!editor->MoveVisual(*foreign, VisualCaretMove::Left) &&
              !editor->PlaceCaret(*packet, std::numeric_limits<float>::quiet_NaN(), 10) &&
              editor->Selection() == selection && Focus(*editor) == before,
          "foreign/invalid hit is transactional");
  Require(editor->BeginComposition() && editor->UpdateComposition("é") &&
              !editor->MoveVisual(*packet, VisualCaretMove::Left) &&
              !editor->Snapshot()->preferred_caret && editor->Snapshot()->preedit.has_value(),
          "IME navigation refuses without leaking committed geometry");
  Require(editor->CancelComposition() && Focus(*editor) == before,
          "cancel restores original geometry");
  Require(editor->BeginComposition() && editor->UpdateComposition("x") &&
              editor->CommitComposition() && !editor->Snapshot()->preferred_caret &&
              buffer.UndoDepth() == depth + 1,
          "commit clears geometry and records once");
  Require(editor->Undo() && !editor->Snapshot()->preferred_caret && buffer.Text() == "abc",
          "undo resets geometry");
  buffer.Set("foreign");
  Require(!editor->MoveVisual(*packet, VisualCaretMove::Down) && !editor->Snapshot(),
          "stale source refuses");
  Require(editor->Refresh() && !editor->Snapshot()->preferred_caret, "refresh resets geometry");
  buffer.Set(std::string(1024, 'x'));
  Require(editor->Refresh(), "maximum scalar source");
  auto o = Options();
  o.maximum_width = 16000;
  o.clip = {0, 0, 16384, 16384};
  auto maximum = Build(layout, buffer.Text(), o);
  Require(maximum->Carets().size() <= ParagraphTextEditor::MaximumVisualStops &&
              editor->MoveVisual(*maximum, VisualCaretMove::LineLeft) &&
              editor->MoveVisual(*maximum, VisualCaretMove::LineRight) &&
              Focus(*editor).utf8_byte_offset == 1024,
          "maximum admitted source fits bounded native geometry");
  TextEditBuffer empty;
  auto empty_editor = ParagraphTextEditor::Create(empty);
  auto empty_packet = Build(layout, "");
  Require(empty_editor && empty_editor->MoveVisual(*empty_packet, VisualCaretMove::Down) &&
              Focus(*empty_editor).utf8_byte_offset == 0,
          "empty native line navigation");
  std::cout << "PARAGRAPH_NAVIGATION_LIMITS commands=1 utf8=1 stale=1 ime=1 reset=1 stops8192=1 "
               "source1024=1 transactional=1\n";
}
} // namespace
int main(int argc, char **argv) {
  try {
    Require(argc == 3 || argc == 4, "actual serif/sans font paths required");
    auto layout = Layout(argv[2]);
    if (argc == 4)
      Limits(*layout);
    else {
      WalkAndBidi(*layout);
      VerticalAndGeometry(*layout);
      Ligatures(argv[1]);
      std::cout << "PARAGRAPH_NAVIGATION native_fonts=1 bidi=1 click_render=1 wrap=1 ligature=1 "
                   "vertical=1 sticky_x=1 selection=1 geometry=1 ownership=1 replay1024=1\n";
    }
    return 0;
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
