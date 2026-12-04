#include "Nexora/RuntimeTextLayout/Editor.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string_view>
using namespace nexora::runtime;
using namespace nexora::runtime::text;
using namespace nexora::runtime::text::layout;
namespace {
void Require(bool ok, const char *message) {
  if (!ok)
    throw std::runtime_error(message);
}
std::vector<std::byte> Read(const char *path) {
  std::ifstream stream(path, std::ios::binary | std::ios::ate);
  Require(stream.good(), "real licensed font fixture exists");
  const auto size = stream.tellg();
  Require(size > 0 && size <= static_cast<std::streamoff>(MaximumFontBytes), "bounded real font");
  std::vector<std::byte> bytes(static_cast<std::size_t>(size));
  stream.seekg(0);
  stream.read(reinterpret_cast<char *>(bytes.data()), size);
  Require(stream.good(), "full native font bytes");
  return bytes;
}
std::unique_ptr<ParagraphPacket> Packet(ParagraphLayout &layout, const std::string &text,
                                        float width = 320) {
  ParagraphOptions options;
  options.texture_id_base = 100;
  options.origin_x = options.origin_y = 8;
  options.maximum_width = width;
  options.clip = {0, 0, 512, 512};
  auto result = layout.Build(text, options);
  Require(result.error == TextError::None && result.packet, "actual shaped paragraph packet");
  return std::move(result.packet);
}
void CoreTransactions() {
  TextEditBuffer buffer;
  buffer.Set("Aé漢Z");
  Require(buffer.ReplaceRange(1, 3, "β", 2) && buffer.Text() == "AβZ" && buffer.UndoDepth() == 1,
          "codepoint range replacement preserves multi-byte boundaries");
  Require(buffer.Undo() && buffer.Text() == "Aé漢Z", "one replacement undo");
  Require(buffer.BeginCompositionRange(1, 3, 2) && buffer.UpdateComposition("你好") &&
              buffer.Text() == "Aé漢Z" &&
              buffer.CompositionByteRange() == std::pair<std::size_t, std::size_t>{1, 6} &&
              !buffer.Undo() && !buffer.ReplaceRange(0, 0, "x"),
          "range preedit retains committed source and rejects interleaved undo/edit");
  Require(!buffer.UpdateComposition(std::string("\xc0\xaf", 2)) && buffer.Composition() == "你好",
          "invalid UTF8 does not replace preedit");
  Require(buffer.CommitComposition() && buffer.Text() == "A你好Z" && buffer.UndoDepth() == 1 &&
              buffer.Undo() && buffer.Text() == "Aé漢Z",
          "range IME commit is one text transaction");
  Require(buffer.BeginCompositionRange(1, 3) && buffer.UpdateComposition("cancel") &&
              buffer.CancelComposition() && buffer.Text() == "Aé漢Z" && buffer.UndoDepth() == 0,
          "cancel publishes no text or undo");
  Require(buffer.BeginComposition(1) && buffer.UpdateComposition("x") &&
              buffer.CommitComposition() && buffer.Text() == "Axé漢Z" && buffer.Undo(),
          "legacy one-point insertion preserved");
  buffer.Set("");
  for (unsigned i = 0; i < 80; ++i)
    Require(buffer.BeginComposition(0) && buffer.UpdateComposition("x") &&
                buffer.CommitComposition(),
            "legacy history retains existing uncapped behavior");
  Require(buffer.UndoDepth() == 80 && buffer.ReplaceRange(0, 0, "", 64) &&
              buffer.UndoDepth() == 64 && buffer.Text() == std::string(80, 'x') &&
              buffer.ReplaceRange(0, 1, "y", 4) && buffer.UndoDepth() == 4,
          "new bounded operations trim history even for a no-op without creating a new record");
  for (unsigned i = 0; i < 4; ++i)
    Require(buffer.Undo(), "exact retained history");
  Require(!buffer.Undo(), "old trimmed history does not resurrect");
  const auto snapshot = buffer.Text();
  for (unsigned mode = 0; mode < 6; ++mode) {
    bool accepted = false;
    if (mode == 0)
      accepted = buffer.ReplaceRange(2, 1, "x");
    if (mode == 1)
      accepted = buffer.ReplaceRange(0, 9999, "x");
    if (mode == 2)
      accepted = buffer.ReplaceRange(0, 0, std::string("\xed\xa0\x80", 3));
    if (mode == 3)
      accepted = buffer.ReplaceRange(0, 0, "x", 0);
    if (mode == 4)
      accepted = buffer.BeginCompositionRange(0, 9999);
    if (mode == 5)
      accepted = buffer.BeginCompositionRange(0, 0, 65);
    Require(!accepted && buffer.Text() == snapshot && !buffer.Composing() &&
                buffer.UndoDepth() == 0,
            "invalid range/UTF8/history limits preserve complete core buffer");
  }
}
void GraphemesAndIme() {
  TextEditBuffer buffer;
  buffer.Set("Aé👍🏽中");
  auto editor = ParagraphTextEditor::Create(buffer, 4);
  Require(editor && editor->Current(), "ICU-owned grapheme boundary bridge");
  const std::string original = buffer.Text();
  Require(editor->MoveLogical(-1) && editor->Selection() == ParagraphSelection{12, 12} &&
              editor->MoveLogical(-1, true) && editor->Selection() == ParagraphSelection{12, 4} &&
              editor->MoveLogical(1) && editor->Selection() == ParagraphSelection{12, 12},
          "logical movement and extension cross whole graphemes and collapse selection");

  Require(!editor->SetSelection(2, 2) && !editor->SetSelection(4, 8),
          "scalar and emoji-modifier interiors refuse");
  Require(editor->SetSelection(12, 12) && editor->Backspace() && buffer.Text() == "Aé中" &&
              editor->Selection() == ParagraphSelection{4, 4},
          "backspace removes complete modifier grapheme");
  Require(editor->Undo() && buffer.Text() == original && editor->SetSelection(1, 1) &&
              editor->DeleteForward() && buffer.Text() == "A👍🏽中",
          "forward delete removes complete combining grapheme");
  Require(editor->Undo() && editor->SetSelection(1, 12) && editor->BeginComposition(),
          "IME owns selected grapheme range");
  const auto depth = buffer.UndoDepth();
  Require(editor->UpdateComposition("漢字") && editor->UpdateComposition("你好") &&
              buffer.Text() == original && buffer.Composition() == "你好" &&
              buffer.UndoDepth() == depth && !editor->Undo() && !editor->Backspace() &&
              !editor->MoveLogical(1) && !editor->SetSelection(0, 0),
          "preedit changes neither source nor history and excludes editing");
  Require(editor->CommitComposition() && buffer.Text() == "A你好中" &&
              buffer.UndoDepth() == depth + 1 && editor->Selection() == ParagraphSelection{7, 7} &&
              editor->Undo() && buffer.Text() == original,
          "selected-range commit creates exactly one undo");
  Require(editor->SetSelection(1, 4) && editor->BeginComposition() &&
              editor->UpdateComposition("cancel") && editor->CancelComposition() &&
              buffer.Text() == original && editor->Selection() == ParagraphSelection{1, 4},
          "IME cancellation retains selection/source");
  buffer.Set("a");
  Require(!editor->Current() && !editor->Insert("x") && editor->Refresh(),
          "host mutation requires explicit refresh");
  Require(editor->Insert("́") && buffer.Text() == "á" &&
              editor->Selection() == ParagraphSelection{3, 3} && editor->Backspace() &&
              buffer.Text().empty(),
          "inserted combining mark joins one deletable grapheme");
  buffer.Set("́b");
  Require(editor->Refresh() && editor->SetSelection(0, 0) && editor->Insert("a") &&
              editor->Selection() == ParagraphSelection{3, 3},
          "new caret snaps forward over a newly joined grapheme");
  buffer.Set("🇹🇼👨‍👩‍👧‍👦\n");
  Require(editor->Refresh() && editor->Backspace() &&
              buffer.Text() == "🇹🇼👨‍👩‍👧‍👦" && editor->Backspace() &&
              buffer.Text() == "🇹🇼" && editor->Backspace() && buffer.Text().empty(),
          "LF, family ZWJ and flag pairs each delete as actual ICU graphemes");
  Require(editor->Backspace() && editor->DeleteForward() && editor->MoveLogical(-1) &&
              editor->MoveLogical(1) && !editor->MoveLogical(0),
          "empty editing and movement stay bounded");
  buffer.Set("abc");
  Require(editor->Refresh() && editor->SetSelection(1, 2) && editor->BeginComposition() &&
              buffer.UpdateComposition("foreign") && !editor->Current() &&
              !editor->CommitComposition() && !editor->CancelComposition(),
          "foreign preedit replacement cannot be committed by stale owner");
  Require(buffer.CancelComposition() && editor->Refresh() && editor->Current(),
          "host explicitly repairs foreign composition");
}
void NativePackets(const char *serifPath, const char *sansPath) {
  auto serif = Read(serifPath), sans = Read(sansPath);
  const std::array<FontSource, 2> sources{{{serif, 0}, {sans, 0}}};
  auto layout = ParagraphLayout::Create(sources);
  Require(layout != nullptr, "native ICU/HarfBuzz/FreeType owner");
  TextEditBuffer buffer;
  buffer.Set("office é אבג العربية 123\nwrapped words");
  auto editor = ParagraphTextEditor::Create(buffer);
  auto packet = Packet(*layout, buffer.Text(), 160);
  Require(editor && packet->Source() == buffer.Text() && packet->Lines().size() >= 2,
          "original owning paragraph source and real mixed bidi wrapping");
  const auto prefixGlyphs = std::ranges::count_if(
      packet->Glyphs(), [](const auto &glyph) { return glyph.placement.utf8_byte_cluster < 6; });
  Require(prefixGlyphs < 6, "real native office ligature collapsed multiple source scalars");
  bool interior = false;
  for (std::uint32_t byte = 1; byte < 6; ++byte)
    interior |= std::ranges::none_of(packet->Glyphs(),
                                     [byte](const auto &glyph) {
                                       return glyph.placement.utf8_byte_cluster == byte;
                                     }) &&
                std::ranges::none_of(packet->Carets(), [byte](const auto &caret) {
                  return caret.utf8_byte_offset == byte;
                });
  Require(interior, "native ligature has no invented interior caret");
  const auto hebrew = static_cast<std::uint32_t>(buffer.Text().find("אבג"));
  const auto pen = [&](std::uint32_t byte) {
    const auto glyph = std::ranges::find_if(
        packet->Glyphs(), [byte](const auto &g) { return g.placement.utf8_byte_cluster == byte; });
    Require(glyph != packet->Glyphs().end(), "native Hebrew source cluster exists");
    return glyph->pen_x;
  };
  Require(pen(hebrew) > pen(hebrew + 4),
          "actual native Hebrew visual order reverses logical source order");
  std::size_t hits = 0;
  for (const auto &stop : packet->Carets()) {
    const auto hit = packet->HitTest(stop.x, stop.baseline_y - 1);
    if (!hit)
      continue; // A stop outside the physical scissor is not a valid input target.
    Require(editor->PlaceCaret(*packet, stop.x, stop.baseline_y - 1) &&
                editor->Selection().focus == hit->utf8_byte_offset,
            "actual visual hit uses native byte-cluster edges across bidi/wrap/ligatures");
    ++hits;
  }
  Require(hits >= 15, "actual multiple-script visual stops were exercised");
  Require(!editor->PlaceCaret(*packet, std::numeric_limits<float>::quiet_NaN(), 8) &&
              !editor->PlaceCaret(*packet, -1, -1),
          "invalid/clipped hit has no edit authority");
  const auto snapshot = buffer.Text();
  Require(editor->SetSelection(0, 0) && editor->Insert("new "),
          "real edit invalidates old source packet");
  const auto selection = editor->Selection();
  const auto &oldStop = packet->Carets().front();
  Require(!editor->PlaceCaret(*packet, oldStop.x, oldStop.baseline_y - 1) &&
              editor->Selection() == selection,
          "source-mismatched native packet cannot retarget edited text");
  Require(editor->Undo() && buffer.Text() == snapshot,
          "undo restores exact original bytes without normalization");
  layout.reset();
  serif.clear();
  sans.clear();
  Require(packet->Source() == snapshot &&
              editor->PlaceCaret(*packet, oldStop.x, oldStop.baseline_y - 1),
          "packet source/native glyph geometry outlive fonts/layout");
  auto last = editor->Selection().focus;
  Require(editor->PlaceCaret(*packet, packet->Carets().back().x,
                             packet->Carets().back().baseline_y - 1, true) &&
              editor->Selection().anchor == last,
          "pointer extend retains logical selection anchor");
}
std::string Join(const std::vector<std::string> &tokens) {
  std::string result;
  for (const auto &token : tokens)
    result += token;
  return result;
}
std::uint32_t Offset(const std::vector<std::string> &tokens, std::size_t count) {
  std::uint32_t n = 0;
  for (std::size_t i = 0; i < count; ++i)
    n += static_cast<std::uint32_t>(tokens[i].size());
  return n;
}
void IndependentReplay() {
  const std::array<std::string, 5> alphabet{"a", "é", "中", "👍🏽", "é"};
  std::vector<std::string> tokens;
  TextEditBuffer buffer;
  auto editor = ParagraphTextEditor::Create(buffer, 8);
  Require(editor != nullptr, "replay editor");
  std::uint64_t random = 0x123456789ULL;
  const auto next = [&random]() {
    random = random * 6364136223846793005ULL + 1442695040888963407ULL;
    return random;
  };
  for (unsigned step = 0; step < 512; ++step) {
    const auto first = static_cast<std::size_t>(next() % (tokens.size() + 1));
    const auto last = static_cast<std::size_t>(next() % (tokens.size() + 1));
    Require(editor->SetSelection(Offset(tokens, first), Offset(tokens, last)),
            "independent token-boundary selection");
    auto begin = std::min(first, last), end = std::max(first, last);
    const auto op = next() % 3;
    if (op == 0) {
      const auto &token = alphabet[next() % alphabet.size()];
      Require(editor->Insert(token), "independent insertion");
      tokens.erase(tokens.begin() + static_cast<std::ptrdiff_t>(begin),
                   tokens.begin() + static_cast<std::ptrdiff_t>(end));
      tokens.insert(tokens.begin() + static_cast<std::ptrdiff_t>(begin), token);
      ++begin;
    } else {
      if (begin == end && op == 1 && begin)
        --begin;
      if (begin == end && op == 2 && end < tokens.size())
        ++end;
      Require(op == 1 ? editor->Backspace() : editor->DeleteForward(),
              "independent range/grapheme deletion");
      tokens.erase(tokens.begin() + static_cast<std::ptrdiff_t>(begin),
                   tokens.begin() + static_cast<std::ptrdiff_t>(end));
    }
    Require(buffer.Text() == Join(tokens) &&
                editor->Selection() ==
                    ParagraphSelection{Offset(tokens, begin), Offset(tokens, begin)} &&
                editor->Current() && buffer.UndoDepth() <= 8,
            "512 independent UTF8 token edit/source/caret/history oracle");
  }
}
void Limits() {
  CoreTransactions();
  TextEditBuffer buffer;
  auto editor = ParagraphTextEditor::Create(buffer, 3);
  Require(editor && !ParagraphTextEditor::Create(buffer, 0) &&
              !ParagraphTextEditor::Create(buffer, 65),
          "exact history option bounds");
  buffer.Set(std::string(1024, 'a'));
  Require(editor->Refresh() && !editor->Insert("b") && buffer.Text().size() == 1024 &&
              buffer.UndoDepth() == 0,
          "exact1024 scalar bound and one-past transactional refusal");
  Require(editor->SetSelection(0, 1024) && editor->BeginComposition() &&
              editor->UpdateComposition(std::string(1024, 'b')) &&
              !editor->UpdateComposition(std::string(1025, 'c')) &&
              buffer.Composition() == std::string(1024, 'b') && editor->CommitComposition() &&
              buffer.Text() == std::string(1024, 'b'),
          "composition checks prospective replacement instead of adding selected bytes");
  std::string maximum;
  for (unsigned i = 0; i < 1024; ++i)
    maximum += "\xf4\x8f\xbf\xbf";
  buffer.Set(maximum);
  Require(editor->Refresh() && buffer.Text().size() == 4096 && !editor->Insert("x") &&
              buffer.Text() == maximum,
          "actual4096 UTF8 byte/1024 scalar limit and refusal");
  buffer.Set("safe");
  Require(editor->Refresh(), "refusal source");
  const std::array<std::string, 8> rejected{std::string("\xc0\xaf", 2),
                                            std::string("\xed\xa0\x80", 3),
                                            std::string("\xf4\x90\x80\x80", 4),
                                            std::string("\xe2\x82", 2),
                                            "\t",
                                            "\r",
                                            "\x7f",
                                            "\xe2\x80\xae"};
  for (const auto &value : rejected) {
    const auto selection = editor->Selection();
    Require(!editor->Insert(value) && buffer.Text() == "safe" && editor->Selection() == selection &&
                buffer.UndoDepth() == 0,
            "malformed UTF8/control/bidi input preserves all edit state");
  }
  buffer.Set("\t");
  Require(!editor->Current() && !editor->Refresh() && !editor->Insert("x"),
          "unsupported host text cannot be silently adopted");
  buffer.Set("safe");
  Require(editor->Refresh() && buffer.BeginComposition(0) && !editor->Current() &&
              !editor->Refresh() && !ParagraphTextEditor::Create(buffer),
          "foreign active composition cannot be stolen");
  Require(buffer.CancelComposition() && editor->Refresh(), "explicit host recovery");
  for (unsigned i = 0; i < 10; ++i)
    Require(editor->Insert("x"), "bounded undo edits");
  Require(buffer.UndoDepth() == 3, "history cap retains exactly last three edits");
  for (unsigned i = 0; i < 3; ++i)
    Require(editor->Undo(), "bounded undo available");
  Require(!editor->Undo(), "bounded undo exhausted");
  TextEditBuffer fullHistory;
  auto maximumHistory = ParagraphTextEditor::Create(fullHistory, 64);
  Require(maximumHistory != nullptr, "exact64 history admission");
  for (unsigned i = 0; i < 70; ++i)
    Require(maximumHistory->Insert("x"), "full retained history mutation");
  Require(fullHistory.UndoDepth() == 64, "exact64 history cap exercised");
  for (unsigned i = 0; i < 64; ++i)
    Require(maximumHistory->Undo(), "all64 retained undo records available");
  Require(!maximumHistory->Undo() && fullHistory.Text() == std::string(6, 'x'),
          "trimmed history remains unreachable");
  TextEditBuffer teardown;
  teardown.Set("abc");
  auto owner = ParagraphTextEditor::Create(teardown);
  Require(owner && owner->BeginComposition() && owner->UpdateComposition("pending"),
          "own preedit teardown setup");
  owner.reset();
  Require(!teardown.Composing() && teardown.Text() == "abc" && teardown.UndoDepth() == 0,
          "destruction cancels only this unchanged pending composition");
  owner = ParagraphTextEditor::Create(teardown);
  Require(owner && owner->BeginComposition() && teardown.UpdateComposition("foreign"),
          "foreign preedit teardown setup");
  owner.reset();
  Require(teardown.Composing() && teardown.Composition() == "foreign" &&
              teardown.CancelComposition(),
          "destruction preserves host-replaced preedit");
  buffer.Set(std::string(1025, 'x'));
  Require(buffer.ReplaceRange(0, 1025, "ok", 4), "host history with outside-profile source");
  auto old = ParagraphTextEditor::Create(buffer);
  Require(old && !old->Undo() && buffer.Text() == "ok" && buffer.UndoDepth() == 1,
          "unsupported undo target refuses without consuming core history");
  std::cout << "PARAGRAPH_EDIT_LIMITS bytes4096=1 scalars1024=1 history64=1 utf8=1 controls=1 "
               "prospective_ime=1 foreign=1 transactional=1\n";
}
} // namespace
int main(int argc, char **argv) {
  try {
    if (argc == 2 && std::string_view(argv[1]) == "limits")
      Limits();
    else {
      Require(argc == 3, "two actual native font paths required");
      CoreTransactions();
      GraphemesAndIme();
      NativePackets(argv[1], argv[2]);
      IndependentReplay();
      std::cout << "PARAGRAPH_EDIT native_packets=1 bidi_ligature=1 graphemes=1 selection=1 "
                   "logical_movement=1 ime_range=1 cancel=1 undo=1 stale_source=1 ownership=1 "
                   "replay512=1\n";
    }
    return 0;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
