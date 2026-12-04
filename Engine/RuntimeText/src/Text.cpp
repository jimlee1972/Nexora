#include "Nexora/RuntimeText/Text.h"

#include <ft2build.h>
#include FT_FREETYPE_H
#include <hb-ft.h>
#include <hb.h>

#include <algorithm>
#include <cmath>
#include <map>

namespace nexora::runtime::text {
namespace {
using namespace Nexora::Presentation;
constexpr std::uint32_t kAtlasExtent = 1024;
constexpr std::size_t kMaximumCodepoints = 1024;
struct Codepoint final {
  std::uint32_t value, byte;
};
std::optional<std::vector<Codepoint>> Decode(std::string_view text) {
  if (text.size() > MaximumTextBytes)
    return {};
  std::vector<Codepoint> result;
  for (std::size_t at = 0; at < text.size();) {
    const auto start = at;
    const auto first = static_cast<unsigned char>(text[at++]);
    unsigned count{};
    std::uint32_t value{}, minimum{};
    if (first < 0x80) {
      value = first;
    } else if (first >= 0xC2 && first <= 0xDF) {
      value = first & 31U;
      count = 1;
      minimum = 0x80;
    } else if (first >= 0xE0 && first <= 0xEF) {
      value = first & 15U;
      count = 2;
      minimum = 0x800;
    } else if (first >= 0xF0 && first <= 0xF4) {
      value = first & 7U;
      count = 3;
      minimum = 0x10000;
    } else
      return {};
    if (count > text.size() - at)
      return {};
    for (unsigned i = 0; i < count; ++i) {
      const auto next = static_cast<unsigned char>(text[at++]);
      if ((next & 0xC0U) != 0x80U)
        return {};
      value = (value << 6U) | (next & 63U);
    }
    if (value < minimum || value > 0x10FFFF || (value >= 0xD800 && value <= 0xDFFF) ||
        result.size() >= kMaximumCodepoints)
      return {};
    result.push_back({value, static_cast<std::uint32_t>(start)});
  }
  return result;
}
bool Options(const RunOptions &o) {
  const auto ascii_letter = [](unsigned char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
  };
  return o.pixel_height >= 8 && o.pixel_height <= 128 &&
         (o.direction == Direction::LeftToRight || o.direction == Direction::RightToLeft) &&
         o.script.size() == 4 && std::ranges::all_of(o.script, ascii_letter) &&
         !o.language.empty() && o.language.size() <= 35 &&
         std::ranges::all_of(o.language,
                             [&](unsigned char c) {
                               return ascii_letter(c) || (c >= '0' && c <= '9') || c == '-';
                             }) &&
         std::isfinite(o.baseline_x) && std::isfinite(o.baseline_y) &&
         std::abs(o.baseline_x) <= 1000000 && std::abs(o.baseline_y) <= 1000000 &&
         o.clip.width > 0 && o.clip.height > 0 && o.clip.x <= 16384 && o.clip.y <= 16384 &&
         o.clip.width <= 16384 - o.clip.x && o.clip.height <= 16384 - o.clip.y &&
         o.texture_id > 0 && o.texture_id < UINT64_MAX - 1;
}
bool SingleRun(const std::vector<Codepoint> &points, hb_script_t script) {
  for (const auto point : points) {
    const auto cp = point.value;
    if (cp < 0x20 || (cp >= 0x7F && cp <= 0x9F) || cp == 0x61C || cp == 0x200E || cp == 0x200F ||
        (cp >= 0x2028 && cp <= 0x202E) || (cp >= 0x2066 && cp <= 0x2069))
      return false;
    const auto actual = hb_unicode_script(hb_unicode_funcs_get_default(), cp);
    if (actual != HB_SCRIPT_COMMON && actual != HB_SCRIPT_INHERITED &&
        actual != HB_SCRIPT_UNKNOWN && actual != script)
      return false;
  }
  return true;
}
struct Raster final {
  std::uint32_t x{}, y{}, width{}, height{};
  int left{}, top{};
  std::vector<std::byte> coverage;
};
bool RectValid(Rect r) {
  return std::isfinite(r.x) && std::isfinite(r.y) && std::isfinite(r.width) &&
         std::isfinite(r.height) && std::abs(r.x) <= 1000000 && std::abs(r.y) <= 1000000 &&
         r.width >= 0 && r.height >= 0 && r.width <= 1000000 && r.height <= 1000000;
}
} // namespace

struct Font::Impl final {
  std::vector<std::byte> bytes;
  FT_Library library{};
  FT_Face face{};
  hb_font_t *font{};
  ~Impl() {
    if (font)
      hb_font_destroy(font);
    if (face)
      FT_Done_Face(face);
    if (library)
      FT_Done_FreeType(library);
  }
};
Font::Font(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
Font::~Font() = default;
std::unique_ptr<Font> Font::Create(std::span<const std::byte> bytes, std::uint32_t face_index) {
  if (bytes.empty() || bytes.size() > MaximumFontBytes || face_index > 31)
    return {};
  auto impl = std::make_unique<Impl>();
  impl->bytes.assign(bytes.begin(), bytes.end());
  if (FT_Init_FreeType(&impl->library) ||
      FT_New_Memory_Face(impl->library, reinterpret_cast<const FT_Byte *>(impl->bytes.data()),
                         static_cast<FT_Long>(impl->bytes.size()), static_cast<FT_Long>(face_index),
                         &impl->face) ||
      !FT_IS_SCALABLE(impl->face) || FT_Select_Charmap(impl->face, FT_ENCODING_UNICODE))
    return {};
  impl->font = hb_ft_font_create_referenced(impl->face);
  if (!impl->font || impl->font == hb_font_get_empty())
    return {};
  hb_ft_font_set_load_flags(impl->font, FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP);
  return std::unique_ptr<Font>(new Font(std::move(impl)));
}
UiDrawData TextPacket::View() const noexcept {
  return {vertices_, std::as_bytes(std::span(indices_)), commands_,
          pixels_.empty() ? std::span<const UiTextureUpload>{}
                          : std::span<const UiTextureUpload>{upload_},
          true};
}
RunShapeResult Font::Shape(std::string_view utf8, const RunOptions &options) {
  if (!Options(options))
    return {TextError::InvalidOptions, {}};
  const auto points = Decode(utf8);
  if (!points)
    return {TextError::InvalidUtf8, {}};
  const auto script = hb_script_from_string(options.script.data(), 4);
  if (script == HB_SCRIPT_UNKNOWN || script == HB_SCRIPT_INVALID || !SingleRun(*points, script))
    return {TextError::InvalidOptions, {}};
  if (FT_Set_Pixel_Sizes(impl_->face, 0, options.pixel_height))
    return {TextError::Raster, {}};
  hb_ft_font_changed(impl_->font);
  std::unique_ptr<hb_buffer_t, decltype(&hb_buffer_destroy)> buffer(hb_buffer_create(),
                                                                    &hb_buffer_destroy);
  if (!buffer || !hb_buffer_allocation_successful(buffer.get()))
    return {TextError::Shape, {}};
  hb_buffer_set_direction(buffer.get(), options.direction == Direction::LeftToRight
                                            ? HB_DIRECTION_LTR
                                            : HB_DIRECTION_RTL);
  hb_buffer_set_script(buffer.get(), script);
  hb_buffer_set_language(
      buffer.get(),
      hb_language_from_string(options.language.data(), static_cast<int>(options.language.size())));
  hb_buffer_set_cluster_level(buffer.get(), HB_BUFFER_CLUSTER_LEVEL_MONOTONE_GRAPHEMES);
  hb_buffer_set_content_type(buffer.get(), HB_BUFFER_CONTENT_TYPE_UNICODE);
  hb_buffer_set_flags(buffer.get(), HB_BUFFER_FLAG_REMOVE_DEFAULT_IGNORABLES);
  hb_buffer_add_utf8(buffer.get(), utf8.data(), static_cast<int>(utf8.size()), 0,
                     static_cast<int>(utf8.size()));
  hb_shape(impl_->font, buffer.get(), nullptr, 0);
  if (!hb_buffer_allocation_successful(buffer.get()))
    return {TextError::Shape, {}};
  unsigned count{};
  const auto *info = hb_buffer_get_glyph_infos(buffer.get(), &count);
  const auto *positions = hb_buffer_get_glyph_positions(buffer.get(), nullptr);
  if (count > MaximumGlyphs)
    return {TextError::Capacity, {}};
  if (count && (!info || !positions))
    return {TextError::Shape, {}};
  RunShapeResult result;
  float pen_y = 0;
  for (unsigned i = 0; i < count; ++i) {
    if (!info[i].codepoint)
      return {TextError::MissingGlyph};
    if (!std::ranges::any_of(*points,
                             [&](const auto point) { return point.byte == info[i].cluster; }))
      return {TextError::Shape};
    const auto &p = positions[i];
    const GlyphPlacement placement{info[i].codepoint,
                                   info[i].cluster,
                                   static_cast<float>(p.x_offset) / 64,
                                   static_cast<float>(p.y_offset) / 64,
                                   static_cast<float>(p.x_advance) / 64,
                                   static_cast<float>(p.y_advance) / 64};
    if (std::abs(placement.offset_x) > 65536 || std::abs(placement.offset_y) > 65536 ||
        std::abs(placement.advance_x) > 65536 || std::abs(placement.advance_y) > 65536)
      return {TextError::Capacity};
    result.advance_x += placement.advance_x;
    pen_y += placement.advance_y;
    if (std::abs(result.advance_x) > 65536 || std::abs(pen_y) > 65536)
      return {TextError::Capacity};
    result.glyphs.push_back(placement);
  }
  return result;
}
bool Font::HasGlyph(std::uint32_t scalar) const noexcept {
  return scalar && scalar <= 0x10FFFF && !(scalar >= 0xD800 && scalar <= 0xDFFF) &&
         FT_Get_Char_Index(impl_->face, scalar) != 0;
}
BuildResult Font::Build(std::string_view utf8, const RunOptions &options) {
  auto shaped = Shape(utf8, options);
  if (shaped.error != TextError::None)
    return {shaped.error, {}};
  auto packet = std::unique_ptr<TextPacket>(new TextPacket());
  std::map<std::uint32_t, Raster> rasters;
  std::size_t raster_bytes = 0;
  std::uint32_t cursor_x = 1, cursor_y = 1, row_height = 0, used_height = 0;
  for (const auto &placement : shaped.glyphs) {
    if (rasters.contains(placement.glyph_id))
      continue;
    if (rasters.size() >= 512)
      return {TextError::Capacity, {}};
    if (FT_Load_Glyph(impl_->face, placement.glyph_id, FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP))
      return {TextError::Raster, {}};
    const auto slot = impl_->face->glyph;
    if (slot->metrics.width < 0 || slot->metrics.height < 0 || slot->metrics.width > 256 * 64 ||
        slot->metrics.height > 256 * 64 || FT_Render_Glyph(slot, FT_RENDER_MODE_NORMAL))
      return {TextError::Raster, {}};
    const auto &bitmap = slot->bitmap;
    Raster raster;
    raster.width = bitmap.width;
    raster.height = bitmap.rows;
    raster.left = slot->bitmap_left;
    raster.top = slot->bitmap_top;
    if (raster.width > 256 || raster.height > 256)
      return {TextError::Capacity, {}};
    if (raster.width && raster.height) {
      if (bitmap.pixel_mode != FT_PIXEL_MODE_GRAY || bitmap.num_grays != 256 || bitmap.pitch < 0 ||
          static_cast<unsigned>(bitmap.pitch) < raster.width || !bitmap.buffer)
        return {TextError::Raster, {}};
      const auto bytes = static_cast<std::size_t>(raster.width) * raster.height;
      if (bytes > 2 * 1024 * 1024 - raster_bytes)
        return {TextError::Capacity, {}};
      raster_bytes += bytes;
      if (cursor_x + raster.width + 1 > kAtlasExtent) {
        cursor_x = 1;
        cursor_y += row_height + 2;
        row_height = 0;
      }
      if (cursor_y + raster.height + 1 > kAtlasExtent)
        return {TextError::Capacity, {}};
      raster.x = cursor_x;
      raster.y = cursor_y;
      cursor_x += raster.width + 2;
      row_height = (std::max)(row_height, raster.height);
      used_height = (std::max)(used_height, cursor_y + raster.height + 1);
      raster.coverage.resize(bytes);
      for (std::uint32_t row = 0; row < raster.height; ++row)
        for (std::uint32_t column = 0; column < raster.width; ++column)
          raster.coverage[static_cast<std::size_t>(row) * raster.width + column] =
              static_cast<std::byte>(bitmap.buffer[static_cast<std::size_t>(row) *
                                                       static_cast<std::size_t>(bitmap.pitch) +
                                                   column]);
    }
    rasters.emplace(placement.glyph_id, std::move(raster));
  }
  if (used_height) {
    packet->width_ = kAtlasExtent;
    packet->height_ = 1;
    while (packet->height_ < used_height)
      packet->height_ *= 2;
    packet->pixels_.assign(static_cast<std::size_t>(packet->width_) * packet->height_ * 4,
                           std::byte{255});
    for (std::size_t i = 3; i < packet->pixels_.size(); i += 4)
      packet->pixels_[i] = std::byte{0};
    for (const auto &[glyph, raster] : rasters) {
      (void)glyph;
      for (std::uint32_t row = 0; row < raster.height; ++row)
        for (std::uint32_t column = 0; column < raster.width; ++column)
          packet->pixels_
              [(static_cast<std::size_t>(raster.y + row) * packet->width_ + raster.x + column) * 4 +
               3] = raster.coverage[static_cast<std::size_t>(row) * raster.width + column];
    }
  }
  float pen_x = 0, pen_y = 0;
  for (const auto &placement : shaped.glyphs) {
    packet->glyphs_.push_back(placement);
    const auto &raster = rasters.at(placement.glyph_id);
    if (raster.width && raster.height) {
      const float x =
          options.baseline_x + pen_x + placement.offset_x + static_cast<float>(raster.left);
      const float y =
          options.baseline_y - pen_y - placement.offset_y - static_cast<float>(raster.top);
      const float right = x + static_cast<float>(raster.width),
                  bottom = y + static_cast<float>(raster.height);
      const float u = static_cast<float>(raster.x) / static_cast<float>(packet->width_);
      const float v = static_cast<float>(raster.y) / static_cast<float>(packet->height_);
      const float ur =
          static_cast<float>(raster.x + raster.width) / static_cast<float>(packet->width_);
      const float vb =
          static_cast<float>(raster.y + raster.height) / static_cast<float>(packet->height_);
      const auto base = static_cast<std::uint32_t>(packet->vertices_.size());
      packet->vertices_.insert(packet->vertices_.end(), {{{x, y}, {u, v}, options.color},
                                                         {{right, y}, {ur, v}, options.color},
                                                         {{right, bottom}, {ur, vb}, options.color},
                                                         {{x, bottom}, {u, vb}, options.color}});
      for (auto index : {0U, 1U, 2U, 0U, 2U, 3U})
        packet->indices_.push_back(base + index);
    }
    pen_x += placement.advance_x;
    pen_y += placement.advance_y;
    if (std::abs(pen_x) > 65536 || std::abs(pen_y) > 65536)
      return {TextError::Capacity, {}};
  }
  packet->advance_x_ = pen_x;
  if (!packet->indices_.empty()) {
    packet->commands_.push_back({static_cast<std::int32_t>(options.clip.x),
                                 static_cast<std::int32_t>(options.clip.y), options.clip.width,
                                 options.clip.height, options.texture_id,
                                 static_cast<std::uint32_t>(packet->indices_.size()), 0, 0});
    packet->upload_[0] = {options.texture_id,
                          packet->width_,
                          packet->height_,
                          packet->width_ * 4,
                          packet->pixels_,
                          false,
                          true};
  }
  return {TextError::None, std::move(packet)};
}
ResolvedTextElement ResolveTextElement(const UIDocument &document, UIElementId id,
                                       const ElementOptions &options) {
  const auto *element = document.Find(id);
  if (!element ||
      (element->kind != UIElementKind::Label && element->kind != UIElementKind::Button) ||
      !std::isfinite(options.pixels_per_unit) || options.pixels_per_unit < 0.25F ||
      options.pixels_per_unit > 8)
    return {TextError::InvalidOptions};
  if (!document.Enabled())
    return {};
  auto clip = document.LogicalViewport();
  if (!RectValid(clip) || !RectValid(element->bounds))
    return {TextError::InvalidOptions};
  const auto *ancestor = element;
  for (unsigned depth = 0; ancestor; ++depth) {
    if (depth >= 256 || !RectValid(ancestor->bounds))
      return {TextError::InvalidOptions};
    if (!ancestor->enabled)
      return {};
    const auto right = (std::min)(clip.x + clip.width, ancestor->bounds.x + ancestor->bounds.width);
    const auto bottom =
        (std::min)(clip.y + clip.height, ancestor->bounds.y + ancestor->bounds.height);
    clip.x = (std::max)(clip.x, ancestor->bounds.x);
    clip.y = (std::max)(clip.y, ancestor->bounds.y);
    clip.width = (std::max)(0.0F, right - clip.x);
    clip.height = (std::max)(0.0F, bottom - clip.y);
    if (!ancestor->parent)
      break;
    ancestor = document.Find(ancestor->parent);
    if (!ancestor)
      return {TextError::InvalidOptions};
  }
  const double scale = options.pixels_per_unit;
  const auto x = std::ceil(static_cast<double>(clip.x) * scale),
             y = std::ceil(static_cast<double>(clip.y) * scale);
  const auto right = std::floor(static_cast<double>(clip.x + clip.width) * scale);
  const auto bottom = std::floor(static_cast<double>(clip.y + clip.height) * scale);
  if (right <= x || bottom <= y)
    return {};
  const auto height = std::round(static_cast<double>(options.run.pixel_height) * scale);
  if (x < 0 || y < 0 || right > 16384 || bottom > 16384 || height < 8 || height > 128)
    return {TextError::InvalidOptions};
  auto run = options.run;
  run.pixel_height = static_cast<std::uint32_t>(height);
  run.baseline_x = element->bounds.x * options.pixels_per_unit;
  run.baseline_y = element->bounds.y * options.pixels_per_unit + static_cast<float>(height);
  run.clip = {static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y),
              static_cast<std::uint32_t>(right - x), static_cast<std::uint32_t>(bottom - y)};
  return {TextError::None, std::move(run), element->bounds.width * options.pixels_per_unit};
}
BuildResult Font::BuildElement(const UIDocument &document, UIElementId id,
                               const ElementOptions &options) {
  auto resolved = ResolveTextElement(document, id, options);
  if (resolved.error != TextError::None)
    return {resolved.error, {}};
  if (!resolved.run)
    return {TextError::None, std::unique_ptr<TextPacket>(new TextPacket())};
  return Build(document.Find(id)->text, *resolved.run);
}
} // namespace nexora::runtime::text
