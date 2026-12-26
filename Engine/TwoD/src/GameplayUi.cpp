#include "Nexora/TwoD/GameplayUi.h"
#include "nexora/nexora.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <unordered_set>

namespace nexora::twod {
namespace {
constexpr int Ok = NEXORA_GAMEPLAY_OK, Invalid = NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT,
              Missing = NEXORA_GAMEPLAY_ERROR_UNSUPPORTED,
              Lifecycle = NEXORA_GAMEPLAY_ERROR_LIFECYCLE;
bool Finite(float f) { return std::isfinite(f) && std::abs(f) <= 1e6F; }
bool Rect(NexoraUiRect r) {
  return Finite(r.x) && Finite(r.y) && Finite(r.width) && Finite(r.height) && r.width >= 0 &&
         r.height >= 0;
}
bool Inside(NexoraUiRect r, float x, float y) {
  return x >= r.x && y >= r.y && x < r.x + r.width && y < r.y + r.height;
}
bool Decode(const char *bytes, std::uint32_t length, std::vector<std::uint32_t> &out) {
  if ((!bytes && length) || length > 65536)
    return false;
  for (std::uint32_t i = 0; i < length;) {
    const auto first = static_cast<unsigned char>(bytes[i++]);
    unsigned count = 0;
    std::uint32_t cp = first, minimum = 0;
    if (first >= 0xC2 && first <= 0xDF) {
      count = 1;
      cp &= 31;
      minimum = 0x80;
    } else if (first >= 0xE0 && first <= 0xEF) {
      count = 2;
      cp &= 15;
      minimum = 0x800;
    } else if (first >= 0xF0 && first <= 0xF4) {
      count = 3;
      cp &= 7;
      minimum = 0x10000;
    } else if (first >= 0x80 || first == 0)
      return false;
    if (count > length - i)
      return false;
    for (unsigned n = 0; n < count; ++n) {
      const auto b = static_cast<unsigned char>(bytes[i++]);
      if ((b & 0xC0) != 0x80)
        return false;
      cp = (cp << 6) | (b & 63);
    }
    if (cp < minimum || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
      return false;
    out.push_back(cp);
  }
  return true;
}
const GameplayUiGlyph *Glyph(const GameplayUiFont &font, std::uint32_t cp) {
  const auto found =
      std::lower_bound(font.glyphs.begin(), font.glyphs.end(), cp,
                       [](const auto &g, auto value) { return g.codepoint < value; });
  return found != font.glyphs.end() && found->codepoint == cp ? &*found : nullptr;
}
// Use the same advances as Text. Keep opening punctuation with the next
// glyph and closing punctuation with the previous one where the width permits.
bool BreakBetween(char32_t left, char32_t right) {
  constexpr std::u32string_view opening = U"([<{“‘（［｛〈《「『【〔";
  constexpr std::u32string_view closing =
      U")]}>.,!?:;%”’、。！？：；，．）］｝〉》」』】〕ーぁぃぅぇぉっゃゅょァィゥェォッャュョ";
  if (opening.find(left) != opening.npos || closing.find(right) != closing.npos ||
      (right >= 0x300 && right <= 0x36f) || right == 0x3099 || right == 0x309a)
    return false;
  return left == ' ' || left == '-' || left >= 0x3000 || right >= 0x3000;
}
std::vector<std::uint32_t> Wrap(const GameplayUiFont &font, float scale, float width,
                                const std::vector<std::uint32_t> &cp) {
  std::vector<std::uint32_t> result;
  std::size_t start = 0;
  while (start < cp.size()) {
    float used = 0;
    auto i = start, last = start;
    for (; i < cp.size() && cp[i] != '\n'; ++i) {
      if (i > start && BreakBetween(cp[i - 1], cp[i]))
        last = i;
      used += Glyph(font, cp[i])->advance * scale;
      if (i > start && used > width)
        break;
    }
    const bool overflow = i < cp.size() && cp[i] != '\n';
    const auto stop = overflow && last > start ? last : i;
    result.insert(result.end(), cp.begin() + start, cp.begin() + stop);
    if (stop == cp.size())
      break;
    result.push_back('\n');
    start = stop + (overflow ? 0 : 1);
    if (overflow)
      while (start < cp.size() && cp[start] == ' ')
        ++start;
  }
  return result;
}
} // namespace
Nexora::Presentation::UiDrawData GameplayUiFrame::DrawData() const noexcept {
  return {vertices, std::as_bytes(std::span(indices)), commands, uploads, true, {}};
}
void GameplayUiFrame::ToPixels(float dpi, uint32_t width, uint32_t height) {
  if (!std::isfinite(dpi) || dpi <= 0 || !width || !height)
    throw std::invalid_argument("invalid UI pixel extent");
  for (auto &v : vertices) {
    v.position[0] *= dpi;
    v.position[1] *= dpi;
  }
  for (auto &v : commands) {
    const auto left = std::clamp(std::floor(double(v.clipX) * dpi), 0., double(width));
    const auto top = std::clamp(std::floor(double(v.clipY) * dpi), 0., double(height));
    const auto right =
        std::clamp(std::ceil((double(v.clipX) + v.clipWidth) * dpi), left, double(width));
    const auto bottom =
        std::clamp(std::ceil((double(v.clipY) + v.clipHeight) * dpi), top, double(height));
    v.clipX = int32_t(left);
    v.clipY = int32_t(top);
    v.clipWidth = uint32_t(right - left);
    v.clipHeight = uint32_t(bottom - top);
  }
}
struct GameplayUi::State final {
  std::thread::id thread{std::this_thread::get_id()};
  GameplayUiInput input{};
  bool open{}, ready{};
  float width{}, height{};
  std::uint64_t focus{}, pressed{};
  std::vector<std::uint64_t> previous, current, focusable;
  std::vector<std::shared_ptr<const GameplayUiFont>> fonts;
  std::shared_ptr<const GameplayUiFont> white;
  GameplayUiFrame frame;
  std::unordered_map<std::uint64_t, std::shared_ptr<const GameplayUiImage>> images;
  std::unordered_set<std::uint64_t> used_image_ids, used_font_ids;
  std::uint64_t next_texture{UINT64_MAX - 3};
  struct Retired {
    std::uint64_t texture;
    std::weak_ptr<const void> owner;
  };
  std::vector<Retired> retired;
  std::uint64_t next_image{1};
  std::size_t image_bytes{};
  std::uint64_t AllocateTexture() {
    while (next_texture >= UINT64_MAX - 65535) {
      const auto id = next_texture--;
      if (id != white->texture_id && !used_image_ids.contains(id) && !used_font_ids.contains(id))
        return id;
    }
    return 0;
  }
  std::size_t FontCount() const {
    return std::count_if(fonts.begin(), fonts.end(), [](const auto &p) { return bool(p); });
  }
  static int RegisterAutoFont(void *ctx, const NexoraUiFontV1 *in, std::uint64_t *out) noexcept {
    return Call(ctx, [&](State &s) {
      if (s.open)
        return Lifecycle;
      if (!in || !out || in->struct_size < sizeof(*in))
        return Invalid;
      const auto previousTexture = s.next_texture;
      auto descriptor = *in;
      if (!descriptor.texture_id) {
        descriptor.texture_id = s.AllocateTexture();
        if (!descriptor.texture_id)
          return Missing;
      }
      const auto result = Register(ctx, &descriptor, out);
      if (result != Ok)
        s.next_texture = previousTexture;
      return result;
    });
  }
  static int RemoveFont(void *ctx, std::uint64_t handle) noexcept {
    return Call(ctx, [&](State &s) {
      if (s.open)
        return Lifecycle;
      if (!handle || handle > s.fonts.size() || !s.fonts[static_cast<std::size_t>(handle - 1)])
        return Missing;
      auto &font = s.fonts[static_cast<std::size_t>(handle - 1)];
      s.retired.push_back({font->texture_id, font});
      font.reset();
      return Ok;
    });
  }
  static int RegisterImage(void *ctx, const NexoraUiImageV1 *in, std::uint64_t *out) noexcept {
    return Call(ctx, [&](State &s) {
      if (s.open)
        return Lifecycle;
      if (!in || !out || in->struct_size < sizeof(*in) || in->reserved ||
          in->texture_id >= UINT64_MAX - 1 || in->texture_id == s.white->texture_id || !in->width ||
          !in->height || in->width > 4096 || in->height > 4096 || !in->rgba ||
          in->rgba_length != std::uint64_t(in->width) * in->height * 4 ||
          in->rgba_length > 16 * 1024 * 1024 || s.used_image_ids.contains(in->texture_id))
        return Invalid;
      if (s.used_font_ids.contains(in->texture_id))
        return Invalid;
      if (s.images.size() >= 128 || s.next_image > 65536 ||
          in->rgba_length > 64 * 1024 * 1024 - s.image_bytes)
        return Missing;
      auto image = std::make_shared<GameplayUiImage>();
      image->texture_id = in->texture_id ? in->texture_id : s.AllocateTexture();
      if (!image->texture_id)
        return Missing;
      image->width = in->width;
      image->height = in->height;
      const auto *bytes = reinterpret_cast<const std::byte *>(in->rgba);
      image->rgba.assign(bytes, bytes + static_cast<std::size_t>(in->rgba_length));
      // Reserve ID first. Allocation failure can consume the ID but cannot publish a partial
      // handle.
      s.used_image_ids.insert(image->texture_id);
      const auto handle = s.next_image;
      s.images.emplace(handle, std::move(image));
      ++s.next_image;
      s.image_bytes += static_cast<std::size_t>(in->rgba_length);
      *out = handle;
      return Ok;
    });
  }
  static int RemoveImage(void *ctx, std::uint64_t handle) noexcept {
    return Call(ctx, [&](State &s) {
      if (s.open)
        return Lifecycle;
      const auto it = s.images.find(handle);
      if (it == s.images.end())
        return Missing;
      s.retired.push_back({it->second->texture_id, it->second});
      s.image_bytes -= it->second->rgba.size();
      s.images.erase(it);
      return Ok;
    });
  }
  int ImageDescriptor(const NexoraUiImageDrawV1 *in) const {
    if (!in || in->struct_size < sizeof(*in) || !Rect(in->source) || !Rect(in->destination) ||
        !Rect(in->clip))
      return Invalid;
    const auto it = images.find(in->image);
    if (it == images.end())
      return Missing;
    const auto &source = in->source;
    if (source.x < 0 || source.y < 0 || source.x + source.width > it->second->width ||
        source.y + source.height > it->second->height)
      return Invalid;
    return Ok;
  }
  void ImageQuad(const NexoraUiImageDrawV1 &in) {
    const auto &image = images.at(in.image);
    // Keep only resources actually referenced by this frame alive.
    if (std::find(frame.image_owners.begin(), frame.image_owners.end(), image) ==
        frame.image_owners.end())
      frame.image_owners.push_back(image);
    Quad(in.destination, in.clip, image->texture_id, in.rgba, in.source.x / image->width,
         in.source.y / image->height, (in.source.x + in.source.width) / image->width,
         (in.source.y + in.source.height) / image->height);
  }
  static int Image(void *ctx, const NexoraUiImageDrawV1 *in) noexcept {
    return Call(ctx, [&](State &s) {
      if (!s.open)
        return Lifecycle;
      const auto result = s.ImageDescriptor(in);
      if (result)
        return result;
      if (!s.Budget(1))
        return Missing;
      if (in->source.width > 0 && in->source.height > 0)
        s.ImageQuad(*in);
      return Ok;
    });
  }
  static bool Insets(NexoraUiInsets in) {
    return Finite(in.left) && Finite(in.top) && Finite(in.right) && Finite(in.bottom) &&
           in.left >= 0 && in.top >= 0 && in.right >= 0 && in.bottom >= 0;
  }
  static int NineSlice(void *ctx, const NexoraUiImageDrawV1 *in, NexoraUiInsets src,
                       NexoraUiInsets dst) noexcept {
    return Call(ctx, [&](State &s) {
      if (!s.open)
        return Lifecycle;
      const auto result = s.ImageDescriptor(in);
      if (result)
        return result;
      if (!Insets(src) || !Insets(dst) || src.left + src.right > in->source.width ||
          src.top + src.bottom > in->source.height)
        return Invalid;
      if (!s.Budget(9))
        return Missing;
      if (!in->source.width || !in->source.height)
        return Ok;
      const auto fit = [](float &a, float &b, float extent) {
        if (a + b > extent) {
          const auto scale = extent / (a + b);
          a *= scale;
          b *= scale;
        }
      };
      fit(dst.left, dst.right, in->destination.width);
      fit(dst.top, dst.bottom, in->destination.height);
      const float sx[]{in->source.x, in->source.x + src.left,
                       in->source.x + in->source.width - src.right,
                       in->source.x + in->source.width};
      const float sy[]{in->source.y, in->source.y + src.top,
                       in->source.y + in->source.height - src.bottom,
                       in->source.y + in->source.height};
      const float dx[]{in->destination.x, in->destination.x + dst.left,
                       in->destination.x + in->destination.width - dst.right,
                       in->destination.x + in->destination.width};
      const float dy[]{in->destination.y, in->destination.y + dst.top,
                       in->destination.y + in->destination.height - dst.bottom,
                       in->destination.y + in->destination.height};
      for (unsigned y = 0; y < 3; ++y)
        for (unsigned x = 0; x < 3; ++x) {
          auto piece = *in;
          piece.source = {sx[x], sy[y], sx[x + 1] - sx[x], sy[y + 1] - sy[y]};
          piece.destination = {dx[x], dy[y], dx[x + 1] - dx[x], dy[y + 1] - dy[y]};
          if (piece.source.width && piece.source.height)
            s.ImageQuad(piece);
        }
      return Ok;
    });
  }
  static int InteractState(State &s, std::uint64_t id, NexoraUiRect rect, std::uint32_t enabled,
                           std::uint32_t *out) {
    if (!s.open)
      return Lifecycle;
    if (!Rect(rect) || !id || !out || enabled > 1 || s.current.size() >= 4096 ||
        std::find(s.current.begin(), s.current.end(), id) != s.current.end())
      return Invalid;
    s.current.push_back(id);
    // Off-screen and empty controls cannot be clicked or take controller focus.
    enabled = enabled && rect.width > 0 && rect.height > 0 && rect.x < s.width &&
              rect.y < s.height && rect.x + rect.width > 0 && rect.y + rect.height > 0;
    if (enabled)
      s.focusable.push_back(id);
    std::uint32_t flags = 0;
    if (enabled && s.input.focused) {
      const bool hovered = Inside(rect, s.input.pointer_x, s.input.pointer_y) &&
                           Inside({0, 0, s.width, s.height}, s.input.pointer_x, s.input.pointer_y);
      if (hovered)
        flags |= NEXORA_UI_HOVERED;
      if (hovered && s.input.pointer_pressed) {
        s.focus = id;
        s.pressed = id;
      }
      if (!s.focus)
        s.focus = id;
      if (s.focus == id)
        flags |= NEXORA_UI_FOCUSED;
      if ((s.input.pointer_released && s.pressed == id && hovered) ||
          (s.input.activate && s.focus == id))
        flags |= NEXORA_UI_ACTIVATED;
      if (s.input.cancel && s.focus == id)
        flags |= NEXORA_UI_CANCELLED;
    }
    *out = flags;
    return Ok;
  }
  static int Interact(void *ctx, std::uint64_t id, NexoraUiRect rect, std::uint32_t enabled,
                      std::uint32_t *out) noexcept {
    return Call(ctx, [&](State &s) { return InteractState(s, id, rect, enabled, out); });
  }
  static int GetGlyph(void *ctx, std::uint64_t handle, std::uint32_t cp,
                      NexoraUiGlyph *out) noexcept {
    return Call(ctx, [&](State &s) {
      if (!out || !cp || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
        return Invalid;
      if (!handle || handle > s.fonts.size() || !s.fonts[static_cast<std::size_t>(handle - 1)])
        return Missing;
      const auto *g = Glyph(*s.fonts[static_cast<std::size_t>(handle - 1)], cp);
      if (!g)
        return Missing;
      *out = {g->codepoint, g->advance, g->x,  g->y,  g->width,
              g->height,    g->u0,      g->v0, g->u1, g->v1};
      return Ok;
    });
  }

  template <class Fn> static int Call(void *context, Fn &&fn) noexcept {
    if (!context)
      return Invalid;
    auto &s = *static_cast<State *>(context);
    if (s.thread != std::this_thread::get_id())
      return Lifecycle;
    try {
      return fn(s);
    } catch (...) {
      return Lifecycle;
    }
  }
  bool Budget(std::size_t quads) const {
    return quads <= 65536 && frame.vertices.size() / 4 <= 65536 - quads;
  }
  void Quad(NexoraUiRect r, NexoraUiRect clip, std::uint64_t texture, std::uint32_t color,
            float u0 = 0.5F, float v0 = 0.5F, float u1 = 0.5F, float v1 = 0.5F) {
    const float left = std::max(0.F, clip.x), top = std::max(0.F, clip.y);
    const float right = std::min(width, clip.x + clip.width),
                bottom = std::min(height, clip.y + clip.height);
    if (right <= left || bottom <= top || r.width == 0 || r.height == 0)
      return;
    const auto base = static_cast<std::uint32_t>(frame.vertices.size());
    const auto offset = static_cast<std::uint32_t>(frame.indices.size());
    frame.vertices.push_back({{r.x, r.y}, {u0, v0}, color});
    frame.vertices.push_back({{r.x + r.width, r.y}, {u1, v0}, color});
    frame.vertices.push_back({{r.x + r.width, r.y + r.height}, {u1, v1}, color});
    frame.vertices.push_back({{r.x, r.y + r.height}, {u0, v1}, color});
    for (auto index : {0u, 1u, 2u, 0u, 2u, 3u})
      frame.indices.push_back(base + index);
    const auto x = static_cast<std::int32_t>(std::floor(left)),
               y = static_cast<std::int32_t>(std::floor(top));
    frame.commands.push_back({x, y, static_cast<std::uint32_t>(std::ceil(right) - x),
                              static_cast<std::uint32_t>(std::ceil(bottom) - y), texture, 6, offset,
                              0, 0, 0});
  }
  int ValidateText(std::uint64_t handle, float size, NexoraUiRect rect, const char *text,
                   std::uint32_t length, std::vector<std::uint32_t> &cp) const {
    if (!Rect(rect) || !Finite(size) || size <= 0 || size > 1024 || !Decode(text, length, cp))
      return Invalid;
    if (!handle || handle > fonts.size() || !fonts[static_cast<std::size_t>(handle - 1)])
      return Missing;
    if (!Budget(cp.size() + 1))
      return Missing;
    const auto &font = *fonts[static_cast<std::size_t>(handle - 1)];
    for (auto code : cp)
      if (code != '\n' && !Glyph(font, code))
        return Missing;
    return Ok;
  }
  void Text(std::uint64_t handle, float size, NexoraUiRect rect,
            const std::vector<std::uint32_t> &cp, std::uint32_t color) {
    const auto &font = *fonts[static_cast<std::size_t>(handle - 1)];
    const float scale = size / font.pixel_size;
    float x = rect.x, y = rect.y;
    const bool multiline = rect.height >= 2 * font.line_height * scale;
    const auto wrapped =
        multiline ? Wrap(font, scale, rect.width, cp) : std::vector<std::uint32_t>{};
    for (auto code : multiline ? wrapped : cp) {
      if (code == '\n') {
        x = rect.x;
        y += font.line_height * scale;
        continue;
      }
      const auto &g = *Glyph(font, code);
      Quad({x + g.x * scale, y + g.y * scale, g.width * scale, g.height * scale}, rect,
           font.texture_id, color, g.u0, g.v0, g.u1, g.v1);
      x += g.advance * scale;
    }
  }
  static int Begin(void *ctx, float w, float h) noexcept {
    return Call(ctx, [&](State &s) {
      if (s.open)
        return Lifecycle;
      if (!Finite(w) || !Finite(h) || w <= 0 || h <= 0 || w > 16384 || h > 16384)
        return Invalid;
      s.frame = {};
      s.current.clear();
      s.focusable.clear();
      s.width = w;
      s.height = h;
      s.open = true;
      s.ready = false;
      if (s.input.focused && s.input.navigate && !s.previous.empty()) {
        const auto it = std::find(s.previous.begin(), s.previous.end(), s.focus);
        const auto count = static_cast<std::ptrdiff_t>(s.previous.size());
        const auto index =
            it == s.previous.end() ? (s.input.navigate > 0 ? -1 : 0) : it - s.previous.begin();
        s.focus = s.previous[static_cast<std::size_t>((index + s.input.navigate + count) % count)];
      }
      return Ok;
    });
  }
  static int Panel(void *ctx, NexoraUiRect rect, std::uint32_t color) noexcept {
    return Call(ctx, [&](State &s) {
      if (!s.open)
        return Lifecycle;
      if (!Rect(rect))
        return Invalid;
      if (!s.Budget(1))
        return Missing;
      s.Quad(rect, rect, s.white->texture_id, color);
      return Ok;
    });
  }
  static int Label(void *ctx, std::uint64_t font, float size, NexoraUiRect rect, const char *text,
                   std::uint32_t length, std::uint32_t color) noexcept {
    return Call(ctx, [&](State &s) {
      if (!s.open)
        return Lifecycle;
      std::vector<std::uint32_t> cp;
      const int result = s.ValidateText(font, size, rect, text, length, cp);
      if (result)
        return result;
      s.Text(font, size, rect, cp, color);
      return Ok;
    });
  }
  static int Button(void *ctx, std::uint64_t id, NexoraUiRect rect, const char *text,
                    std::uint32_t length, std::uint64_t font, float size, std::uint32_t enabled,
                    std::uint32_t *out) noexcept {
    return Call(ctx, [&](State &s) {
      if (!s.open)
        return Lifecycle;
      if (!id || !out || enabled > 1 || s.current.size() >= 4096 ||
          std::find(s.current.begin(), s.current.end(), id) != s.current.end())
        return Invalid;
      std::vector<std::uint32_t> cp;
      const int result = s.ValidateText(font, size, rect, text, length, cp);
      if (result)
        return result;
      std::uint32_t flags = 0;
      const auto interaction = InteractState(s, id, rect, enabled, &flags);
      if (interaction)
        return interaction;
      s.Quad(rect, rect, s.white->texture_id,
             enabled ? (flags & NEXORA_UI_FOCUSED ? 0xff806040u : 0xff302820u) : 0xff202020u);
      s.Text(font, size, rect, cp, enabled ? 0xffffffffu : 0xff808080u);
      *out = flags;
      return Ok;
    });
  }
  static int End(void *ctx) noexcept {
    return Call(ctx, [](State &s) {
      if (!s.open)
        return Lifecycle;
      for (const auto &font : s.fonts)
        if (font)
          s.frame.font_owners.push_back(font);
      s.frame.font_owners.push_back(s.white);
      for (const auto &image : s.frame.image_owners)
        s.frame.uploads.push_back({image->texture_id, image->width, image->height, image->width * 4,
                                   image->rgba, false, true});
      for (const auto &font : s.frame.font_owners)
        s.frame.uploads.push_back({font->texture_id, font->width, font->height, font->width * 4,
                                   font->rgba, false, true});
      s.previous = s.focusable;
      if (std::find(s.focusable.begin(), s.focusable.end(), s.focus) == s.focusable.end())
        s.focus = 0;
      if (s.input.pointer_released || !s.input.focused)
        s.pressed = 0;
      s.open = false;
      s.ready = true;
      // Events belong to one UI frame even if a module begins another frame.
      s.input.pointer_pressed = s.input.pointer_released = s.input.activate = s.input.cancel =
          false;
      s.input.navigate = 0;
      return Ok;
    });
  }
  static int Font(void *ctx, std::uint32_t index, std::uint64_t *out) noexcept {
    return Call(ctx, [&](State &s) {
      if (!out)
        return Invalid;
      for (std::size_t i = 0; i < s.fonts.size(); ++i) {
        if (s.fonts[i] && index-- == 0) {
          *out = i + 1;
          return Ok;
        }
      }
      return Missing;
    });
  }
  static int HasGlyph(void *ctx, std::uint64_t font, std::uint32_t cp,
                      std::uint32_t *out) noexcept {
    return Call(ctx, [&](State &s) {
      if (!out || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
        return Invalid;
      if (!font || font > s.fonts.size() || !s.fonts[static_cast<std::size_t>(font - 1)])
        return Missing;
      *out = Glyph(*s.fonts[static_cast<std::size_t>(font - 1)], cp) ? 1u : 0u;
      return Ok;
    });
  }
  bool AddFont(GameplayUiFont font) {
    if (thread != std::this_thread::get_id() || open || FontCount() >= 32 ||
        fonts.size() >= 65536 || !font.texture_id || font.texture_id >= UINT64_MAX - 1 ||
        font.texture_id == white->texture_id || font.width == 0 || font.height == 0 ||
        font.width > 4096 || font.height > 4096 ||
        font.rgba.size() != std::size_t(font.width) * font.height * 4 ||
        font.rgba.size() > 16 * 1024 * 1024 || !Finite(font.pixel_size) || font.pixel_size < 1 ||
        !Finite(font.line_height) || font.line_height <= 0 || font.glyphs.size() > 65536)
      return false;
    if (used_image_ids.contains(font.texture_id))
      return false;
    if (used_font_ids.contains(font.texture_id))
      return false;
    std::sort(font.glyphs.begin(), font.glyphs.end(),
              [](const auto &a, const auto &b) { return a.codepoint < b.codepoint; });
    std::uint32_t previousCodepoint = UINT32_MAX;
    for (const auto &g : font.glyphs) {
      if (!g.codepoint || g.codepoint > 0x10FFFF ||
          (g.codepoint >= 0xD800 && g.codepoint <= 0xDFFF) || previousCodepoint == g.codepoint ||
          !Finite(g.advance) || g.advance < 0 || !Finite(g.x) || !Finite(g.y) || !Finite(g.width) ||
          !Finite(g.height) || g.width < 0 || g.height < 0 || !std::isfinite(g.u0) ||
          !std::isfinite(g.v0) || !std::isfinite(g.u1) || !std::isfinite(g.v1) || g.u0 < 0 ||
          g.v0 < 0 || g.u1 > 1 || g.v1 > 1 || g.u0 > g.u1 || g.v0 > g.v1)
        return false;
      previousCodepoint = g.codepoint;
    }
    auto owner = std::make_shared<const GameplayUiFont>(std::move(font));
    used_font_ids.insert(owner->texture_id);
    fonts.push_back(std::move(owner));
    return true;
  }
  static int Register(void *ctx, const NexoraUiFontV1 *in, std::uint64_t *out) noexcept {
    return Call(ctx, [&](State &s) {
      if (!in || !out || in->struct_size < sizeof(*in) || in->reserved || in->reserved2 ||
          !in->width || !in->height || in->width > 4096 || in->height > 4096 ||
          in->rgba_length != std::uint64_t(in->width) * in->height * 4 ||
          in->rgba_length > 16 * 1024 * 1024 || !in->rgba || in->glyph_count > 65536 ||
          (!in->glyphs && in->glyph_count))
        return Invalid;
      if (s.open)
        return Lifecycle;
      if (s.FontCount() >= 32 || s.fonts.size() >= 65536)
        return Missing;
      GameplayUiFont font;
      font.texture_id = in->texture_id;
      font.width = in->width;
      font.height = in->height;
      font.pixel_size = in->pixel_size;
      font.line_height = in->line_height;
      const auto bytes = reinterpret_cast<const std::byte *>(in->rgba);
      font.rgba.assign(bytes, bytes + static_cast<std::size_t>(in->rgba_length));
      font.glyphs.reserve(in->glyph_count);
      for (std::uint32_t i = 0; i < in->glyph_count; ++i) {
        const auto &g = in->glyphs[i];
        font.glyphs.push_back(
            {g.codepoint, g.advance, g.x, g.y, g.width, g.height, g.u0, g.v0, g.u1, g.v1});
      }
      if (!s.AddFont(std::move(font)))
        return Invalid;
      *out = static_cast<std::uint64_t>(s.fonts.size());
      return Ok;
    });
  }
};
GameplayUi::GameplayUi(std::uint64_t white_texture_id) : state_(std::make_unique<State>()) {
  if (!white_texture_id || white_texture_id >= UINT64_MAX - 1)
    throw std::invalid_argument("UI texture ID");
  auto font = std::make_shared<GameplayUiFont>();
  font->texture_id = white_texture_id;
  font->width = font->height = 1;
  font->rgba.assign(4, std::byte{255});
  state_->white = std::move(font);
}
GameplayUi::~GameplayUi() = default;
GameplayUi::GameplayUi(std::unique_ptr<State> state) noexcept : state_(std::move(state)) {}
std::unique_ptr<GameplayUi> GameplayUi::ForkForReload() const {
  if (!ReloadReady())
    return {};
  return std::unique_ptr<GameplayUi>(new GameplayUi(std::make_unique<State>(*state_)));
}
bool GameplayUi::ReloadReady() const noexcept {
  return state_->thread == std::this_thread::get_id() && !state_->open;
}
bool GameplayUi::SwapReloadState(GameplayUi &branch) noexcept {
  if (state_->thread != std::this_thread::get_id() ||
      branch.state_->thread != std::this_thread::get_id() || state_->open || branch.state_->open ||
      state_->white != branch.state_->white)
    return false;
  state_.swap(branch.state_);
  return true;
}
int32_t GameplayUi::GetApi(NexoraGameplayUiApiV1 *out) noexcept {
  return State::Call(state_.get(), [&](State &) {
    if (!out)
      return Invalid;
    if (out->struct_size < sizeof(*out))
      return Missing;
    *out = {sizeof(*out),  1,          state_.get(), State::Begin,    State::Panel,   State::Label,
            State::Button, State::End, State::Font,  State::HasGlyph, State::Register};
    return Ok;
  });
}
int32_t GameplayUi::GetDrawApi(NexoraGameplayUiDrawApiV1 *out) noexcept {
  return State::Call(state_.get(), [&](State &) {
    if (!out)
      return Invalid;
    if (out->struct_size < sizeof(*out) || out->abi_version != 1)
      return Missing;
    *out = {sizeof(*out),       1,
            state_.get(),       State::RegisterImage,
            State::RemoveImage, State::Image,
            State::NineSlice,   State::Interact,
            State::GetGlyph,    State::RegisterAutoFont,
            State::RemoveFont};
    return Ok;
  });
}
std::vector<std::uint64_t> GameplayUi::CollectRetiredTextures() {
  if (state_->thread != std::this_thread::get_id() || state_->open)
    throw std::logic_error("UI retirement lifecycle");
  std::vector<std::uint64_t> out;
  for (const auto &entry : state_->retired)
    if (entry.owner.expired())
      out.push_back(entry.texture);
  std::erase_if(state_->retired, [](const auto &entry) { return entry.owner.expired(); });
  return out;
}
bool GameplayUi::RegisterFont(GameplayUiFont font) { return state_->AddFont(std::move(font)); }
void GameplayUi::BeginInput(GameplayUiInput input) {
  auto &s = *state_;
  if (s.thread != std::this_thread::get_id() || s.open)
    throw std::logic_error("UI input lifecycle");
  if (!Finite(input.pointer_x) || !Finite(input.pointer_y) || input.navigate < -1 ||
      input.navigate > 1)
    throw std::invalid_argument("UI input");
  s.input = input;
  s.ready = false;
  s.frame = {};
  if (!input.focused) {
    s.focus = 0;
    s.pressed = 0;
  }
}
void GameplayUi::CancelFrame() {
  auto &s = *state_;
  if (s.thread != std::this_thread::get_id())
    throw std::logic_error("UI owner thread");
  s.open = s.ready = false;
  s.focus = s.pressed = 0;
  s.frame = {};
  s.previous.clear();
  s.current.clear();
  s.focusable.clear();
  s.input = {};
}
GameplayUiFrame GameplayUi::Frame() const {
  if (state_->thread != std::this_thread::get_id())
    throw std::logic_error("UI owner thread");
  return state_->ready ? state_->frame : GameplayUiFrame{};
}
} // namespace nexora::twod
