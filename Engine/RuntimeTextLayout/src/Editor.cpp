#include "Nexora/RuntimeTextLayout/Editor.h"
#include <algorithm>
#include <iterator>
#include <type_traits>
#include <unicode/ubrk.h>
#include <unicode/uchar.h>
#include <unicode/ustring.h>
#include <unicode/utf16.h>
namespace nexora::runtime::text::layout {
namespace {
bool Analyze(std::string_view source, std::vector<std::uint32_t> &boundaries,
             std::vector<std::uint32_t> &scalars) {
  if (source.size() > MaximumTextBytes)
    return false;
  std::vector<UChar> text(MaximumTextBytes + 1);
  UErrorCode status = U_ZERO_ERROR;
  std::int32_t length{};
  u_strFromUTF8(text.data(), static_cast<std::int32_t>(text.size()), &length,
                source.empty() ? "" : source.data(), static_cast<std::int32_t>(source.size()),
                &status);
  if (U_FAILURE(status))
    return false;
  text.resize(static_cast<std::size_t>(length));
  std::vector<std::uint32_t> bytes(text.size() + 1, UINT32_MAX);
  std::uint32_t byte = 0;
  bytes[0] = 0;
  scalars.push_back(0);
  for (std::int32_t at = 0; at < length;) {
    UChar32 cp;
    U16_NEXT(text.data(), at, length, cp);
    if (scalars.size() > 1024 || (cp < 32 && cp != 10) || (cp >= 127 && cp <= 159) ||
        cp == 0x2028 || cp == 0x2029 || u_hasBinaryProperty(cp, UCHAR_BIDI_CONTROL))
      return false;
    byte += cp <= 0x7f ? 1 : cp <= 0x7ff ? 2 : cp <= 0xffff ? 3 : 4;
    bytes[at] = byte;
    scalars.push_back(byte);
  }
  using Breaks = std::unique_ptr<UBreakIterator, decltype(&ubrk_close)>;
  Breaks breaks(ubrk_open(UBRK_CHARACTER, "root", text.data(), length, &status), &ubrk_close);
  if (U_FAILURE(status) || !breaks)
    return false;
  for (auto at = ubrk_first(breaks.get()); at != UBRK_DONE; at = ubrk_next(breaks.get())) {
    if (bytes[at] == UINT32_MAX)
      return false;
    boundaries.push_back(bytes[at]);
  }
  return !boundaries.empty() && boundaries.front() == 0 && boundaries.back() == source.size();
}
bool Boundary(std::span<const std::uint32_t> values, std::uint32_t byte) {
  return std::ranges::binary_search(values, byte);
}
std::size_t Codepoint(std::span<const std::uint32_t> scalars, std::uint32_t byte) {
  return std::size_t(std::ranges::lower_bound(scalars, byte) - scalars.begin());
}
static_assert(std::is_nothrow_move_assignable_v<TextEditBuffer>);
} // namespace
ParagraphTextEditor::~ParagraphTextEditor() {
  if (composing_ && Current())
    buffer_.CancelComposition();
}
std::unique_ptr<ParagraphTextEditor> ParagraphTextEditor::Create(TextEditBuffer &buffer,
                                                                 std::size_t maximum_undo) {
  if (!maximum_undo || maximum_undo > 64)
    return {};
  auto result = std::unique_ptr<ParagraphTextEditor>(new ParagraphTextEditor(buffer, maximum_undo));
  if (!result->Refresh())
    return {};
  return result;
}
bool ParagraphTextEditor::Current() const noexcept {
  if (buffer_.Text() != source_ || buffer_.Composing() != composing_)
    return false;
  if (!composing_)
    return true;
  const auto [begin, end] = std::minmax(selection_.anchor, selection_.focus);
  return buffer_.Composition() == composition_ &&
         buffer_.CompositionByteRange() == std::pair<std::size_t, std::size_t>{begin, end};
}
std::optional<ParagraphEditSnapshot> ParagraphTextEditor::Snapshot() const {
  if (!Current())
    return std::nullopt;
  ParagraphEditSnapshot result{source_, selection_, std::nullopt};
  if (composing_) {
    const auto [begin, end] = std::minmax(selection_.anchor, selection_.focus);
    result.text.replace(begin, end - begin, composition_);
    const auto finish = begin + static_cast<std::uint32_t>(composition_.size());
    result.preedit = ParagraphSelection{begin, finish};
    result.selection = {finish, finish};
  }
  return result;
}
void ParagraphTextEditor::Accept(std::string text, std::vector<std::uint32_t> boundaries,
                                 std::vector<std::uint32_t> scalars, std::uint32_t caret) noexcept {
  const auto snapped = std::ranges::lower_bound(boundaries, caret);
  const auto position = snapped == boundaries.end() ? boundaries.back() : *snapped;
  source_ = std::move(text);
  boundaries_ = std::move(boundaries);
  scalars_ = std::move(scalars);
  selection_ = {position, position};
  composition_.clear();
  composing_ = false;
}
bool ParagraphTextEditor::Refresh() {
  if (buffer_.Composing())
    return false;
  auto source = buffer_.Text();
  std::vector<std::uint32_t> boundaries, scalars;
  if (!Analyze(source, boundaries, scalars))
    return false;
  const auto end = static_cast<std::uint32_t>(source.size());
  Accept(std::move(source), std::move(boundaries), std::move(scalars), end);
  return true;
}
bool ParagraphTextEditor::SetSelection(std::uint32_t anchor, std::uint32_t focus) {
  if (!Current() || composing_ || !Boundary(boundaries_, anchor) || !Boundary(boundaries_, focus))
    return false;
  selection_ = {anchor, focus};
  return true;
}
bool ParagraphTextEditor::PlaceCaret(const ParagraphPacket &packet, float x, float y, bool extend) {
  if (!Current() || composing_ || packet.Source() != source_)
    return false;
  const auto stop = packet.HitTest(x, y);
  if (!stop || !Boundary(boundaries_, stop->utf8_byte_offset))
    return false;
  return SetSelection(extend ? selection_.anchor : stop->utf8_byte_offset, stop->utf8_byte_offset);
}
bool ParagraphTextEditor::MoveLogical(int direction, bool extend) {
  if (!Current() || composing_ || (direction != -1 && direction != 1))
    return false;
  auto focus = selection_.focus;
  if (!extend && selection_.anchor != focus)
    focus = direction < 0 ? std::min(selection_.anchor, focus) : std::max(selection_.anchor, focus);
  else {
    const auto found = std::ranges::lower_bound(boundaries_, focus);
    if (direction < 0 && found != boundaries_.begin())
      focus = *std::prev(found);
    if (direction > 0 && std::next(found) != boundaries_.end())
      focus = *std::next(found);
  }
  return SetSelection(extend ? selection_.anchor : focus, focus);
}
bool ParagraphTextEditor::Replace(std::uint32_t begin, std::uint32_t end, std::string utf8) {
  if (!Current() || composing_ || !Boundary(boundaries_, begin) || !Boundary(boundaries_, end) ||
      begin > end || utf8.size() > MaximumTextBytes)
    return false;
  auto source = source_;
  source.replace(begin, end - begin, utf8);
  std::vector<std::uint32_t> boundaries, scalars;
  if (!Analyze(source, boundaries, scalars))
    return false;
  auto candidate = buffer_;
  if (!candidate.ReplaceRange(Codepoint(scalars_, begin), Codepoint(scalars_, end), utf8,
                              maximum_undo_))
    return false;
  const auto caret = begin + static_cast<std::uint32_t>(utf8.size());
  buffer_ = std::move(candidate);
  Accept(std::move(source), std::move(boundaries), std::move(scalars), caret);
  return true;
}
bool ParagraphTextEditor::Insert(std::string utf8) {
  const auto [begin, end] = std::minmax(selection_.anchor, selection_.focus);
  return Replace(begin, end, std::move(utf8));
}
bool ParagraphTextEditor::Backspace() {
  if (!Current() || composing_)
    return false;
  auto begin = std::min(selection_.anchor, selection_.focus);
  auto end = std::max(selection_.anchor, selection_.focus);
  if (begin == end && begin) {
    const auto found = std::ranges::lower_bound(boundaries_, begin);
    begin = *std::prev(found);
  }
  return Replace(begin, end, {});
}
bool ParagraphTextEditor::DeleteForward() {
  if (!Current() || composing_)
    return false;
  auto begin = std::min(selection_.anchor, selection_.focus);
  auto end = std::max(selection_.anchor, selection_.focus);
  if (begin == end && end < source_.size()) {
    const auto found = std::ranges::lower_bound(boundaries_, end);
    end = *std::next(found);
  }
  return Replace(begin, end, {});
}
bool ParagraphTextEditor::BeginComposition() {
  if (!Current() || composing_)
    return false;
  const auto [begin, end] = std::minmax(selection_.anchor, selection_.focus);
  auto candidate = buffer_;
  if (!candidate.BeginCompositionRange(Codepoint(scalars_, begin), Codepoint(scalars_, end),
                                       maximum_undo_))
    return false;
  buffer_ = std::move(candidate);
  composition_.clear();
  composing_ = true;
  return true;
}
bool ParagraphTextEditor::UpdateComposition(std::string utf8) {
  if (!Current() || !composing_ || utf8.size() > MaximumTextBytes)
    return false;
  const auto [begin, end] = std::minmax(selection_.anchor, selection_.focus);
  auto prospective = source_;
  prospective.replace(begin, end - begin, utf8);
  std::vector<std::uint32_t> boundaries, scalars;
  if (!Analyze(prospective, boundaries, scalars))
    return false;
  auto candidate = buffer_;
  if (!candidate.UpdateComposition(utf8))
    return false;
  buffer_ = std::move(candidate);
  composition_ = std::move(utf8);
  return true;
}
bool ParagraphTextEditor::CommitComposition() {
  if (!Current() || !composing_)
    return false;
  const auto [begin, end] = std::minmax(selection_.anchor, selection_.focus);
  auto source = source_;
  source.replace(begin, end - begin, composition_);
  std::vector<std::uint32_t> boundaries, scalars;
  if (!Analyze(source, boundaries, scalars))
    return false;
  const auto caret = begin + static_cast<std::uint32_t>(composition_.size());
  auto candidate = buffer_;
  if (!candidate.CommitComposition())
    return false;
  buffer_ = std::move(candidate);
  Accept(std::move(source), std::move(boundaries), std::move(scalars), caret);
  return true;
}
bool ParagraphTextEditor::CancelComposition() {
  if (!Current() || !composing_ || !buffer_.CancelComposition())
    return false;
  composition_.clear();
  composing_ = false;
  return true;
}
bool ParagraphTextEditor::Undo() {
  if (!Current() || composing_)
    return false;
  auto candidate = buffer_;
  if (!candidate.Undo())
    return false;
  auto source = candidate.Text();
  std::vector<std::uint32_t> boundaries, scalars;
  if (!Analyze(source, boundaries, scalars))
    return false;
  const auto caret = std::min(selection_.focus, static_cast<std::uint32_t>(source.size()));
  buffer_ = std::move(candidate);
  Accept(std::move(source), std::move(boundaries), std::move(scalars), caret);
  return true;
}
} // namespace nexora::runtime::text::layout
