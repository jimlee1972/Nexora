#include "Nexora/RuntimeTextLayout/Presentation.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>
#include <limits>
#include <map>
#include <stdexcept>
#include <string_view>
using namespace nexora::runtime;
using namespace nexora::runtime::text;
using namespace nexora::runtime::text::layout;
using namespace Nexora::Presentation;
namespace {
void Require(bool ok, const char *message) {
  if (!ok)
    throw std::runtime_error(message);
}
void Near(float a, float b) {
  Require(std::abs(a - b) < 1e-3F, "independent native metric/decoration mismatch");
}
std::vector<std::byte> Read(const char *path) {
  std::ifstream file(path, std::ios::binary | std::ios::ate);
  Require(file.good(), "actual supplied font exists");
  const auto n = file.tellg();
  Require(n > 0 && n <= static_cast<std::streamoff>(MaximumFontBytes), "bounded font");
  std::vector<std::byte> bytes(static_cast<std::size_t>(n));
  file.seekg(0);
  file.read(reinterpret_cast<char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  Require(file.good(), "complete native font bytes");
  return bytes;
}
std::unique_ptr<ParagraphLayout> Layout(const char *serif, const char *sans) {
  auto a = Read(serif), b = Read(sans);
  const std::array<FontSource, 2> fonts{{{a, 0}, {b, 0}}};
  auto layout = ParagraphLayout::Create(fonts);
  Require(layout != nullptr, "actual native paragraph fonts");
  return layout;
}
ParagraphOptions Options() {
  ParagraphOptions o;
  o.texture_id_base = 100;
  o.maximum_width = 180;
  o.origin_x = o.origin_y = 8;
  o.color = 0xff000000U;
  o.clip = {0, 0, 256, 256};
  return o;
}
EditPresentationStyle Style() {
  EditPresentationStyle s;
  s.solid_texture_id = 500;
  s.selection_color = 0xff0000ffU;
  s.caret_color = 0xff00ff00U;
  s.composition_color = 0xffff0000U;
  return s;
}
std::unique_ptr<ParagraphEditPacket> Build(ParagraphLayout &layout,
                                           const ParagraphTextEditor &editor,
                                           ParagraphOptions o = Options(),
                                           EditPresentationStyle s = Style()) {
  auto result = BuildEditPresentation(layout, editor, o, s);
  Require(result.error == EditPresentationError::None && result.text_error == TextError::None &&
              result.packet,
          "actual native edit presentation succeeds");
  return std::move(result.packet);
}
// Independent indexed-quad/texture/tint/source-over consumer; reads only the public UI packet.
using Pixel = std::array<unsigned, 4>;
std::vector<Pixel> Composite(const UiDrawData &view, unsigned width = 256, unsigned height = 256) {
  Require(view.indices32Bit && view.indices.size() % 4 == 0, "32-bit indexed packet");
  std::map<std::uint64_t, UiTextureUpload> textures;
  for (const auto &t : view.textureUploads) {
    Require(t.immutable && !t.nearest && t.width && t.height && t.rowPitch == 4 * t.width &&
                t.pixels.size() == std::size_t(t.rowPitch) * t.height &&
                textures.emplace(t.textureId, t).second,
            "unique owning immutable linear RGBA textures");
  }
  std::vector<Pixel> canvas(std::size_t(width) * height);
  for (const auto &c : view.commands) {
    Require(!c.vertexOffset && !c.instanceCount && c.elementCount % 6 == 0 &&
                std::size_t(c.indexOffset) + c.elementCount <= view.indices.size() / 4 &&
                textures.contains(c.textureId),
            "rebased native/solid command range and texture reference");
    const auto &texture = textures.at(c.textureId);
    for (std::uint32_t at = 0; at < c.elementCount; at += 6) {
      std::array<std::uint32_t, 6> index{};
      std::memcpy(index.data(), view.indices.data() + std::size_t(c.indexOffset + at) * 4, 24);
      for (auto i : index)
        Require(i < view.vertices.size(), "UI vertex index bounds");
      Require(index[0] == index[3] && index[2] == index[4], "actual indexed rectangle triangles");
      const auto &a = view.vertices[index[0]], &b = view.vertices[index[2]];
      Require(b.position[0] > a.position[0] && b.position[1] > a.position[1],
              "positive axis-aligned native quad");
      const int left = std::max({0, c.clipX, int(std::floor(a.position[0]))});
      const int right =
          std::min({int(width), c.clipX + int(c.clipWidth), int(std::ceil(b.position[0]))});
      const int top = std::max({0, c.clipY, int(std::floor(a.position[1]))});
      const int bottom =
          std::min({int(height), c.clipY + int(c.clipHeight), int(std::ceil(b.position[1]))});
      for (int y = top; y < bottom; ++y)
        for (int x = left; x < right; ++x) {
          const float px = float(x) + .5F, py = float(y) + .5F;
          if (px < a.position[0] || px >= b.position[0] || py < a.position[1] ||
              py >= b.position[1])
            continue;
          const float fx = (px - a.position[0]) / (b.position[0] - a.position[0]);
          const float fy = (py - a.position[1]) / (b.position[1] - a.position[1]);
          const float u = a.uv[0] + fx * (b.uv[0] - a.uv[0]),
                      v = a.uv[1] + fy * (b.uv[1] - a.uv[1]);
          Require(u >= 0 && u < 1 && v >= 0 && v < 1, "sampled native atlas UV bounds");
          const float sx = u * texture.width - .5F, sy = v * texture.height - .5F;
          const int ix = int(std::floor(sx)), iy = int(std::floor(sy));
          const float dx = sx - ix, dy = sy - iy;
          const auto texel = [&](int tx, int ty, unsigned channel) {
            const auto cx = std::clamp(tx, 0, int(texture.width) - 1);
            const auto cy = std::clamp(ty, 0, int(texture.height) - 1);
            return float(std::to_integer<unsigned>(
                texture.pixels[std::size_t(cy) * texture.rowPitch + unsigned(cx) * 4 + channel]));
          };
          Pixel source{};
          for (unsigned channel = 0; channel < 4; ++channel) {
            const float topSample =
                texel(ix, iy, channel) * (1 - dx) + texel(ix + 1, iy, channel) * dx;
            const float bottomSample =
                texel(ix, iy + 1, channel) * (1 - dx) + texel(ix + 1, iy + 1, channel) * dx;
            const auto sample = static_cast<unsigned>(
                std::clamp(std::lround(topSample * (1 - dy) + bottomSample * dy), 0L, 255L));
            source[channel] = sample * ((a.color >> (8 * channel)) & 255U) / 255;
          }
          auto &dest = canvas[std::size_t(y) * width + unsigned(x)];
          for (unsigned channel = 0; channel < 3; ++channel)
            dest[channel] = (source[channel] * source[3] + dest[channel] * (255 - source[3])) / 255;
          dest[3] = source[3] + dest[3] * (255 - source[3]) / 255;
        }
    }
  }
  return canvas;
}
std::vector<EditDecorationRect> Rectangles(const ParagraphEditPacket &packet,
                                           EditDecorationKind kind) {
  std::vector<EditDecorationRect> out;
  for (auto r : packet.Decorations())
    if (r.kind == kind)
      out.push_back(r);
  return out;
}
void MetricsPixelsAndScissor(ParagraphLayout &layout, const char *serifPath) {
  TextEditBuffer buffer;
  buffer.Set("abcd");
  auto editor = ParagraphTextEditor::Create(buffer);
  Require(editor && editor->SetSelection(0, 4), "full selection");
  auto style = Style();
  style.show_caret = false;
  auto packet = Build(layout, *editor, Options(), style);
  auto rectangles = Rectangles(*packet, EditDecorationKind::Selection);
  Require(rectangles.size() == 1, "touching native clusters merge into one selection background");
  auto bytes = Read(serifPath);
  auto font = Font::Create(bytes);
  Require(font != nullptr, "independent actual font owner");
  RunOptions run;
  run.language = "und";
  run.texture_id = 1;
  auto metric = font->Shape("abcd", run);
  Require(metric.error == TextError::None, "independent actual shaped advances");
  Near(rectangles[0].x, 8);
  Near(rectangles[0].y, 8);
  Near(rectangles[0].width, metric.advance_x);
  Near(rectangles[0].height, 32);
  const auto pixels = Composite(packet->View());
  const auto glyphs = Composite(packet->Paragraph().View());
  bool background = false, textOverBackground = false;
  for (unsigned y = 8; y < 40; ++y)
    for (unsigned x = 8; x < 256; ++x) {
      if (float(x) + .5F >= 8 + metric.advance_x)
        continue;
      const auto at = std::size_t(y) * 256 + x;
      Require(pixels[at][3] == 255, "opaque selection reaches independent CPU pixels");
      if (glyphs[at][3])
        textOverBackground |= pixels[at][0] < 255;
      else
        background |= pixels[at][0] == 255 && pixels[at][1] == 0 && pixels[at][2] == 0;
    }
  Require(background && textOverBackground,
          "selection paints below real glyphs rather than concealing them");
  Require(buffer.Text() == "abcd" && buffer.UndoDepth() == 0 &&
              editor->Selection() == ParagraphSelection{0, 4},
          "building UI cannot edit committed text/selection/history");
  style.show_caret = true;
  packet = Build(layout, *editor, Options(), style);
  const auto caret = Rectangles(*packet, EditDecorationKind::Caret);
  Require(caret.size() == 1, "one native resolved caret quad");
  Near(caret[0].x, 8 + metric.advance_x);
  const auto withCaret = Composite(packet->View());
  Require(std::ranges::any_of(withCaret, [](const auto &p) { return p == Pixel{0, 255, 0, 255}; }),
          "caret color reaches owning indexed CPU packet");
  auto clipped = Options();
  clipped.clip = {10, 10, 40, 25};
  packet = Build(layout, *editor, clipped, style);
  const auto image = Composite(packet->View());
  for (unsigned y = 0; y < 256; ++y)
    for (unsigned x = 0; x < 256; ++x)
      if (x < 10 || x >= 50 || y < 10 || y >= 35)
        Require(image[std::size_t(y) * 256 + x][3] == 0,
                "all native glyph and decoration commands share physical scissor");
  for (const auto &r : packet->Decorations())
    Require(r.x >= 10 && r.y >= 10 && r.x + r.width <= 50 && r.y + r.height <= 35,
            "owning decoration metadata is clipped");
}
void BidiAndWrap(const char *sansPath) {
  auto bytes = Read(sansPath);
  const std::array<FontSource, 1> sources{{{bytes, 0}}};
  auto native = ParagraphLayout::Create(sources);
  Require(native != nullptr, "explicit one-font native RTL layout");
  auto &layout = *native;
  TextEditBuffer buffer;
  buffer.Set("אבג");
  auto editor = ParagraphTextEditor::Create(buffer);
  Require(editor && editor->SetSelection(0, 2), "logical first RTL scalar selection");
  auto options = Options();
  options.alignment = Alignment::Left;
  options.direction = ParagraphDirection::RightToLeft;
  options.color = 0;
  auto style = Style();
  style.show_caret = false;
  auto packet = Build(layout, *editor, options, style);
  auto font = Font::Create(bytes);
  Require(font != nullptr, "independent actual Hebrew font");
  RunOptions run;
  run.language = "und";
  run.script = "Hebr";
  run.direction = Direction::RightToLeft;
  run.texture_id = 1;
  auto metric = font->Shape("אבג", run);
  Require(metric.error == TextError::None && metric.glyphs.size() == 3,
          "independent real RTL advances");
  auto rectangles = Rectangles(*packet, EditDecorationKind::Selection);
  Require(rectangles.size() == 1, "pure RTL logical source maps to one visual interval");
  // Explicit Sans-only layout isolates the independently measured real RTL advances.
  Near(rectangles[0].x, 8 + metric.advance_x - metric.glyphs.back().advance_x);
  Near(rectangles[0].width, metric.glyphs.back().advance_x);
  buffer.Set("ab אבג cd");
  Require(editor->Refresh() && editor->SetSelection(0, 5),
          "logical range crossing only one end of RTL run");
  options = Options();
  options.alignment = Alignment::Left;
  options.color = 0;
  packet = Build(layout, *editor, options, style);
  rectangles = Rectangles(*packet, EditDecorationKind::Selection);
  Require(rectangles.size() == 2 && rectangles[0].x + rectangles[0].width < rectangles[1].x,
          "bidi logical selection preserves discontiguous visual gap");
  const auto pixels = Composite(packet->View());
  const auto gap =
      static_cast<unsigned>((rectangles[0].x + rectangles[0].width + rectangles[1].x) * .5F);
  Require(pixels[10 * 256 + gap][3] == 0,
          "unselected RTL middle does not acquire background pixels");
  Require(editor->SetSelection(3, 3), "ambiguous bidi boundary");
  style.show_caret = true;
  style.affinity = CaretAffinity::Upstream;
  auto upstream = Build(layout, *editor, options, style);
  style.affinity = CaretAffinity::Downstream;
  auto downstream = Build(layout, *editor, options, style);
  Require(upstream->ResolvedCaret() && downstream->ResolvedCaret() &&
              upstream->ResolvedCaret()->x < downstream->ResolvedCaret()->x &&
              upstream->ResolvedCaret()->utf8_byte_offset == 3 &&
              downstream->ResolvedCaret()->utf8_byte_offset == 3,
          "explicit affinity selects actual different bidi edges for the same source byte");
  buffer.Set("abcd abcd abcd");
  Require(editor->Refresh(), "wrap source");
  options = Options();
  options.maximum_width = 70;
  style = Style();
  auto wrapped = Build(layout, *editor, options, style);
  Require(wrapped->Paragraph().Lines().size() > 1, "actual native wrap exists");
  const auto byte = wrapped->Paragraph().Lines()[0].utf8_end;
  Require(wrapped->Paragraph().Lines()[1].utf8_begin == byte && editor->SetSelection(byte, byte),
          "soft-wrap shared source boundary");
  style.affinity = CaretAffinity::Upstream;
  upstream = Build(layout, *editor, options, style);
  style.affinity = CaretAffinity::Downstream;
  downstream = Build(layout, *editor, options, style);
  Require(upstream->ResolvedCaret()->line == 0 && downstream->ResolvedCaret()->line == 1,
          "soft-wrap affinity chooses the previous or next native line");
}
void LigatureProjectionAndOwnership(ParagraphLayout &layout) {
  TextEditBuffer buffer;
  buffer.Set("office");
  auto editor = ParagraphTextEditor::Create(buffer);
  Require(editor != nullptr, "ligature editor");
  auto first = Build(layout, *editor);
  std::uint32_t inside = 0;
  for (std::uint32_t i = 1; i < 6; ++i)
    if (std::ranges::none_of(first->Paragraph().Carets(),
                             [i](const auto &c) { return c.utf8_byte_offset == i; })) {
      inside = i;
      break;
    }
  Require(inside && editor->SetSelection(inside, inside), "real native ligature interior found");
  auto style = Style();
  style.affinity = CaretAffinity::Upstream;
  auto before = Build(layout, *editor, Options(), style);
  style.affinity = CaretAffinity::Downstream;
  auto after = Build(layout, *editor, Options(), style);
  Require(before->ResolvedCaret()->utf8_byte_offset < inside &&
              after->ResolvedCaret()->utf8_byte_offset > inside,
          "ligature caret resolves only to existing native cluster edges");
  Require(editor->SetSelection(inside, inside + 1), "partial logical ligature selection");
  style.show_caret = false;
  auto selected = Build(layout, *editor, Options(), style);
  const auto rectangles = Rectangles(*selected, EditDecorationKind::Selection);
  const auto cluster =
      std::ranges::find_if(selected->Paragraph().Clusters(), [inside](const auto &c) {
        return c.utf8_begin < inside && inside < c.utf8_end;
      });
  Require(cluster != selected->Paragraph().Clusters().end() && rectangles.size() == 1,
          "whole intersected shaped-cluster highlight");
  Near(rectangles[0].x, std::min(cluster->leading_x, cluster->trailing_x));
  Near(rectangles[0].width, std::abs(cluster->trailing_x - cluster->leading_x));
  buffer.Set("ab");
  Require(editor->Refresh() && editor->SetSelection(1, 2) && editor->BeginComposition() &&
              editor->UpdateComposition("é"),
          "selected-range preedit setup");
  const auto snapshot = editor->Snapshot();
  Require(snapshot && snapshot->text == "aé" && snapshot->selection == ParagraphSelection{3, 3} &&
              snapshot->preedit == ParagraphSelection{1, 3},
          "owning display projection uses prospective byte offsets");
  auto projected = Build(layout, *editor);
  Require(projected->Paragraph().Source() == "aé" && buffer.Text() == "ab" &&
              buffer.Composition() == "é" && buffer.UndoDepth() == 0,
          "preview shaping does not commit or consume undo");
  const auto underline = Rectangles(*projected, EditDecorationKind::Composition);
  Require(underline.size() == 1 && Rectangles(*projected, EditDecorationKind::Selection).empty(),
          "projected preedit owns underline instead of old selection");
  Near(underline[0].y, 39);
  Near(underline[0].height, 1);
  Require(editor->UpdateComposition("xy") && projected->Snapshot().text == "aé" &&
              projected->Snapshot().preedit == ParagraphSelection{1, 3},
          "old preview owns projected source and range");
  Require(buffer.UpdateComposition("foreign") && !editor->Snapshot(),
          "foreign preedit cannot be captured");
  auto refused = BuildEditPresentation(layout, *editor, Options(), Style());
  Require(refused.error == EditPresentationError::StaleEditor && !refused.packet &&
              buffer.Text() == "ab" && buffer.Composition() == "foreign",
          "stale build preserves host preedit");
}
void Lifetime(const char *serif, const char *sans) {
  std::unique_ptr<ParagraphEditPacket> packet;
  std::vector<Pixel> pixels;
  {
    auto layout = Layout(serif, sans);
    TextEditBuffer buffer;
    buffer.Set("ab");
    auto editor = ParagraphTextEditor::Create(buffer);
    Require(editor && editor->SetSelection(1, 2) && editor->BeginComposition() &&
                editor->UpdateComposition("é"),
            "lifetime preview");
    packet = Build(*layout, *editor);
    pixels = Composite(packet->View());
  }
  Require(packet->Snapshot().text == "aé" && packet->Paragraph().Source() == "aé" &&
              Composite(packet->View()) == pixels,
          "glyph/solid upload views and projected source outlive fonts/editor/buffer/layout");
}
void Limits(ParagraphLayout &layout) {
  TextEditBuffer buffer;
  buffer.Set("abcd");
  auto editor = ParagraphTextEditor::Create(buffer);
  Require(editor && editor->SetSelection(0, 4), "limits source");
  auto retained = Build(layout, *editor);
  const auto original = Composite(retained->View());
  for (unsigned mode = 0; mode < 11; ++mode) {
    auto style = Style();
    if (mode == 0)
      style.solid_texture_id = 0;
    if (mode == 1)
      style.solid_texture_id = UINT64_MAX;
    if (mode == 2)
      style.solid_texture_id = UINT64_MAX - 1;
    if (mode == 3)
      style.solid_texture_id = 100;
    if (mode == 4)
      style.solid_texture_id = 227;
    if (mode == 5)
      style.caret_width = std::numeric_limits<float>::quiet_NaN();
    if (mode == 6)
      style.caret_width = 0;
    if (mode == 7)
      style.underline_thickness = 9;
    if (mode == 8)
      style.maximum_rectangles = 0;
    if (mode == 9)
      style.maximum_rectangles = 4097;
    if (mode == 10)
      style.affinity = static_cast<CaretAffinity>(255);
    auto r = BuildEditPresentation(layout, *editor, Options(), style);
    Require(r.error == EditPresentationError::InvalidStyle && !r.packet &&
                buffer.Text() == "abcd" && buffer.UndoDepth() == 0 &&
                editor->Selection() == ParagraphSelection{0, 4},
            "invalid styles cannot publish edits or partial UI");
  }
  auto style = Style();
  style.maximum_rectangles = 1;
  auto quota = BuildEditPresentation(layout, *editor, Options(), style);
  Require(quota.error == EditPresentationError::Capacity && !quota.packet,
          "actual selection plus caret exceeds visible-rectangle quota");
  style.show_caret = false;
  Require(Build(layout, *editor, Options(), style)->Decorations().size() == 1,
          "exact one visible selection rectangle admitted");
  style = Style();
  style.solid_texture_id = 228;
  Require(Build(layout, *editor, Options(), style) != nullptr,
          "solid ID at exclusive run-range end accepted");
  auto options = Options();
  options.maximum_width = 0;
  auto invalid = BuildEditPresentation(layout, *editor, options, Style());
  Require(invalid.error == EditPresentationError::Paragraph &&
              invalid.text_error == TextError::InvalidOptions && !invalid.packet,
          "underlying native options error retained");
  options = Options();
  options.clip = {230, 230, 4, 4};
  auto clipped = Build(layout, *editor, options);
  Require(clipped->Decorations().empty() &&
              std::ranges::none_of(clipped->View().textureUploads,
                                   [](const auto &u) { return u.textureId == 500; }) &&
              std::ranges::all_of(Composite(clipped->View()),
                                  [](const auto &p) { return p == Pixel{}; }),
          "fully clipped decorations need no solid upload and produce no pixels");
  buffer.Set("a\nb");
  Require(editor->Refresh(), "native line quota source");
  options = Options();
  options.maximum_lines = 1;
  auto native = BuildEditPresentation(layout, *editor, options, Style());
  Require(native.error == EditPresentationError::Paragraph &&
              native.text_error == TextError::Capacity && !native.packet && buffer.Text() == "a\nb",
          "native shape/line refusal leaves buffer and old packets intact");
  Require(Composite(retained->View()) == original,
          "old owning packet survives every refused build");
  buffer.Set("");
  Require(editor->Refresh(), "empty source");
  auto empty = Build(layout, *editor);
  const auto pixels = Composite(empty->View());
  Require(empty->Paragraph().Glyphs().empty() && empty->Decorations().size() == 1 &&
              empty->View().textureUploads.size() == 1 &&
              std::ranges::count_if(pixels, [](const auto &p) { return p[3] > 0; }) == 32,
          "empty native line draws exactly one1x32 caret through owned white texture");
  Require(editor->BeginComposition() && editor->UpdateComposition("é"), "empty committed preedit");
  auto preview = Build(layout, *editor);
  Require(preview->Snapshot().text == "é" &&
              preview->Snapshot().preedit == ParagraphSelection{0, 2} && buffer.Text().empty() &&
              buffer.UndoDepth() == 0 && editor->CancelComposition(),
          "empty committed text can preview without committing");
  std::cout << "PARAGRAPH_EDIT_VIEW_LIMITS texture_ranges=1 styles=1 rectangles=1 native_failure=1 "
               "empty=1 clip=1 transactional=1\n";
}
} // namespace
int main(int argc, char **argv) {
  try {
    Require(argc == 3 || argc == 4, "two actual native font paths required");
    auto layout = Layout(argv[1], argv[2]);
    if (argc == 4 && std::string_view(argv[3]) == "limits")
      Limits(*layout);
    else {
      MetricsPixelsAndScissor(*layout, argv[1]);
      BidiAndWrap(argv[2]);
      LigatureProjectionAndOwnership(*layout);
      Lifetime(argv[1], argv[2]);
      std::cout << "PARAGRAPH_EDIT_VIEW native_fonts=1 indexed_pixels=1 painter_order=1 scissor=1 "
                   "bidi_gaps=1 affinity=1 ligature_edges=1 preedit_projection=1 "
                   "source_unchanged=1 ownership=1\n";
    }
    return 0;
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
