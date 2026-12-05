#pragma once
#include "Nexora/RuntimeTextLayout/Editor.h"
namespace nexora::runtime::text::layout {
enum class EditDecorationKind : std::uint8_t { Selection, Composition, Caret };
enum class EditPresentationError : std::uint8_t {
  None,
  InvalidStyle,
  StaleEditor,
  Paragraph,
  Capacity
};
struct EditPresentationStyle final {
  // Host-admitted immutable white1x1 RGBA ID, outside the complete paragraph texture range.
  std::uint64_t solid_texture_id{};
  std::uint32_t selection_color{0x604080ffU}, composition_color{0xffffffffU},
      caret_color{0xffffffffU};
  float caret_width{1}, underline_thickness{1};
  std::size_t maximum_rectangles{4096};
  CaretAffinity affinity{CaretAffinity::Downstream};
  bool show_selection{true}, show_composition{true}, show_caret{true};
  bool use_editor_caret{true}; // Retain an exact native clicked/navigated stop when still present.
};
struct EditDecorationRect final {
  EditDecorationKind kind{};
  std::uint32_t line{};
  float x{}, y{}, width{}, height{};
};
class NEXORA_RUNTIME_TEXT_LAYOUT_API ParagraphEditPacket final {
public:
  ParagraphEditPacket(const ParagraphEditPacket &) = delete;
  ParagraphEditPacket &operator=(const ParagraphEditPacket &) = delete;
  [[nodiscard]] Nexora::Presentation::UiDrawData View() const noexcept;
  [[nodiscard]] const ParagraphPacket &Paragraph() const noexcept { return *paragraph_; }
  [[nodiscard]] const ParagraphEditSnapshot &Snapshot() const noexcept { return snapshot_; }
  [[nodiscard]] std::span<const EditDecorationRect> Decorations() const noexcept {
    return rectangles_;
  }
  [[nodiscard]] std::optional<CaretStop> ResolvedCaret() const noexcept { return caret_; }

private:
  ParagraphEditPacket() = default;
  std::unique_ptr<ParagraphPacket> paragraph_;
  ParagraphEditSnapshot snapshot_;
  std::optional<CaretStop> caret_;
  std::array<std::byte, 4> solid_{std::byte{255}, std::byte{255}, std::byte{255}, std::byte{255}};
  std::vector<EditDecorationRect> rectangles_;
  std::vector<Nexora::Presentation::UiVertex> vertices_;
  std::vector<std::uint32_t> indices_;
  std::vector<Nexora::Presentation::UiDrawCommand> commands_;
  std::vector<Nexora::Presentation::UiTextureUpload> uploads_;
  friend struct EditViewBuilder;
};
struct EditPresentationResult final {
  EditPresentationError error{EditPresentationError::None};
  TextError text_error{TextError::None};
  std::unique_ptr<ParagraphEditPacket> packet{};
};
// Synchronous immutable CPU packet. Does not edit/commit text, allocate native images or submit UI.
[[nodiscard]] NEXORA_RUNTIME_TEXT_LAYOUT_API EditPresentationResult
BuildEditPresentation(ParagraphLayout &layout, const ParagraphTextEditor &editor,
                      const ParagraphOptions &options, const EditPresentationStyle &style);
} // namespace nexora::runtime::text::layout
