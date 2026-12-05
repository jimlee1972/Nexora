#include "Nexora/RuntimeTextLayout/Paragraph.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <numeric>
#include <unicode/ubidi.h>
#include <unicode/ubrk.h>
#include <unicode/uchar.h>
#include <unicode/uscript.h>
#include <unicode/ustring.h>
#include <unicode/utf16.h>
#include <unicode/uversion.h>

namespace nexora::runtime::text::layout {
namespace {
using Bidi = std::unique_ptr<UBiDi, decltype(&ubidi_close)>;
using Breaks = std::unique_ptr<UBreakIterator, decltype(&ubrk_close)>;
bool Hard(UChar32 cp) { return cp == 10; }
bool Strong(UScriptCode script) { return script != USCRIPT_COMMON && script != USCRIPT_INHERITED; }
bool Options(const ParagraphOptions &o) {
  const auto letter = [](unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
  };
  return o.pixel_height >= 8 && o.pixel_height <= 128 && std::isfinite(o.maximum_width) &&
         o.maximum_width >= 1 && o.maximum_width <= 16384 && std::isfinite(o.line_height) &&
         o.line_height >= o.pixel_height && o.line_height <= 512 && std::isfinite(o.origin_x) &&
         std::isfinite(o.origin_y) && std::abs(o.origin_x) + o.maximum_width <= 1000000 &&
         std::abs(o.origin_y) + o.maximum_lines * o.line_height + o.pixel_height <= 1000000 &&
         o.direction <= ParagraphDirection::RightToLeft && o.alignment <= Alignment::Center &&
         !o.language.empty() && o.language.size() <= 35 &&
         std::ranges::all_of(
             o.language,
             [&](unsigned char c) { return letter(c) || (c >= '0' && c <= '9') || c == '-'; }) &&
         o.clip.width && o.clip.height && o.clip.x <= 16384 && o.clip.y <= 16384 &&
         o.clip.width <= 16384 - o.clip.x && o.clip.height <= 16384 - o.clip.y && o.maximum_lines &&
         o.maximum_lines <= 64 && o.maximum_runs && o.maximum_runs <= 128 &&
         o.maximum_atlas_bytes && o.maximum_atlas_bytes <= 64U * 1024U * 1024U &&
         o.maximum_shape_work && o.maximum_shape_work <= 8388608 && o.texture_id_base &&
         o.texture_id_base <= UINT64_MAX - 2 - o.maximum_runs;
}
struct Cluster final {
  std::int32_t begin{}, end{};
  UScriptCode script{USCRIPT_COMMON};
};
struct Run final {
  std::int32_t begin{}, end{};
  std::uint32_t font{};
  std::string script;
  bool rtl{};
  float width{};
};
struct Measured final {
  std::vector<Run> runs;
  double width{};
};
} // namespace
std::array<std::uint8_t, 4> LayoutLibraryVersion() noexcept {
  std::array<std::uint8_t, 4> version{};
  u_getVersion(version.data());
  return version;
}
struct ParagraphLayout::Implementation final {
  std::vector<std::unique_ptr<Font>> fonts;
};
struct LayoutBuilder final {
  std::vector<std::unique_ptr<Font>> &fonts;
  std::string_view source;
  const ParagraphOptions &options;
  std::vector<UChar> text;
  std::vector<std::uint32_t> bytes;
  std::vector<Cluster> clusters;
  std::unique_ptr<ParagraphPacket> packet;
  TextError error{TextError::None};
  std::size_t work{}, atlas_bytes{};
  LayoutBuilder(std::vector<std::unique_ptr<Font>> &f, std::string_view s,
                const ParagraphOptions &o)
      : fonts(f), source(s), options(o), packet(new ParagraphPacket()) {}
  bool Charge(std::int32_t units) {
    if (units < 0 || static_cast<std::size_t>(units) > options.maximum_shape_work - work) {
      error = TextError::Capacity;
      return false;
    }
    work += static_cast<std::size_t>(units);
    return true;
  }
  bool Decode() {
    if (source.size() > MaximumTextBytes) {
      error = TextError::Capacity;
      return false;
    }
    if (source.empty()) {
      bytes = {0};
      return true;
    }
    text.resize(MaximumTextBytes + 1);
    UErrorCode status = U_ZERO_ERROR;
    std::int32_t length{};
    u_strFromUTF8(text.data(), static_cast<std::int32_t>(text.size()), &length, source.data(),
                  static_cast<std::int32_t>(source.size()), &status);
    if (U_FAILURE(status)) {
      error = TextError::InvalidUtf8;
      return false;
    }
    text.resize(static_cast<std::size_t>(length));
    bytes.assign(text.size() + 1, UINT32_MAX);
    unsigned count = 0;
    std::uint32_t byte = 0;
    for (std::int32_t at = 0; at < length;) {
      const auto begin = at;
      UChar32 cp;
      U16_NEXT(text.data(), at, length, cp);
      if (++count > 1024) {
        error = TextError::Capacity;
        return false;
      }
      if ((cp < 32 && !Hard(cp)) || (cp >= 127 && cp <= 159) || cp == 0x2028 || cp == 0x2029 ||
          u_hasBinaryProperty(cp, UCHAR_BIDI_CONTROL)) {
        error = TextError::InvalidOptions;
        return false;
      }
      bytes[begin] = byte;
      byte += cp <= 0x7f ? 1 : cp <= 0x7ff ? 2 : cp <= 0xffff ? 3 : 4;
      bytes[at] = byte;
    }
    bytes.back() = static_cast<std::uint32_t>(source.size());
    Breaks iterator(ubrk_open(UBRK_CHARACTER, "root", text.data(), length, &status), &ubrk_close);
    if (U_FAILURE(status) || !iterator) {
      error = TextError::Shape;
      return false;
    }
    auto begin = ubrk_first(iterator.get());
    for (auto end = ubrk_next(iterator.get()); end != UBRK_DONE;
         begin = end, end = ubrk_next(iterator.get())) {
      Cluster c{begin, end, USCRIPT_COMMON};
      for (auto at = begin; at < end;) {
        UChar32 cp;
        U16_NEXT(text.data(), at, end, cp);
        if (Hard(cp))
          continue;
        const auto script = uscript_getScript(cp, &status);
        if (U_FAILURE(status)) {
          error = TextError::Shape;
          return false;
        }
        if (Strong(script)) {
          if (Strong(c.script) && c.script != script) {
            error = TextError::InvalidOptions;
            return false;
          }
          c.script = script;
        }
      }
      clusters.push_back(c);
    }
    return true;
  }
  std::string_view Slice(std::int32_t begin, std::int32_t end) const {
    return source.substr(bytes[begin], bytes[end] - bytes[begin]);
  }
  bool Covers(Font &font, std::int32_t begin, std::int32_t end) const {
    for (auto at = begin; at < end;) {
      UChar32 cp;
      U16_NEXT(text.data(), at, end, cp);
      if (!u_hasBinaryProperty(cp, UCHAR_DEFAULT_IGNORABLE_CODE_POINT) &&
          !font.HasGlyph(static_cast<std::uint32_t>(cp)))
        return false;
    }
    return true;
  }
  std::optional<std::vector<Run>> Runs(UBiDi *paragraph, std::int32_t paragraph_begin,
                                       std::int32_t begin, std::int32_t end) {
    if (begin == end)
      return std::vector<Run>{};
    UErrorCode status = U_ZERO_ERROR;
    Bidi line(ubidi_openSized(end - begin, 0, &status), &ubidi_close);
    if (U_FAILURE(status) || !line) {
      error = TextError::Shape;
      return std::nullopt;
    }
    ubidi_setLine(paragraph, begin - paragraph_begin, end - paragraph_begin, line.get(), &status);
    const auto count = ubidi_countRuns(line.get(), &status);
    if (U_FAILURE(status)) {
      error = TextError::Shape;
      return std::nullopt;
    }
    std::vector<Run> result;
    for (std::int32_t i = 0; i < count; ++i) {
      std::int32_t offset{}, length{};
      const auto direction = ubidi_getVisualRun(line.get(), i, &offset, &length);
      const auto start = begin + offset, stop = start + length;
      auto first =
          std::lower_bound(clusters.begin(), clusters.end(), start,
                           [](const auto &c, std::int32_t value) { return c.begin < value; });
      auto last =
          std::lower_bound(first, clusters.end(), stop,
                           [](const auto &c, std::int32_t value) { return c.begin < value; });
      if (first == last || first->begin != start || (last - 1)->end != stop) {
        error = TextError::Shape;
        return std::nullopt;
      }
      std::vector<Cluster> items(first, last);
      UScriptCode previous = USCRIPT_COMMON;
      for (std::size_t n = 0; n < items.size(); ++n) {
        if (!Strong(items[n].script)) {
          auto next = std::find_if(items.begin() + static_cast<std::ptrdiff_t>(n + 1), items.end(),
                                   [](const auto &c) { return Strong(c.script); });
          items[n].script = Strong(previous)      ? previous
                            : next != items.end() ? next->script
                                                  : USCRIPT_LATIN;
        }
        previous = items[n].script;
      }
      std::vector<Run> logical;
      for (std::size_t n = 0; n < items.size();) {
        std::size_t next = n + 1;
        while (next < items.size() && items[next].script == items[n].script)
          ++next;
        std::size_t font = 0;
        while (font < fonts.size() && !Covers(*fonts[font], items[n].begin, items[next - 1].end))
          ++font;
        if (font == fonts.size()) {
          error = TextError::MissingGlyph;
          return std::nullopt;
        }
        const char *script = uscript_getShortName(items[n].script);
        if (!script || std::strlen(script) != 4) {
          error = TextError::Shape;
          return std::nullopt;
        }
        logical.push_back({items[n].begin, items[next - 1].end, static_cast<std::uint32_t>(font),
                           script, direction == UBIDI_RTL, 0});
        n = next;
      }
      if (direction == UBIDI_RTL)
        std::ranges::reverse(logical);
      result.insert(result.end(), std::make_move_iterator(logical.begin()),
                    std::make_move_iterator(logical.end()));
      if (result.size() > options.maximum_runs)
        return std::vector<Run>{}; // measured as over-capacity below
    }
    return result;
  }
  RunOptions RunConfig(const Run &run) const {
    RunOptions r;
    r.pixel_height = options.pixel_height;
    r.direction = run.rtl ? Direction::RightToLeft : Direction::LeftToRight;
    r.script = run.script;
    r.language = options.language;
    r.baseline_y = static_cast<float>(options.pixel_height);
    r.clip = options.clip;
    r.color = options.color;
    r.texture_id = options.texture_id_base;
    return r;
  }
  std::optional<Measured> Measure(UBiDi *paragraph, std::int32_t paragraph_begin,
                                  std::int32_t begin, std::int32_t end) {
    auto runs = Runs(paragraph, paragraph_begin, begin, end);
    if (!runs)
      return std::nullopt;
    Measured measured{std::move(*runs), 0};
    if (begin != end && measured.runs.empty()) {
      measured.width = std::numeric_limits<double>::infinity();
      return measured;
    }
    for (auto &run : measured.runs) {
      if (!Charge(run.end - run.begin))
        return std::nullopt;
      auto shape = fonts[run.font]->Shape(Slice(run.begin, run.end), RunConfig(run));
      if (shape.error == TextError::Capacity) {
        measured.width = std::numeric_limits<double>::infinity();
        return measured;
      }
      if (shape.error != TextError::None) {
        error = shape.error;
        return std::nullopt;
      }
      if (shape.advance_x < 0 ||
          std::ranges::any_of(shape.glyphs, [](const auto &g) { return g.advance_y != 0; })) {
        error = TextError::Shape;
        return std::nullopt;
      }
      run.width = shape.advance_x;
      measured.width += run.width;
    }
    return measured;
  }
  bool AddLine(std::int32_t begin, std::int32_t end, Measured measured, bool rtl, bool hard) {
    using namespace Nexora::Presentation;
    if (packet->lines_.size() >= options.maximum_lines ||
        measured.runs.size() > options.maximum_runs - packet->packets_.size()) {
      error = TextError::Capacity;
      return false;
    }
    const auto line = static_cast<std::uint32_t>(packet->lines_.size());
    bool right = options.alignment == Alignment::Right ||
                 (options.alignment == Alignment::Start && rtl) ||
                 (options.alignment == Alignment::End && !rtl);
    const float gap = options.maximum_width - static_cast<float>(measured.width);
    const float x = options.origin_x + (right                                    ? gap
                                        : options.alignment == Alignment::Center ? gap * .5F
                                                                                 : 0);
    const float y = options.origin_y + static_cast<float>(line) * options.line_height;
    packet->lines_.push_back(
        {bytes[begin], bytes[end], x, y, static_cast<float>(measured.width), rtl, hard});
    float pen = x;
    if (measured.runs.empty())
      packet->carets_.push_back({bytes[begin], line, x, y + options.pixel_height});
    for (const auto &run : measured.runs) {
      if (!Charge(run.end - run.begin))
        return false;
      auto config = RunConfig(run);
      config.baseline_x = pen;
      config.baseline_y = y + options.pixel_height;
      config.texture_id = options.texture_id_base + packet->packets_.size();
      auto native = fonts[run.font]->Build(Slice(run.begin, run.end), config);
      if (native.error != TextError::None || !native.packet) {
        error = native.error == TextError::None ? TextError::Shape : native.error;
        return false;
      }
      if (native.packet->AtlasPixels().size() > options.maximum_atlas_bytes - atlas_bytes ||
          native.packet->Glyphs().size() > MaximumGlyphs - packet->glyphs_.size()) {
        error = TextError::Capacity;
        return false;
      }
      atlas_bytes += native.packet->AtlasPixels().size();
      if (std::abs(native.packet->AdvanceX() - run.width) > 1e-4F) {
        error = TextError::Shape;
        return false;
      }
      const auto glyphs = native.packet->Glyphs();
      std::vector<std::uint32_t> keys;
      for (const auto &g : glyphs)
        keys.push_back(g.utf8_byte_cluster);
      std::ranges::sort(keys);
      keys.erase(std::unique(keys.begin(), keys.end()), keys.end());
      float gx = pen;
      for (std::size_t at = 0; at < glyphs.size();) {
        const auto cluster = glyphs[at].utf8_byte_cluster;
        const auto start_x = gx;
        std::size_t next = at;
        while (next < glyphs.size() && glyphs[next].utf8_byte_cluster == cluster) {
          auto glyph = glyphs[next++];
          glyph.utf8_byte_cluster += bytes[run.begin];
          packet->glyphs_.push_back({glyph, run.font, line, gx, config.baseline_y});
          gx += glyph.advance_x;
        }
        auto upper = std::upper_bound(keys.begin(), keys.end(), cluster);
        const auto first_byte = bytes[run.begin] + cluster;
        const auto last_byte = upper == keys.end() ? bytes[run.end] : bytes[run.begin] + *upper;
        packet->clusters_.push_back(
            {first_byte, last_byte, line, run.rtl ? gx : start_x, run.rtl ? start_x : gx});
        packet->carets_.push_back({first_byte, line, run.rtl ? gx : start_x, config.baseline_y});
        packet->carets_.push_back({last_byte, line, run.rtl ? start_x : gx, config.baseline_y});
        at = next;
      }
      if (glyphs.empty()) {
        packet->carets_.push_back({bytes[run.begin], line, pen, config.baseline_y});
        packet->carets_.push_back({bytes[run.end], line, pen, config.baseline_y});
      }
      const auto view = native.packet->View();
      if (!view.indices32Bit || view.indices.size() % 4) {
        error = TextError::Shape;
        return false;
      }
      const auto base = static_cast<std::uint32_t>(packet->vertices_.size());
      const auto offset = static_cast<std::uint32_t>(packet->indices_.size());
      packet->vertices_.insert(packet->vertices_.end(), view.vertices.begin(), view.vertices.end());
      for (std::size_t i = 0; i < view.indices.size(); i += 4) {
        std::uint32_t index;
        std::memcpy(&index, view.indices.data() + i, 4);
        if (index >= view.vertices.size()) {
          error = TextError::Shape;
          return false;
        }
        packet->indices_.push_back(base + index);
      }
      for (auto command : view.commands) {
        if (command.vertexOffset || command.indexOffset || command.instanceCount) {
          error = TextError::Shape;
          return false;
        }
        command.indexOffset += offset;
        packet->commands_.push_back(std::move(command));
      }
      packet->uploads_.insert(packet->uploads_.end(), view.textureUploads.begin(),
                              view.textureUploads.end());
      pen += run.width;
      packet->packets_.push_back(std::move(native.packet));
    }
    return true;
  }
  bool Paragraph(std::int32_t begin, std::int32_t end, bool hard) {
    if (begin == end)
      return AddLine(begin, end, {}, options.direction == ParagraphDirection::RightToLeft, hard);
    UErrorCode status = U_ZERO_ERROR;
    Bidi paragraph(ubidi_openSized(end - begin, 0, &status), &ubidi_close);
    if (U_FAILURE(status) || !paragraph) {
      error = TextError::Shape;
      return false;
    }
    const auto level = options.direction == ParagraphDirection::Automatic     ? UBIDI_DEFAULT_LTR
                       : options.direction == ParagraphDirection::RightToLeft ? 1
                                                                              : 0;
    ubidi_setPara(paragraph.get(), text.data() + begin, end - begin, static_cast<UBiDiLevel>(level),
                  nullptr, &status);
    Breaks breaks(ubrk_open(UBRK_LINE, "root", text.data() + begin, end - begin, &status),
                  &ubrk_close);
    if (U_FAILURE(status) || !breaks) {
      error = TextError::Shape;
      return false;
    }
    std::vector<std::int32_t> legal;
    for (auto at = ubrk_first(breaks.get()); at != UBRK_DONE; at = ubrk_next(breaks.get()))
      if (at)
        legal.push_back(begin + at);
    const bool rtl = (ubidi_getParaLevel(paragraph.get()) & 1) != 0;
    for (auto start = begin; start < end;) {
      std::optional<Measured> best;
      std::int32_t chosen = start;
      auto first = std::upper_bound(legal.begin(), legal.end(), start);
      for (auto candidate = first; candidate != legal.end(); ++candidate) {
        auto measured = Measure(paragraph.get(), begin, start, *candidate);
        if (!measured)
          return false;
        if (measured->width > options.maximum_width)
          break;
        chosen = *candidate;
        best = std::move(measured);
      }
      if (!best) {
        const auto limit = first == legal.end() ? end : *first;
        for (const auto &cluster : clusters)
          if (cluster.end > start && cluster.end <= limit) {
            auto measured = Measure(paragraph.get(), begin, start, cluster.end);
            if (!measured)
              return false;
            if (measured->width > options.maximum_width)
              break;
            chosen = cluster.end;
            best = std::move(measured);
          }
      }
      if (!best || chosen <= start) {
        error = TextError::Capacity;
        return false;
      }
      if (!AddLine(start, chosen, std::move(*best), rtl, hard && chosen == end))
        return false;
      start = chosen;
    }
    return true;
  }
  ParagraphResult Build() {
    if (!Options(options))
      return {TextError::InvalidOptions};
    if (!Decode())
      return {error};
    std::int32_t begin = 0;
    for (std::int32_t at = 0; at < static_cast<std::int32_t>(text.size());) {
      const auto start = at;
      UChar32 cp;
      U16_NEXT(text.data(), at, static_cast<std::int32_t>(text.size()), cp);
      if (Hard(cp)) {
        if (!Paragraph(begin, start, true))
          return {error};
        begin = at;
      }
    }
    if (!Paragraph(begin, static_cast<std::int32_t>(text.size()), false))
      return {error};
    packet->source_ = source;
    packet->clip_ = options.clip;
    packet->x_ = options.origin_x;
    packet->y_ = options.origin_y;
    packet->width_ = options.maximum_width;
    packet->line_height_ = options.line_height;
    packet->height_ = static_cast<float>(packet->lines_.size()) * options.line_height;
    return {TextError::None, std::move(packet)};
  }
};
Nexora::Presentation::UiDrawData ParagraphPacket::View() const noexcept {
  return {vertices_, std::as_bytes(std::span(indices_)), commands_, uploads_, true};
}
std::optional<CaretStop> ParagraphPacket::HitTest(float x, float y) const noexcept {
  if (!std::isfinite(x) || !std::isfinite(y) || lines_.empty() || x < x_ || x > x_ + width_ ||
      y < y_ || y >= y_ + height_ || x < clip_.x || y < clip_.y ||
      x >= static_cast<float>(clip_.x + clip_.width) ||
      y >= static_cast<float>(clip_.y + clip_.height))
    return std::nullopt;
  const auto line = std::min(static_cast<std::size_t>((y - y_) / line_height_), lines_.size() - 1);
  std::optional<CaretStop> best;
  for (const auto &stop : carets_)
    if (stop.line == line && (!best || std::abs(stop.x - x) < std::abs(best->x - x) ||
                              (std::abs(stop.x - x) == std::abs(best->x - x) &&
                               stop.utf8_byte_offset < best->utf8_byte_offset)))
      best = stop;
  return best;
}
std::optional<CaretStop> ParagraphPacket::ResolveCaret(std::uint32_t byte,
                                                       CaretAffinity affinity) const noexcept {
  if (byte > source_.size() ||
      (byte < source_.size() && (static_cast<unsigned char>(source_[byte]) & 0xc0U) == 0x80U) ||
      (affinity != CaretAffinity::Upstream && affinity != CaretAffinity::Downstream))
    return std::nullopt;
  const auto edge = [&](const ParagraphCluster &cluster, bool leading) {
    const auto offset = leading ? cluster.utf8_begin : cluster.utf8_end;
    const auto x = leading ? cluster.leading_x : cluster.trailing_x;
    for (const auto &stop : carets_)
      if (stop.utf8_byte_offset == offset && stop.line == cluster.line && stop.x == x)
        return std::optional<CaretStop>{stop};
    return std::optional<CaretStop>{};
  };
  for (const auto &cluster : clusters_) {
    if (affinity == CaretAffinity::Downstream && cluster.utf8_begin == byte)
      return edge(cluster, true);
    if (affinity == CaretAffinity::Upstream && cluster.utf8_end == byte)
      return edge(cluster, false);
  }
  for (const auto &stop : carets_)
    if (stop.utf8_byte_offset == byte)
      return stop;
  for (const auto &cluster : clusters_)
    if (cluster.utf8_begin < byte && byte < cluster.utf8_end)
      return edge(cluster, affinity == CaretAffinity::Upstream);
  std::optional<CaretStop> best;
  for (const auto &stop : carets_) {
    const auto distance = [](std::uint32_t a, std::uint32_t b) { return a > b ? a - b : b - a; };
    if (!best || distance(stop.utf8_byte_offset, byte) < distance(best->utf8_byte_offset, byte) ||
        (distance(stop.utf8_byte_offset, byte) == distance(best->utf8_byte_offset, byte) &&
         (affinity == CaretAffinity::Downstream ? stop.utf8_byte_offset > best->utf8_byte_offset
                                                : stop.utf8_byte_offset < best->utf8_byte_offset)))
      best = stop;
  }
  return best;
}
ParagraphLayout::ParagraphLayout(std::unique_ptr<Implementation> implementation)
    : implementation_(std::move(implementation)) {}
ParagraphLayout::~ParagraphLayout() = default;
std::unique_ptr<ParagraphLayout> ParagraphLayout::Create(std::span<const FontSource> sources) {
  if (sources.empty() || sources.size() > 8)
    return {};
  std::size_t bytes = 0;
  for (const auto &source : sources) {
    if (source.bytes.size() > 64U * 1024U * 1024U - bytes)
      return {};
    bytes += source.bytes.size();
  }
  auto implementation = std::make_unique<Implementation>();
  for (const auto &source : sources) {
    auto font = Font::Create(source.bytes, source.face_index);
    if (!font)
      return {};
    implementation->fonts.push_back(std::move(font));
  }
  return std::unique_ptr<ParagraphLayout>(new ParagraphLayout(std::move(implementation)));
}
ParagraphResult ParagraphLayout::Build(std::string_view text, const ParagraphOptions &options) {
  return LayoutBuilder(implementation_->fonts, text, options).Build();
}
ParagraphResult ParagraphLayout::BuildElement(const UIDocument &document, UIElementId element,
                                              const ParagraphOptions &options, float scale) {
  ElementOptions element_options;
  element_options.pixels_per_unit = scale;
  element_options.run.pixel_height = options.pixel_height;
  auto resolved = ResolveTextElement(document, element, element_options);
  if (resolved.error != TextError::None)
    return {resolved.error};
  if (!resolved.run)
    return {TextError::None, std::unique_ptr<ParagraphPacket>(new ParagraphPacket())};
  auto physical = options;
  physical.pixel_height = resolved.run->pixel_height;
  physical.maximum_width = resolved.width;
  physical.origin_x = resolved.run->baseline_x;
  physical.origin_y = resolved.run->baseline_y - physical.pixel_height;
  physical.line_height *= scale;
  physical.clip = resolved.run->clip;
  return Build(document.Find(element)->text, physical);
}
std::size_t ParagraphLayout::FontCount() const noexcept { return implementation_->fonts.size(); }
} // namespace nexora::runtime::text::layout
