#include "Nexora/RuntimeTextLayout/Presentation.h"
#include <algorithm>
#include <cmath>
#include <cstring>
namespace nexora::runtime::text::layout {
namespace {
std::vector<EditDecorationRect> Intervals(const ParagraphPacket &packet,
                                          ParagraphSelection selection, EditDecorationKind kind,
                                          float line_height) {
  const auto [begin, end] = std::minmax(selection.anchor, selection.focus);
  std::vector<EditDecorationRect> rectangles;
  if (begin == end)
    return rectangles;
  for (const auto &cluster : packet.Clusters()) {
    if (cluster.utf8_begin >= end || cluster.utf8_end <= begin)
      continue;
    const auto left = std::min(cluster.leading_x, cluster.trailing_x);
    const auto right = std::max(cluster.leading_x, cluster.trailing_x);
    if (right > left)
      rectangles.push_back(
          {kind, cluster.line, left, packet.Lines()[cluster.line].y, right - left, line_height});
  }
  std::ranges::sort(rectangles, [](const auto &a, const auto &b) {
    return a.line != b.line ? a.line < b.line : a.x < b.x;
  });
  std::vector<EditDecorationRect> merged;
  for (auto rectangle : rectangles) {
    if (!merged.empty() && merged.back().line == rectangle.line &&
        rectangle.x <= merged.back().x + merged.back().width) {
      auto &last = merged.back();
      last.width = std::max(last.x + last.width, rectangle.x + rectangle.width) - last.x;
    } else
      merged.push_back(rectangle);
  }
  return merged;
}
} // namespace
struct EditViewBuilder final {
  const ParagraphOptions &options;
  const EditPresentationStyle &style;
  std::unique_ptr<ParagraphEditPacket> packet{new ParagraphEditPacket()};
  bool Add(EditDecorationRect rectangle, std::uint32_t color) {
    const float left = std::max(rectangle.x, float(options.clip.x));
    const float top = std::max(rectangle.y, float(options.clip.y));
    const float right =
        std::min(rectangle.x + rectangle.width, float(options.clip.x + options.clip.width));
    const float bottom =
        std::min(rectangle.y + rectangle.height, float(options.clip.y + options.clip.height));
    if (right <= left || bottom <= top)
      return true;
    if (packet->rectangles_.size() >= style.maximum_rectangles)
      return false;
    rectangle.x = left;
    rectangle.y = top;
    rectangle.width = right - left;
    rectangle.height = bottom - top;
    packet->rectangles_.push_back(rectangle);
    const auto first = static_cast<std::uint32_t>(packet->vertices_.size());
    for (const auto &point : std::array{std::array{left, top}, std::array{right, top},
                                        std::array{right, bottom}, std::array{left, bottom}})
      packet->vertices_.push_back({{point[0], point[1]}, {.5F, .5F}, color});
    for (std::uint32_t offset : {0U, 1U, 2U, 0U, 2U, 3U})
      packet->indices_.push_back(first + offset);
    return true;
  }
  bool Batch(std::span<const EditDecorationRect> rectangles, std::uint32_t color) {
    const auto offset = static_cast<std::uint32_t>(packet->indices_.size());
    for (auto rectangle : rectangles)
      if (!Add(rectangle, color))
        return false;
    const auto count = static_cast<std::uint32_t>(packet->indices_.size()) - offset;
    if (count) {
      Nexora::Presentation::UiDrawCommand command;
      command.clipX = static_cast<std::int32_t>(options.clip.x);
      command.clipY = static_cast<std::int32_t>(options.clip.y);
      command.clipWidth = options.clip.width;
      command.clipHeight = options.clip.height;
      command.textureId = style.solid_texture_id;
      command.indexOffset = offset;
      command.elementCount = count;
      packet->commands_.push_back(command);
    }
    return true;
  }
  void Text() {
    const auto view = packet->paragraph_->View();
    const auto base = static_cast<std::uint32_t>(packet->vertices_.size());
    const auto offset = static_cast<std::uint32_t>(packet->indices_.size());
    packet->vertices_.insert(packet->vertices_.end(), view.vertices.begin(), view.vertices.end());
    for (std::size_t at = 0; at < view.indices.size(); at += 4) {
      std::uint32_t index;
      std::memcpy(&index, view.indices.data() + at, 4);
      packet->indices_.push_back(base + index);
    }
    for (auto command : view.commands) {
      command.indexOffset += offset;
      packet->commands_.push_back(command);
    }
    packet->uploads_.insert(packet->uploads_.end(), view.textureUploads.begin(),
                            view.textureUploads.end());
  }
  EditPresentationResult Build(ParagraphLayout &layout, const ParagraphTextEditor &editor) {
    if (!style.solid_texture_id || style.solid_texture_id >= UINT64_MAX - 1 ||
        !std::isfinite(style.caret_width) || style.caret_width < .5F || style.caret_width > 8 ||
        !std::isfinite(style.underline_thickness) || style.underline_thickness < .5F ||
        style.underline_thickness > 8 || !style.maximum_rectangles ||
        style.maximum_rectangles > 4096 || style.affinity > CaretAffinity::Downstream)
      return {EditPresentationError::InvalidStyle};
    if (!options.texture_id_base || !options.maximum_runs || options.maximum_runs > 128 ||
        options.texture_id_base > UINT64_MAX - 2 - options.maximum_runs)
      return {EditPresentationError::Paragraph, TextError::InvalidOptions};
    if (style.solid_texture_id >= options.texture_id_base &&
        style.solid_texture_id < options.texture_id_base + options.maximum_runs)
      return {EditPresentationError::InvalidStyle};
    auto snapshot = editor.Snapshot();
    if (!snapshot)
      return {EditPresentationError::StaleEditor};
    auto text = layout.Build(snapshot->text, options);
    if (text.error != TextError::None || !text.packet)
      return {EditPresentationError::Paragraph,
              text.error == TextError::None ? TextError::Shape : text.error};
    packet->snapshot_ = std::move(*snapshot);
    packet->paragraph_ = std::move(text.packet);
    packet->caret_ =
        packet->paragraph_->ResolveCaret(packet->snapshot_.selection.focus, style.affinity);
    const auto preferred = packet->snapshot_.preferred_caret;
    if (style.use_editor_caret && preferred &&
        preferred->utf8_byte_offset == packet->snapshot_.selection.focus &&
        std::ranges::find(packet->paragraph_->Carets(), *preferred) !=
            packet->paragraph_->Carets().end())
      packet->caret_ = preferred;
    if (style.show_selection &&
        !Batch(Intervals(*packet->paragraph_, packet->snapshot_.selection,
                         EditDecorationKind::Selection, options.line_height),
               style.selection_color))
      return {EditPresentationError::Capacity};
    Text();
    if (style.show_composition && packet->snapshot_.preedit) {
      auto intervals = Intervals(*packet->paragraph_, *packet->snapshot_.preedit,
                                 EditDecorationKind::Composition, options.line_height);
      for (auto &rectangle : intervals) {
        rectangle.y += rectangle.height - style.underline_thickness;
        rectangle.height = style.underline_thickness;
      }
      if (!Batch(intervals, style.composition_color))
        return {EditPresentationError::Capacity};
    }
    if (style.show_caret && packet->caret_) {
      const auto &caret = *packet->caret_;
      const std::array rectangles{EditDecorationRect{EditDecorationKind::Caret, caret.line, caret.x,
                                                     packet->paragraph_->Lines()[caret.line].y,
                                                     style.caret_width, options.line_height}};
      if (!Batch(rectangles, style.caret_color))
        return {EditPresentationError::Capacity};
    }
    if (!packet->rectangles_.empty())
      packet->uploads_.push_back({style.solid_texture_id, 1, 1, 4, packet->solid_, false, true});
    return {EditPresentationError::None, TextError::None, std::move(packet)};
  }
};
Nexora::Presentation::UiDrawData ParagraphEditPacket::View() const noexcept {
  return {vertices_, std::as_bytes(std::span(indices_)), commands_, uploads_, true};
}
EditPresentationResult BuildEditPresentation(ParagraphLayout &layout,
                                             const ParagraphTextEditor &editor,
                                             const ParagraphOptions &options,
                                             const EditPresentationStyle &style) {
  return EditViewBuilder{options, style}.Build(layout, editor);
}
} // namespace nexora::runtime::text::layout
