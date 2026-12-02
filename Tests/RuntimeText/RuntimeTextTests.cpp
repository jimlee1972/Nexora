#include "Nexora/RuntimeText/Text.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace nexora::runtime;
using namespace nexora::runtime::text;
namespace {
void Require(bool ok, const char *message) {
  if (!ok)
    throw std::runtime_error(message);
}
std::vector<std::byte> ReadFont(const char *path) {
  std::ifstream input(path, std::ios::binary | std::ios::ate);
  Require(static_cast<bool>(input), "configured font cannot be read");
  const auto size = input.tellg();
  Require(size > 0 && size <= static_cast<std::streamoff>(MaximumFontBytes), "font fixture size");
  std::vector<std::byte> bytes(static_cast<std::size_t>(size));
  input.seekg(0);
  Require(static_cast<bool>(input.read(reinterpret_cast<char *>(bytes.data()),
                                       static_cast<std::streamsize>(bytes.size()))),
          "font fixture read");
  return bytes;
}
RunOptions Options(std::uint64_t texture = 101) {
  RunOptions options;
  options.texture_id = texture;
  options.pixel_height = 32;
  options.baseline_x = 8;
  options.baseline_y = 48;
  options.clip = {0, 0, 320, 96};
  return options;
}
// Independent small CPU consumer of the produced indexed quad/texture packet. It samples actual
// FreeType coverage with standard source-over alpha and scissor, without invoking a GPU backend.
std::vector<unsigned> Composite(const TextPacket &packet, unsigned width, unsigned height) {
  const auto view = packet.View();
  std::vector<unsigned> alpha(static_cast<std::size_t>(width) * height);
  Require(view.indices32Bit && view.indices.size() % 4 == 0, "32-bit indexed packet");
  for (const auto &command : view.commands) {
    Require(command.indexOffset == 0 && command.vertexOffset == 0 &&
                command.elementCount == view.indices.size() / 4,
            "draw command covers produced indices");
    Require(view.textureUploads.size() == 1 &&
                command.textureId == view.textureUploads[0].textureId,
            "command texture generation");
    const auto &texture = view.textureUploads[0];
    Require(texture.immutable && !texture.nearest && texture.rowPitch == texture.width * 4 &&
                texture.pixels.size() ==
                    static_cast<std::size_t>(texture.rowPitch) * texture.height,
            "owning linear RGBA texture contract");
    for (std::size_t base = 0; base < view.vertices.size(); base += 4) {
      Require(base + 3 < view.vertices.size(), "quad vertex count");
      const auto &a = view.vertices[base], &b = view.vertices[base + 2];
      const auto left = (std::max)(0, static_cast<int>(std::floor(a.position[0])));
      const auto top = (std::max)(0, static_cast<int>(std::floor(a.position[1])));
      const auto right =
          (std::min)(static_cast<int>(width), static_cast<int>(std::ceil(b.position[0])));
      const auto bottom =
          (std::min)(static_cast<int>(height), static_cast<int>(std::ceil(b.position[1])));
      for (int y = top; y < bottom; ++y)
        for (int x = left; x < right; ++x) {
          if (x < command.clipX || y < command.clipY ||
              static_cast<std::uint32_t>(x - command.clipX) >= command.clipWidth ||
              static_cast<std::uint32_t>(y - command.clipY) >= command.clipHeight)
            continue;
          const auto fx =
              (static_cast<float>(x) + 0.5F - a.position[0]) / (b.position[0] - a.position[0]);
          const auto fy =
              (static_cast<float>(y) + 0.5F - a.position[1]) / (b.position[1] - a.position[1]);
          if (fx < 0 || fx >= 1 || fy < 0 || fy >= 1)
            continue;
          const auto u = static_cast<std::uint32_t>((a.uv[0] + fx * (b.uv[0] - a.uv[0])) *
                                                    static_cast<float>(texture.width));
          const auto v = static_cast<std::uint32_t>((a.uv[1] + fy * (b.uv[1] - a.uv[1])) *
                                                    static_cast<float>(texture.height));
          Require(u < texture.width && v < texture.height, "atlas sampling in range");
          const auto coverage = std::to_integer<unsigned>(
              texture.pixels[static_cast<std::size_t>(v) * texture.rowPitch + u * 4 + 3]);
          const auto source_alpha = coverage * (a.color >> 24U) / 255;
          auto &destination = alpha[static_cast<std::size_t>(y) * width + static_cast<unsigned>(x)];
          destination = source_alpha + destination * (255 - source_alpha) / 255;
        }
    }
  }
  return alpha;
}
void ShapeAndDraw(Font &font) {
  auto options = Options();
  auto latin = font.Build("office AV", options);
  Require(latin.error == TextError::None && latin.packet && latin.packet->AdvanceX() > 0,
          "real Latin shaping");
  Require(latin.packet->Glyphs().size() < 9, "DejaVuSans standard Latin ligature substitution");
  const auto pixels = Composite(*latin.packet, 320, 96);
  Require(std::ranges::any_of(pixels, [](auto a) { return a > 0; }),
          "actual raster coverage reaches CPU canvas");
  for (const auto &glyph : latin.packet->Glyphs())
    Require(glyph.glyph_id != 0 && glyph.utf8_byte_cluster < 9, "owning byte clusters");
  auto repeated = font.Build("office AV", options);
  Require(repeated.packet &&
              std::ranges::equal(repeated.packet->AtlasPixels(), latin.packet->AtlasPixels()) &&
              Composite(*repeated.packet, 320, 96) == pixels,
          "deterministic repeated real-font output");
  auto combined = font.Build("e\xCC\x81", Options(102));
  Require(combined.packet && !combined.packet->Glyphs().empty() &&
              combined.packet->Glyphs().front().utf8_byte_cluster == 0,
          "combining sequence preserves cluster start");
  for (const auto &glyph : combined.packet->Glyphs())
    Require(glyph.utf8_byte_cluster != 1 && glyph.utf8_byte_cluster != 2,
            "no split combining grapheme cluster");
  auto rtl_options = Options(103);
  rtl_options.direction = Direction::RightToLeft;
  rtl_options.script = "Arab";
  rtl_options.language = "ar";
  const std::string arabic = "\xD8\xB3\xD9\x84\xD8\xA7\xD9\x85"; // salaam
  auto rtl = font.Build(arabic, rtl_options);
  Require(rtl.packet && rtl.packet->Glyphs().size() == 3,
          "real Arabic joining and lam-alef ligature");
  const auto glyphs = rtl.packet->Glyphs();
  for (std::size_t i = 0; i < glyphs.size(); ++i) {
    Require(glyphs[i].glyph_id != 0 && glyphs[i].utf8_byte_cluster % 2 == 0,
            "RTL UTF8 byte boundaries");
    if (i)
      Require(glyphs[i - 1].utf8_byte_cluster >= glyphs[i].utf8_byte_cluster,
              "RTL visual cluster ordering");
  }
  Require(std::ranges::any_of(Composite(*rtl.packet, 320, 96), [](auto a) { return a > 0; }),
          "Arabic raster reaches canvas");
  auto spaces = font.Build("   ", Options(104));
  Require(spaces.packet && spaces.packet->AdvanceX() > 0 &&
              spaces.packet->View().commands.empty() && spaces.packet->AtlasPixels().empty(),
          "space advances without fake image");
  auto empty = font.Build({}, Options(105));
  Require(empty.packet && empty.packet->Glyphs().empty() &&
              empty.packet->View().textureUploads.empty(),
          "empty run");
  auto clipped_options = Options(106);
  clipped_options.clip = {20, 20, 8, 20};
  auto clipped = font.Build("MMMM", clipped_options);
  Require(clipped.packet != nullptr, "clipped run prepared");
  const auto cropped = Composite(*clipped.packet, 320, 96);
  for (unsigned y = 0; y < 96; ++y)
    for (unsigned x = 0; x < 320; ++x)
      if (x < 20 || x >= 28 || y < 20 || y >= 40)
        Require(cropped[static_cast<std::size_t>(y) * 320 + x] == 0, "no pixels escape scissor");
}
void RejectionAndRecovery(Font &font) {
  const auto options = Options(201);
  for (const auto &text :
       {std::string("\xC0\xAF"), std::string("\xED\xA0\x80"), std::string("\xF4\x90\x80\x80"),
        std::string("\xE2\x82"), std::string("\x80")})
    Require(font.Build(text, options).error == TextError::InvalidUtf8, "strict UTF8 rejection");
  Require(font.Build(std::string(MaximumTextBytes + 1, 'a'), options).error ==
              TextError::InvalidUtf8,
          "byte bound");
  Require(font.Build(std::string(1025, 'a'), options).error == TextError::InvalidUtf8,
          "codepoint bound");
  for (const auto text : {"a\nb", "a\tb", "\xD8\xB3", "a\xE2\x80\xAE"})
    Require(font.Build(text, options).error == TextError::InvalidOptions,
            "unsupported paragraph/script controls rejected");
  Require(font.Build("\xCD\xB8", options).error == TextError::MissingGlyph,
          "unassigned scalar cannot publish tofu");
  for (unsigned fault = 0; fault < 8; ++fault) {
    auto invalid = options;
    if (fault == 0)
      invalid.texture_id = 0;
    if (fault == 1)
      invalid.texture_id = UINT64_MAX - 1;
    if (fault == 2)
      invalid.pixel_height = 129;
    if (fault == 3)
      invalid.direction = static_cast<Direction>(9);
    if (fault == 4)
      invalid.baseline_x = std::numeric_limits<float>::infinity();
    if (fault == 5)
      invalid.clip.x = UINT32_MAX;
    if (fault == 6)
      invalid.script = "Latin";
    if (fault == 7)
      invalid.language = std::string(36, 'a');
    const auto result = font.Build("text", invalid);
    Require(result.error == TextError::InvalidOptions && !result.packet,
            "invalid run rejected atomically");
  }
  auto capacity = options;
  capacity.pixel_height = 128;
  const auto excessive = font.Build(std::string(1024, 'W'), capacity);
  Require(excessive.error == TextError::Capacity && !excessive.packet,
          "cumulative physical advance budget rejects atomically");
  auto recovery = font.Build("recovered", Options(202));
  Require(recovery.packet && !recovery.packet->View().commands.empty(),
          "failures do not poison live font");
}
void Document(Font &font) {
  UIDocument document(320, 96);
  const auto panel = document.Create(UIElementKind::Panel);
  const auto label = document.Create(UIElementKind::Label, panel);
  auto *parent = document.Find(panel);
  parent->transform = {0, 0, 0, 0, 4, 4, 300, 80};
  auto *element = document.Find(label);
  element->transform = {0, 0, 1, 1, 4, 4, -4, -4};
  element->localization_key = "greeting";
  LocalizationTable localization;
  localization.Set("en", "greeting", "office");
  localization.Set("fr", "greeting", "salut");
  document.RefreshLocalization(localization);
  document.Layout();
  ElementOptions options;
  options.run = Options(301);
  auto initial = font.BuildElement(document, label, options);
  Require(initial.packet && !initial.packet->View().commands.empty(),
          "existing localized UI element produces draws");
  const auto old_advance = initial.packet->AdvanceX();
  Require(localization.SetLocale("fr"), "locale changed");
  document.RefreshLocalization(localization);
  options.run.texture_id = 302;
  auto changed = font.BuildElement(document, label, options);
  Require(changed.packet && changed.packet->AdvanceX() != old_advance &&
              document.Find(label)->text == "salut",
          "existing localization authority drives reshaping");
  options.pixels_per_unit = 2;
  options.run.texture_id = 303;
  auto doubled = font.BuildElement(document, label, options);
  Require(doubled.packet && doubled.packet->AdvanceX() > changed.packet->AdvanceX() * 1.9F &&
              doubled.packet->AdvanceX() < changed.packet->AdvanceX() * 2.1F,
          "DPI scales raster size and geometry together");
  parent->enabled = false;
  auto hidden = font.BuildElement(document, label, options);
  Require(hidden.packet && hidden.packet->View().commands.empty(),
          "disabled parent suppresses drawing");
  parent->enabled = true;
  document.SetEnabled(false);
  Require(font.BuildElement(document, label, options).packet->View().commands.empty(),
          "disabled document suppresses drawing");
  document.SetEnabled(true, &localization);
  Require(font.BuildElement(document, 9999, options).error == TextError::InvalidOptions,
          "missing element rejected");
}
} // namespace
int main(int argc, char **argv) {
  try {
    const std::array<std::byte, 4> malformed{};
    Require(!Font::Create(malformed), "invalid native font rejected");
    if (argc != 2 || !argv[1][0]) {
      std::cout << "SKIP: supply DejaVuSans.ttf via NEXORA_RUNTIME_TEXT_TEST_FONT\n";
      return 77;
    }
    auto bytes = ReadFont(argv[1]);
    auto font = Font::Create(bytes);
    Require(font != nullptr && !Font::Create(bytes, 32), "real font and face bound");
    std::fill(bytes.begin(), bytes.end(), std::byte{0});
    bytes.clear(); // Font owns its input.
    ShapeAndDraw(*font);
    RejectionAndRecovery(*font);
    Document(*font);
    auto retained = font->Build("owned", Options(401));
    Require(retained.packet != nullptr, "owning packet prepared");
    font.reset();
    Require(std::ranges::any_of(Composite(*retained.packet, 320, 96), [](auto a) { return a > 0; }),
            "packet outlives native font without borrowed library data");
    return 0;
  } catch (const std::exception &error) {
    std::cerr << "Runtime text test failure: " << error.what() << '\n';
    return 1;
  }
}
