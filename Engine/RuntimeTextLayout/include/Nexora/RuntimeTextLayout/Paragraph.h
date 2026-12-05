#pragma once
#include "Nexora/RuntimeText/Text.h"
#if defined(NEXORA_RUNTIME_TEXT_LAYOUT_STATIC)
#define NEXORA_RUNTIME_TEXT_LAYOUT_API
#elif defined(_WIN32)
#if defined(NEXORA_RUNTIME_TEXT_LAYOUT_EXPORTS)
#define NEXORA_RUNTIME_TEXT_LAYOUT_API __declspec(dllexport)
#else
#define NEXORA_RUNTIME_TEXT_LAYOUT_API __declspec(dllimport)
#endif
#else
#define NEXORA_RUNTIME_TEXT_LAYOUT_API __attribute__((visibility("default")))
#endif
namespace nexora::runtime::text::layout {
[[nodiscard]] NEXORA_RUNTIME_TEXT_LAYOUT_API std::array<std::uint8_t, 4>
LayoutLibraryVersion() noexcept;
enum class ParagraphDirection : std::uint8_t { Automatic, LeftToRight, RightToLeft };
enum class CaretAffinity : std::uint8_t { Upstream, Downstream };
enum class Alignment : std::uint8_t { Start, End, Left, Right, Center };
struct FontSource final {
  std::span<const std::byte> bytes;
  std::uint32_t face_index{};
};
struct ParagraphOptions final {
  std::uint32_t pixel_height{24};
  float maximum_width{640}, line_height{32}, origin_x{}, origin_y{};
  ParagraphDirection direction{ParagraphDirection::Automatic};
  Alignment alignment{Alignment::Start};
  std::string language{"und"};
  TextClip clip{0, 0, 1920, 1080};
  std::uint32_t color{0xffffffffU};
  // Host reserves [texture_id_base, texture_id_base+maximum_runs) for this immutable packet.
  std::uint64_t texture_id_base{};
  std::uint32_t maximum_lines{64}, maximum_runs{128};
  std::size_t maximum_atlas_bytes{16U * 1024U * 1024U}, maximum_shape_work{1048576};
};
struct ParagraphLine final {
  std::uint32_t utf8_begin{}, utf8_end{};
  float x{}, y{}, advance{};
  bool right_to_left{}, hard_break{};
};
struct ParagraphGlyph final {
  GlyphPlacement placement; // Original paragraph UTF8 byte cluster, not run-relative.
  std::uint32_t font{}, line{};
  float pen_x{}, baseline_y{};
};
struct ParagraphCluster final {
  std::uint32_t utf8_begin{}, utf8_end{}, line{};
  float leading_x{}, trailing_x{}; // Logical source edges; may run right-to-left.
};
struct CaretStop final {
  std::uint32_t utf8_byte_offset{}, line{};
  float x{}, baseline_y{};
  friend bool operator==(const CaretStop &, const CaretStop &) = default;
};
class NEXORA_RUNTIME_TEXT_LAYOUT_API ParagraphPacket final {
public:
  ParagraphPacket(const ParagraphPacket &) = delete;
  ParagraphPacket &operator=(const ParagraphPacket &) = delete;
  [[nodiscard]] Nexora::Presentation::UiDrawData View() const noexcept;
  [[nodiscard]] std::span<const ParagraphLine> Lines() const noexcept { return lines_; }
  [[nodiscard]] std::span<const ParagraphGlyph> Glyphs() const noexcept { return glyphs_; }
  [[nodiscard]] std::span<const ParagraphCluster> Clusters() const noexcept { return clusters_; }
  [[nodiscard]] std::span<const CaretStop> Carets() const noexcept { return carets_; }
  [[nodiscard]] std::optional<CaretStop> HitTest(float x, float y) const noexcept;
  [[nodiscard]] std::optional<CaretStop>
  ResolveCaret(std::uint32_t byte,
               CaretAffinity affinity = CaretAffinity::Downstream) const noexcept;
  [[nodiscard]] std::string_view Source() const noexcept { return source_; }
  [[nodiscard]] float Width() const noexcept { return width_; }
  [[nodiscard]] float Height() const noexcept { return height_; }

private:
  ParagraphPacket() = default;
  std::vector<std::unique_ptr<TextPacket>> packets_;
  std::vector<Nexora::Presentation::UiVertex> vertices_;
  std::vector<std::uint32_t> indices_;
  std::vector<Nexora::Presentation::UiDrawCommand> commands_;
  std::vector<Nexora::Presentation::UiTextureUpload> uploads_;
  std::vector<ParagraphLine> lines_;
  std::vector<ParagraphGlyph> glyphs_;
  std::vector<CaretStop> carets_;
  std::vector<ParagraphCluster> clusters_;
  std::string source_;
  TextClip clip_;
  float x_{}, y_{}, width_{}, height_{}, line_height_{};
  friend class ParagraphLayout;
  friend struct LayoutBuilder;
};
struct ParagraphResult final {
  TextError error{TextError::None};
  std::unique_ptr<ParagraphPacket> packet{};
};
// Owns an explicit font fallback set; synchronous, single-caller, no system-font/file lookup.
class NEXORA_RUNTIME_TEXT_LAYOUT_API ParagraphLayout final {
public:
  ~ParagraphLayout();
  ParagraphLayout(const ParagraphLayout &) = delete;
  ParagraphLayout &operator=(const ParagraphLayout &) = delete;
  [[nodiscard]] static std::unique_ptr<ParagraphLayout> Create(std::span<const FontSource> fonts);
  [[nodiscard]] ParagraphResult Build(std::string_view utf8, const ParagraphOptions &options);
  // Reuses RuntimeText's localized element/bounds/ancestor clip resolver. Options use logical
  // pixel/line height; width/origin/clip are derived from the document in physical pixels.
  [[nodiscard]] ParagraphResult BuildElement(const UIDocument &document, UIElementId element,
                                             const ParagraphOptions &options,
                                             float pixels_per_unit = 1);
  [[nodiscard]] std::size_t FontCount() const noexcept;

private:
  struct Implementation;
  explicit ParagraphLayout(std::unique_ptr<Implementation>);
  std::unique_ptr<Implementation> implementation_;
};
} // namespace nexora::runtime::text::layout
