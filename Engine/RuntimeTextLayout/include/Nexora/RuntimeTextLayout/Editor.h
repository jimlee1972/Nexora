#pragma once
#include "Nexora/Runtime/InputUi.h"
#include "Nexora/RuntimeTextLayout/Paragraph.h"
namespace nexora::runtime::text::layout {
struct ParagraphSelection final {
  std::uint32_t anchor{}, focus{}; // Original committed UTF8 byte boundaries, logical order.
  friend bool operator==(const ParagraphSelection &, const ParagraphSelection &) = default;
};
enum class VisualCaretMove : std::uint8_t { Left, Right, Up, Down, LineLeft, LineRight };
struct ParagraphEditSnapshot final {
  std::string text; // Owning projected display text; committed text stays in the Runtime buffer.
  ParagraphSelection selection;
  std::optional<ParagraphSelection> preedit{}; // Display byte range replacing the old selection.
  std::optional<CaretStop> preferred_caret{};  // Native committed geometry; absent in preedit.
};
// Borrows one host-owned TextEditBuffer; host must outlive the bridge and serialize all access.
// Grapheme policy/selection only: no input events, font/surface ownership or automatic redraw.
class NEXORA_RUNTIME_TEXT_LAYOUT_API ParagraphTextEditor final {
public:
  ~ParagraphTextEditor();
  ParagraphTextEditor(const ParagraphTextEditor &) = delete;
  ParagraphTextEditor &operator=(const ParagraphTextEditor &) = delete;
  [[nodiscard]] static std::unique_ptr<ParagraphTextEditor> Create(TextEditBuffer &buffer,
                                                                   std::size_t maximum_undo = 32);
  [[nodiscard]] bool Current() const noexcept;
  [[nodiscard]] std::optional<ParagraphEditSnapshot> Snapshot() const;
  // Explicitly adopt valid committed host text; requires no active composition, collapses at end.
  bool Refresh();
  [[nodiscard]] ParagraphSelection Selection() const noexcept { return selection_; }
  bool SetSelection(std::uint32_t anchor, std::uint32_t focus);
  bool PlaceCaret(const ParagraphPacket &packet, float x, float y, bool extend = false);
  // direction is-1 or+1 in logical grapheme order, not visual bidi keyboard policy.
  static constexpr std::size_t MaximumVisualStops = 8192;
  bool MoveVisual(const ParagraphPacket &packet, VisualCaretMove move, bool extend = false);
  bool MoveLogical(int direction, bool extend = false);
  bool Insert(std::string utf8);
  bool Backspace();
  bool DeleteForward();
  bool BeginComposition();
  bool UpdateComposition(std::string utf8);
  bool CommitComposition();
  bool CancelComposition();
  bool Undo();

private:
  explicit ParagraphTextEditor(TextEditBuffer &buffer, std::size_t maximum_undo)
      : buffer_(buffer), maximum_undo_(maximum_undo) {}
  bool Replace(std::uint32_t begin, std::uint32_t end, std::string utf8);
  void Accept(std::string text, std::vector<std::uint32_t> boundaries,
              std::vector<std::uint32_t> scalars, std::uint32_t caret) noexcept;
  void ClearVisual() noexcept;
  std::vector<CaretStop> visual_stops_;
  std::optional<CaretStop> visual_focus_, visual_anchor_;
  std::optional<float> visual_goal_x_;
  TextEditBuffer &buffer_;
  std::size_t maximum_undo_{};
  std::string source_, composition_;
  std::vector<std::uint32_t> boundaries_, scalars_;
  ParagraphSelection selection_;
  bool composing_{};
};
} // namespace nexora::runtime::text::layout
