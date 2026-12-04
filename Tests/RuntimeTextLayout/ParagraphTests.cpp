#include "Nexora/RuntimeTextLayout/Paragraph.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>
#include <limits>
#include <map>
#include <stdexcept>

using namespace nexora::runtime;
using namespace nexora::runtime::text;
using namespace nexora::runtime::text::layout;
namespace {
void Require(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}
void Near(float a, float b, const char *message, float tolerance = 1e-3F) {
  Require(std::abs(a - b) <= tolerance, message);
}
std::vector<std::byte> Read(const char *path) {
  std::ifstream input(path, std::ios::binary | std::ios::ate);
  Require(input.good(), "real font fixture exists");
  auto n = input.tellg();
  Require(n > 0 && n <= static_cast<std::streamoff>(MaximumFontBytes), "bounded font fixture");
  std::vector<std::byte> bytes(static_cast<std::size_t>(n));
  input.seekg(0);
  input.read(reinterpret_cast<char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  Require(input.good(), "full real font");
  return bytes;
}
std::unique_ptr<ParagraphLayout> Layout(const char *serif, const char *sans) {
  auto a = Read(serif), b = Read(sans);
  const std::array<FontSource, 2> sources{{{a, 0}, {b, 0}}};
  auto layout = ParagraphLayout::Create(sources);
  Require(layout && layout->FontCount() == 2, "own explicit native font set");
  a.clear();
  b.clear();
  return layout;
}
ParagraphOptions Options() {
  ParagraphOptions o;
  o.texture_id_base = 100;
  o.maximum_width = 300;
  o.origin_x = 8;
  o.origin_y = 8;
  o.clip = {0, 0, 320, 256};
  return o;
}
std::unique_ptr<ParagraphPacket> Build(ParagraphLayout &layout, const std::string &text,
                                       ParagraphOptions options = Options()) {
  auto r = layout.Build(text, options);
  Require(r.error == TextError::None && r.packet, "native paragraph build");
  return std::move(r.packet);
}
bool Boundary(const std::string &text, std::uint32_t byte) {
  return byte <= text.size() &&
         (byte == text.size() || (static_cast<unsigned char>(text[byte]) & 0xc0U) != 0x80U);
}
void ValidateSource(const ParagraphPacket &packet, const std::string &source) {
  for (const auto &g : packet.Glyphs())
    Require(g.placement.glyph_id && Boundary(source, g.placement.utf8_byte_cluster),
            "glyph preserves original UTF8 scalar boundary");
  for (const auto &c : packet.Carets())
    Require(Boundary(source, c.utf8_byte_offset), "caret is original byte boundary");
  for (const auto &line : packet.Lines())
    Require(Boundary(source, line.utf8_begin) && Boundary(source, line.utf8_end),
            "line byte range");
}
float Pen(const ParagraphPacket &packet, std::uint32_t cluster) {
  auto g = std::find_if(packet.Glyphs().begin(), packet.Glyphs().end(), [&](const auto &value) {
    return value.placement.utf8_byte_cluster == cluster;
  });
  Require(g != packet.Glyphs().end(), "expected original cluster exists");
  return g->pen_x;
}
void NativeMeasure(const char *sans) {
  auto bytes = Read(sans);
  auto font = Font::Create(bytes);
  Require(font != nullptr, "measure native font");
  RunOptions o;
  o.texture_id = 10;
  o.language = "und";
  auto measured = font->Shape("office AV", o);
  auto drawn = font->Build("office AV", o);
  Require(measured.error == TextError::None && drawn.packet &&
              measured.glyphs.size() == drawn.packet->Glyphs().size(),
          "shared measurement and raster path");
  Near(measured.advance_x, drawn.packet->AdvanceX(), "measurement exactly matches build advance");
  for (std::size_t i = 0; i < measured.glyphs.size(); ++i) {
    const auto &a = measured.glyphs[i], &b = drawn.packet->Glyphs()[i];
    Require(a.glyph_id == b.glyph_id && a.utf8_byte_cluster == b.utf8_byte_cluster,
            "same native glyph/cluster data");
    Near(a.advance_x, b.advance_x, "same native advance");
    Near(a.offset_y, b.offset_y, "same mark metrics");
  }
  Require(font->HasGlyph('A') && !font->HasGlyph(0xd800) && !font->HasGlyph(0x110000),
          "bounded cmap support query");
}
void BidiScriptsAndFallback(const char *serif, const char *sans) {
  auto layout = Layout(serif, sans);
  const auto version = LayoutLibraryVersion();
  Require(version[0] >= 67, "actual linked ICU library");
  std::cout << "ICU_RUNTIME " << unsigned(version[0]) << '.' << unsigned(version[1]) << '.'
            << unsigned(version[2]) << '.' << unsigned(version[3]) << '\n';
  const std::string mixed = "Latin "
                            "\xD8\xB3\xD9\x84\xD8\xA7\xD9\x85"
                            " 12";
  auto packet = Build(*layout, mixed);
  ValidateSource(*packet, mixed);
  Require(packet->Lines().size() == 1 && !packet->Lines()[0].right_to_left,
          "first strong Latin auto base");
  bool latin_primary = false, arabic_fallback = false;
  for (const auto &g : packet->Glyphs()) {
    if (g.placement.utf8_byte_cluster < 5)
      latin_primary |= g.font == 0;
    if (g.placement.utf8_byte_cluster >= 6 && g.placement.utf8_byte_cluster < 14)
      arabic_fallback |= g.font == 1;
  }
  Require(latin_primary && arabic_fallback,
          "explicit font order selects Serif Latin and Sans Arabic");
  const std::string hebrew = "\xD7\x90\xD7\x91"
                             " 12 cd";
  packet = Build(*layout, hebrew);
  ValidateSource(*packet, hebrew);
  Require(packet->Lines()[0].right_to_left, "first strong Hebrew auto base");
  Require(Pen(*packet, 8) < Pen(*packet, 5) && Pen(*packet, 5) < Pen(*packet, 0) &&
              Pen(*packet, 2) < Pen(*packet, 0) && Pen(*packet, 5) < Pen(*packet, 6) &&
              Pen(*packet, 8) < Pen(*packet, 9),
          "independent visual order: cd then LTR12 then RTL Hebrew");
  auto o = Options();
  o.direction = ParagraphDirection::LeftToRight;
  auto forced = Build(*layout, hebrew, o);
  Require(!forced->Lines()[0].right_to_left, "explicit base overrides first strong");
  Require(Pen(*forced, 5) < Pen(*forced, 0) && Pen(*forced, 0) < Pen(*forced, 8),
          "independent LTR paragraph ordering");
  o = Options();
  o.alignment = Alignment::Right;
  auto right = Build(*layout, "abc", o);
  Near(right->Lines()[0].x + right->Lines()[0].advance, o.origin_x + o.maximum_width,
       "right alignment");
  o.alignment = Alignment::Center;
  auto center = Build(*layout, "abc", o);
  Near(center->Lines()[0].x, o.origin_x + (o.maximum_width - center->Lines()[0].advance) * .5F,
       "center alignment");
}
void WrapAndCaret(const char *serif, const char *sans) {
  auto layout = Layout(serif, sans);
  auto bytes = Read(serif);
  auto font = Font::Create(bytes);
  RunOptions run;
  run.texture_id = 1;
  run.language = "und";
  auto measure = font->Shape("office ", run);
  Require(measure.error == TextError::None, "word measurement");
  auto o = Options();
  o.maximum_width = measure.advance_x + .01F;
  const std::string words = "office office";
  auto packet = Build(*layout, words, o);
  ValidateSource(*packet, words);
  Require(packet->Lines().size() == 2 && packet->Lines()[0].utf8_begin == 0 &&
              packet->Lines()[0].utf8_end == 7 && packet->Lines()[1].utf8_begin == 7 &&
              packet->Lines()[1].utf8_end == words.size(),
          "greedy legal word break preserves spaces/source");
  for (const auto &line : packet->Lines())
    Require(line.advance <= o.maximum_width, "every line fits measured bound");
  o = Options();
  o.maximum_width = 20;
  const std::string combining = "e\xCC\x81"
                                "e\xCC\x81"
                                "e\xCC\x81";
  packet = Build(*layout, combining, o);
  Require(packet->Lines().size() == 3, "emergency wrapping uses whole combining graphemes");
  for (const auto &line : packet->Lines())
    Require(line.utf8_begin % 3 == 0 && line.utf8_end % 3 == 0, "grapheme-safe line boundary");
  for (const auto &c : packet->Carets())
    Require(c.utf8_byte_offset % 3 == 0, "no caret inside combining cluster");
  for (const auto &c : packet->Carets()) {
    auto hit = packet->HitTest(c.x, packet->Lines()[c.line].y + 1);
    Require(hit && hit->line == c.line && hit->utf8_byte_offset % 3 == 0,
            "hit test returns shaped cluster byte boundary");
  }
  Require(!packet->HitTest(-1, 8) && !packet->HitTest(9, std::numeric_limits<float>::quiet_NaN()),
          "out of bounds/nonfinite hit test");
  packet = Build(*layout, "A\n\nB");
  Require(packet->Lines().size() == 3 && packet->Lines()[0].hard_break &&
              packet->Lines()[1].hard_break && packet->Lines()[1].utf8_begin == 2 &&
              packet->Lines()[1].utf8_end == 2,
          "hard breaks and owning empty line");
  auto empty = Build(*layout, "");
  Require(empty->Lines().size() == 1 && empty->Glyphs().empty() && empty->View().commands.empty(),
          "empty paragraph without synthetic ink");
  auto hit = empty->HitTest(20, 9);
  Require(hit && hit->utf8_byte_offset == 0, "empty line caret");
  o = Options();
  o.maximum_width = 65;
  const std::string rtl = "\xD7\x90\xD7\x91"
                          " 123 456 789";
  packet = Build(*layout, rtl, o);
  Require(packet->Lines().size() > 1, "wrapped RTL paragraph");
  for (const auto &line : packet->Lines())
    Require(line.right_to_left, "wrapped lines retain original paragraph base even numeric-only");
}
void Failures(const char *serif, const char *sans) {
  auto layout = Layout(serif, sans);
  auto retained = Build(*layout, "good");
  const auto count = retained->View().vertices.size();
  auto refuse = [&](std::string text, ParagraphOptions options, TextError error) {
    auto r = layout->Build(text, options);
    Require(!r.packet && r.error == error, "typed failure has no partial paragraph");
    Require(retained->View().vertices.size() == count,
            "old owning packet survives failed requests");
  };
  auto o = Options();
  o.texture_id_base = 0;
  refuse("A", o, TextError::InvalidOptions);
  o = Options();
  o.maximum_width = 1;
  refuse("W", o, TextError::Capacity);
  o = Options();
  o.maximum_lines = 1;
  refuse("A\nB", o, TextError::Capacity);
  o = Options();
  o.maximum_runs = 1;
  refuse("A \xD8\xB3\xD9\x84\xD8\xA7\xD9\x85", o, TextError::Capacity);
  o = Options();
  o.maximum_atlas_bytes = 1;
  refuse("A", o, TextError::Capacity);
  o = Options();
  o.maximum_shape_work = 1;
  refuse("word", o, TextError::Capacity);
  refuse(std::string(1025, 'a'), Options(), TextError::Capacity);
  refuse(std::string(4097, 'a'), Options(), TextError::Capacity);
  refuse("\xC0\xAF", Options(), TextError::InvalidUtf8);
  refuse("\xED\xA0\x80", Options(), TextError::InvalidUtf8);
  refuse("A\tB", Options(), TextError::InvalidOptions);
  refuse("A\r\nB", Options(), TextError::InvalidOptions);
  refuse("\xE2\x80\xAE"
         "abc",
         Options(), TextError::InvalidOptions);
  refuse("\xF4\x8F\xBF\xBF", Options(), TextError::MissingGlyph);
  Require(Build(*layout, "recovered")->Glyphs().size() > 0, "recovery uses live owned fonts");
  Require(!ParagraphLayout::Create({}), "empty font set refused");
  auto bytes = Read(sans);
  std::vector<FontSource> too_many(9, FontSource{bytes, 0});
  Require(!ParagraphLayout::Create(too_many), "font-count cap before native work");
}
// Independent multi-texture indexed-quad CPU consumer; indexes and per-command offsets are read
// from UiDrawData, not reconstructed from layout glyph metadata.
std::vector<unsigned> Composite(const ParagraphPacket &packet, unsigned width, unsigned height) {
  const auto view = packet.View();
  Require(view.indices32Bit && view.indices.size() % 4 == 0, "indexed paragraph packet");
  std::map<std::uint64_t, Nexora::Presentation::UiTextureUpload> textures;
  for (const auto &upload : view.textureUploads) {
    Require(upload.immutable && !upload.nearest && upload.rowPitch == upload.width * 4 &&
                upload.pixels.size() == static_cast<std::size_t>(upload.rowPitch) * upload.height,
            "immutable owning RGBA upload");
    Require(textures.emplace(upload.textureId, upload).second, "fresh unique run texture IDs");
  }
  std::vector<unsigned> alpha(static_cast<std::size_t>(width) * height);
  for (const auto &command : view.commands) {
    Require(command.vertexOffset == 0 && command.elementCount % 6 == 0 &&
                textures.contains(command.textureId),
            "merged command/texture reference");
    const auto &texture = textures.at(command.textureId);
    Require(static_cast<std::size_t>(command.indexOffset) + command.elementCount <=
                view.indices.size() / 4,
            "command indices stay in aggregate buffer");
    for (std::uint32_t q = 0; q < command.elementCount; q += 6) {
      std::array<std::uint32_t, 6> indices{};
      std::memcpy(indices.data(), view.indices.data() + (command.indexOffset + q) * 4, 24);
      for (auto index : indices)
        Require(index < view.vertices.size(), "rebased vertex reference");
      Require(indices[0] == indices[3] && indices[2] == indices[4],
              "independent indexed quad pattern");
      const auto &a = view.vertices[indices[0]], &b = view.vertices[indices[2]];
      for (int y = std::max(0, int(std::floor(a.position[1])));
           y < std::min(int(height), int(std::ceil(b.position[1]))); ++y)
        for (int x = std::max(0, int(std::floor(a.position[0])));
             x < std::min(int(width), int(std::ceil(b.position[0]))); ++x) {
          if (x < command.clipX || y < command.clipY ||
              static_cast<unsigned>(x - command.clipX) >= command.clipWidth ||
              static_cast<unsigned>(y - command.clipY) >= command.clipHeight)
            continue;
          const float fx = (float(x) + .5F - a.position[0]) / (b.position[0] - a.position[0]);
          const float fy = (float(y) + .5F - a.position[1]) / (b.position[1] - a.position[1]);
          if (fx < 0 || fx >= 1 || fy < 0 || fy >= 1)
            continue;
          const auto u =
              static_cast<unsigned>((a.uv[0] + fx * (b.uv[0] - a.uv[0])) * texture.width);
          const auto v =
              static_cast<unsigned>((a.uv[1] + fy * (b.uv[1] - a.uv[1])) * texture.height);
          Require(u < texture.width && v < texture.height, "atlas UV bounds");
          const auto coverage = std::to_integer<unsigned>(
              texture.pixels[static_cast<std::size_t>(v) * texture.rowPitch + u * 4 + 3]);
          const auto source = coverage * (a.color >> 24U) / 255;
          auto &destination = alpha[static_cast<std::size_t>(y) * width + static_cast<unsigned>(x)];
          destination = source + destination * (255 - source) / 255;
        }
    }
  }
  return alpha;
}
void PacketsAndDocument(const char *serif, const char *sans) {
  auto layout = Layout(serif, sans);
  auto o = Options();
  o.maximum_width = 180;
  o.clip = {8, 8, 180, 100};
  auto packet = Build(*layout,
                      "Hello \xD8\xB3\xD9\x84\xD8\xA7\xD9\x85"
                      " 123\nsecond line",
                      o);
  Require(packet->View().textureUploads.size() > 1, "real multi-font/multi-run atlases");
  const auto pixels = Composite(*packet, 320, 256);
  Require(std::count_if(pixels.begin(), pixels.end(), [](unsigned a) { return a > 0; }) > 50,
          "native coverage reaches independent CPU canvas");
  for (unsigned y = 0; y < 256; ++y)
    for (unsigned x = 0; x < 320; ++x)
      if (x < 8 || x >= 188 || y < 8 || y >= 108)
        Require(pixels[static_cast<std::size_t>(y) * 320 + x] == 0,
                "paragraph scissor clips all children");
  layout.reset();
  Require(Composite(*packet, 320, 256) == pixels,
          "owning aggregate survives all native font destruction");
  layout = Layout(serif, sans);
  UIDocument document(320, 200);
  const auto root = document.Create(UIElementKind::Panel);
  const auto label = document.Create(UIElementKind::Label, root);
  auto *panel = document.Find(root);
  auto *element = document.Find(label);
  panel->transform = {0, 0, 0, 0, 4, 4, 204, 124};
  element->transform = {0, 0, 0, 0, 4, 4, 184, 104};
  element->localization_key = "message";
  LocalizationTable localization;
  localization.Set("en", "message", "Hello \xD8\xB3\xD9\x84\xD8\xA7\xD9\x85");
  localization.Set("he", "message",
                   "\xD7\x90\xD7\x91"
                   " 12 cd");
  document.RefreshLocalization(localization);
  document.Layout();
  o = Options();
  auto first = layout->BuildElement(document, label, o, 1);
  Require(first.packet && first.error == TextError::None,
          "actual laid-out Runtime document paragraph");
  auto large = layout->BuildElement(document, label, o, 2);
  Require(large.packet != nullptr, "2x logical-to-physical paragraph");
  Near(large.packet->Width(), first.packet->Width() * 2, "document width density");
  Require(large.packet->Height() == first.packet->Height() * 2, "line-height density");
  Require(localization.SetLocale("he"), "change existing localization authority");
  document.RefreshLocalization(localization);
  auto localized = layout->BuildElement(document, label, o, 1);
  Require(localized.packet && localized.packet->Lines()[0].right_to_left &&
              document.AppliedLocalizationGeneration() == localization.Generation(),
          "document refresh reshapes the actual localized paragraph without a second text store");
  panel->enabled = false;
  auto hidden = layout->BuildElement(document, label, o, 1);
  Require(hidden.packet && hidden.packet->Lines().empty() && hidden.packet->View().commands.empty(),
          "disabled ancestor produces empty owning packet");
  Require(!layout->BuildElement(document, 99999, o, 1).packet, "missing element refuses");
}
} // namespace
int main(int argc, char **argv) {
  try {
    Require(argc == 3 || (argc == 4 && std::string(argv[3]) == "--packets"),
            "explicit real font paths required");
    if (argc == 4)
      PacketsAndDocument(argv[1], argv[2]);
    else {
      NativeMeasure(argv[2]);
      BidiScriptsAndFallback(argv[1], argv[2]);
      WrapAndCaret(argv[1], argv[2]);
      Failures(argv[1], argv[2]);
    }
    return 0;
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
