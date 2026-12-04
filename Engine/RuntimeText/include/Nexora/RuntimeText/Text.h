#pragma once

#include "Nexora/Presentation/Surface.h"
#include "Nexora/Runtime/InputUi.h"

#include <string_view>

#if defined(NEXORA_RUNTIME_TEXT_STATIC)
#define NEXORA_RUNTIME_TEXT_API
#elif defined(_WIN32)
#if defined(NEXORA_RUNTIME_TEXT_EXPORTS)
#define NEXORA_RUNTIME_TEXT_API __declspec(dllexport)
#else
#define NEXORA_RUNTIME_TEXT_API __declspec(dllimport)
#endif
#else
#define NEXORA_RUNTIME_TEXT_API __attribute__((visibility("default")))
#endif

namespace nexora::runtime::text {
inline constexpr std::size_t MaximumFontBytes = 16 * 1024 * 1024;
inline constexpr std::size_t MaximumTextBytes = 4096;
inline constexpr std::size_t MaximumGlyphs = 2048;
enum class Direction : std::uint8_t { LeftToRight, RightToLeft };
enum class TextError : std::uint8_t {
  None,
  InvalidOptions,
  InvalidUtf8,
  MissingGlyph,
  Shape,
  Raster,
  Capacity
};
struct TextClip final {
  std::uint32_t x{}, y{}, width{}, height{};
};
struct RunOptions final {
  std::uint32_t pixel_height{24};
  Direction direction{Direction::LeftToRight};
  std::string script{"Latn"};
  std::string language{"en"};
  float baseline_x{}, baseline_y{24};
  TextClip clip{0, 0, 1920, 1080};
  std::uint32_t color{0xFFFFFFFFU};
  std::uint64_t texture_id{};
};
struct GlyphPlacement final {
  std::uint32_t glyph_id{}, utf8_byte_cluster{};
  float offset_x{}, offset_y{}, advance_x{}, advance_y{};
};
struct RunShapeResult final {
  TextError error{TextError::None};
  std::vector<GlyphPlacement> glyphs{};
  float advance_x{};
};
// Noncopyable/nonmovable owning packet. View borrows this object through synchronous RenderUi.
// Immutable texture IDs must be fresh for changed pixels and retired by the surface owner.
class NEXORA_RUNTIME_TEXT_API TextPacket final {
public:
  TextPacket(const TextPacket &) = delete;
  TextPacket &operator=(const TextPacket &) = delete;
  [[nodiscard]] Nexora::Presentation::UiDrawData View() const noexcept;
  [[nodiscard]] std::span<const GlyphPlacement> Glyphs() const noexcept { return glyphs_; }
  [[nodiscard]] std::span<const std::byte> AtlasPixels() const noexcept { return pixels_; }
  [[nodiscard]] std::uint32_t AtlasWidth() const noexcept { return width_; }
  [[nodiscard]] std::uint32_t AtlasHeight() const noexcept { return height_; }
  [[nodiscard]] float AdvanceX() const noexcept { return advance_x_; }

private:
  TextPacket() = default;
  std::vector<GlyphPlacement> glyphs_;
  std::vector<Nexora::Presentation::UiVertex> vertices_;
  std::vector<std::uint32_t> indices_;
  std::vector<Nexora::Presentation::UiDrawCommand> commands_;
  std::vector<std::byte> pixels_;
  std::array<Nexora::Presentation::UiTextureUpload, 1> upload_{};
  std::uint32_t width_{}, height_{};
  float advance_x_{};
  friend class Font;
};
struct BuildResult final {
  TextError error{TextError::None};
  std::unique_ptr<TextPacket> packet;
};
struct ElementOptions final {
  RunOptions run;
  float pixels_per_unit{1};
};
struct ResolvedTextElement final {
  TextError error{TextError::None};
  std::optional<RunOptions> run{}; // absent with None means disabled or completely clipped
  float width{};
};
[[nodiscard]] NEXORA_RUNTIME_TEXT_API ResolvedTextElement
ResolveTextElement(const UIDocument &document, UIElementId element, const ElementOptions &options);
// Owns font bytes, FreeType library/face and HarfBuzz font. Caller-thread-only, no shared caches.
class NEXORA_RUNTIME_TEXT_API Font final {
public:
  ~Font();
  Font(const Font &) = delete;
  Font &operator=(const Font &) = delete;
  [[nodiscard]] static std::unique_ptr<Font> Create(std::span<const std::byte> bytes,
                                                    std::uint32_t face_index = 0);
  // Owned native glyph/advance measurement; same shaping path as Build, without raster/atlas work.
  [[nodiscard]] RunShapeResult Shape(std::string_view utf8, const RunOptions &options);
  [[nodiscard]] bool HasGlyph(std::uint32_t scalar) const noexcept;
  [[nodiscard]] BuildResult Build(std::string_view utf8, const RunOptions &options);
  // Consumes already-laid-out/localized element.text. Intersects ancestor and viewport clips;
  // derives physical origin/clip/size using pixels_per_unit. Does not mutate the document.
  [[nodiscard]] BuildResult BuildElement(const UIDocument &document, UIElementId element,
                                         const ElementOptions &options);

private:
  struct Impl;
  explicit Font(std::unique_ptr<Impl> impl);
  std::unique_ptr<Impl> impl_;
};
} // namespace nexora::runtime::text
