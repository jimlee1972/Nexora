#pragma once
#include "ControlSimulation.h"
#include <cstring>
#include <iomanip>
#if defined(NEXORA_PLAYER_TEXT)
#include "Nexora/RuntimeText/Text.h"
#endif

namespace nexora::player::control {
namespace gfx = Nexora::Presentation;
class Canvas {
  struct Widget {
    std::array<float, 4> rect{};
    std::string label;
    bool button{};
    Id clicks{};
#if defined(NEXORA_PLAYER_TEXT)
    std::unique_ptr<runtime::text::TextPacket> run;
    runtime::text::RunOptions options;
#endif
  };
  std::map<Id, Widget> widgets_;
  static constexpr Id firstAtlas = 0x6a00000000000000ULL;
  Id nextAtlas_ = firstAtlas;
#if defined(NEXORA_PLAYER_TEXT)
  std::unique_ptr<runtime::text::Font> font_;
  bool BuildLabel(Widget &w) {
    if (!font_)
      return false;
    w.options.baseline_y = static_cast<float>(w.options.pixel_height);
    auto result = font_->Build(w.label, w.options);
    if (!result.packet || result.packet->View().vertices.empty())
      return false;
    w.run = std::move(result.packet);
    return true;
  }
  bool Label(std::istream &in, std::span<const std::byte> payload, Widget &w) {
    using namespace runtime::text;
    auto &options = w.options;
    bool rtl{};
    if (!font_ || payload.empty() || payload.size() > MaximumTextBytes ||
        !(in >> w.button >> options.pixel_height >> options.script >> options.language >> rtl) ||
        !End(in))
      return false;
    options.direction = rtl ? Direction::RightToLeft : Direction::LeftToRight;
    if (nextAtlas_ - firstAtlas >= (1ULL << 53))
      return false;
    options.texture_id = ++nextAtlas_;
    w.label.assign(reinterpret_cast<const char *>(payload.data()), payload.size());
    return BuildLabel(w);
  }
#endif
  bool Retire(Id id, [[maybe_unused]] gfx::RenderSurface &surface) {
    auto it = widgets_.find(id);
    if (it == widgets_.end())
      return true;
#if defined(NEXORA_PLAYER_TEXT)
    if (auto &run = it->second.run) {
      auto texture = run->View().textureUploads.front().textureId;
      if (surface.RetireSpriteTextures({&texture, 1}) != gfx::SurfaceStatus::Ready)
        return false;
    }
#endif
    widgets_.erase(it);
    return true;
  }
  std::array<float, 2> size_{960, 640};
  bool visible_ = true;
  double x_{}, y_{};
  // Three pixels per row. Each octal digit describes one row from top to bottom.
  static constexpr std::string_view alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.!?-_";
  static constexpr unsigned glyphs[] = {
      025755, 065656, 034443, 065556, 074647, 074644, 034553, 055755, 072227, 011152, 055655,
      044447, 057755, 057775, 025552, 065644, 025573, 065655, 034217, 072222, 055557, 055552,
      055775, 055255, 055222, 071247, 075557, 026227, 071747, 071717, 055711, 074717, 074757,
      071222, 075757, 075717, 000002, 022202, 061202, 000700, 0};

  static_assert(std::size(glyphs) == alphabet.size());

public:
  void SaveConfiguration(std::ostream &out) const {
    SaveValues(out, size_);
    out << ' ' << visible_ << ' ' << nextAtlas_ << ' ' << widgets_.size();
    for (const auto &[id, w] : widgets_) {
      out << ' ' << id;
      SaveValues(out, w.rect);
      out << ' ' << w.button;
#if defined(NEXORA_PLAYER_TEXT)
      if (w.run) {
        const auto &o = w.options;
        out << ' ' << o.texture_id << ' ' << o.pixel_height << ' ' << o.script << ' ' << o.language
            << ' ' << (o.direction == runtime::text::Direction::RightToLeft) << ' '
            << w.label.size() << ' ' << w.label;
        continue;
      }
#endif
      out << " 0 " << w.label;
    }
  }
  bool RestoreConfiguration(std::istream &in) {
    unsigned count{};
    if (!widgets_.empty() || !Read(in, size_) || size_[0] < 1 || size_[1] < 1 ||
        !(in >> visible_ >> nextAtlas_ >> count) || nextAtlas_ < firstAtlas ||
        nextAtlas_ - firstAtlas > (1ULL << 53) || count > 32)
      return false;
#if defined(NEXORA_PLAYER_TEXT)
    std::set<Id> seen;
    std::size_t atlasBytes{};
#endif
    for (unsigned i = 0; i < count; ++i) {
      Id id{}, texture{};
      Widget w;
      if (!(in >> id) || !id || widgets_.contains(id) || !Read(in, w.rect) || w.rect[2] <= 0 ||
          w.rect[3] <= 0 || !(in >> w.button >> texture))
        return false;
      if (!texture) {
        if (!(in >> std::setw(49) >> w.label) || w.label.size() > 48 ||
            w.label.find_first_not_of(alphabet) != std::string::npos)
          return false;
      } else {
#if defined(NEXORA_PLAYER_TEXT)
        auto &o = w.options;
        std::size_t bytes{};
        bool rtl{};
        if (texture <= firstAtlas || texture > nextAtlas_ || !seen.insert(texture).second ||
            !(in >> o.pixel_height >> std::setw(5) >> o.script >> std::setw(36) >> o.language >>
              rtl >> bytes) ||
            !bytes || bytes > runtime::text::MaximumTextBytes || in.get() != ' ')
          return false;
        w.label.resize(bytes);
        o.texture_id = texture;
        o.direction =
            rtl ? runtime::text::Direction::RightToLeft : runtime::text::Direction::LeftToRight;
        if (!in.read(w.label.data(), static_cast<std::streamsize>(bytes)) || !BuildLabel(w))
          return false;
        atlasBytes += w.run->AtlasPixels().size();
        if (atlasBytes > (16u << 20))
          return false;
#else
        return false;
#endif
      }
      widgets_.emplace(id, std::move(w));
    }
    return true;
  }
  void Save(std::ostream &out) const {
    out << ' ' << x_ << ' ' << y_ << ' ' << widgets_.size();
    for (auto &[id, w] : widgets_)
      out << ' ' << id << ' ' << w.clicks;
  }
  bool Restore(std::istream &in) {
    std::size_t count{};
    if (!(in >> x_ >> y_ >> count) || !Bounded(std::abs(x_), 1e6) || !Bounded(std::abs(y_), 1e6) ||
        count != widgets_.size())
      return false;
    for (auto &[id, w] : widgets_) {
      Id key{};
      if (!(in >> key >> w.clicks) || id != key)
        return false;
    }
    return true;
  }
  bool Command(const std::string &op, std::istream &in, std::ostream &out,
               gfx::RenderSurface &surface, [[maybe_unused]] std::span<const std::byte> bytes) {
#if defined(NEXORA_PLAYER_TEXT)
    if (op == "ui_font") {
      if (font_ || !End(in))
        return false;
      font_ = runtime::text::Font::Create(bytes);
      return bool(font_);
    }
#endif
    if (op == "ui_canvas") {
      std::array<float, 2> size;
      bool visible{};
      if (!Read(in, size) || size[0] < 1 || size[1] < 1 || !(in >> visible) || !End(in))
        return false;
      size_ = size;
      visible_ = visible;
      return true;
    }
    if (op == "ui_status") {
      out << R"(,"buttons":[)";
      bool comma = false;
      for (auto &[id, w] : widgets_)
        if (w.button) {
          out << (comma ? "," : "") << R"({"id":")" << id << R"(","clicks":)" << w.clicks << '}';
          comma = true;
        }
      out << ']';
      return End(in);
    }
    Id id{};
    if (!(in >> id) || !id)
      return false;
    if (op == "ui_remove")
      return End(in) && widgets_.contains(id) && Retire(id, surface);
    Widget w;
    if (!Read(in, w.rect) || w.rect[2] <= 0 || w.rect[3] <= 0 ||
        (!widgets_.contains(id) && widgets_.size() >= 32))
      return false;
#if defined(NEXORA_PLAYER_TEXT)
    if (op == "ui_label") {
      if (!Label(in, bytes, w))
        return false;
      auto atlasBytes = w.run->AtlasPixels().size();
      for (const auto &[other, widget] : widgets_)
        if (other != id && widget.run)
          atlasBytes += widget.run->AtlasPixels().size();
      if (atlasBytes > (16u << 20))
        return false;
    } else
#endif
    {
      if ((op != "ui_button" && op != "ui_text") || !(in >> w.label) || !End(in) ||
          w.label.size() > 48 || w.label.find_first_not_of(alphabet) != std::string::npos)
        return false;
      w.button = op == "ui_button";
    }
    if (!Retire(id, surface))
      return false;
    widgets_[id] = std::move(w);
    return true;
  }
  bool Active() const { return visible_ && !widgets_.empty(); }
  void Pointer(double x, double y) {
    x_ = x;
    y_ = y;
  }
  void Press(gfx::SurfaceFrameInfo frame) {
    if (!Active() || !frame.width || !frame.height)
      return;
    auto x = x_ * size_[0] / frame.width, y = y_ * size_[1] / frame.height;
    for (auto i = widgets_.rbegin(); i != widgets_.rend(); ++i) {
      auto &[left, top, w, h] = i->second.rect;
      if (i->second.button && x >= left && y >= top && x < left + w && y < top + h) {
        ++i->second.clicks;
        return;
      }
    }
  }
  // Append to the frame's sole UI packet, preserving existing sprite batches and indices.
  gfx::SurfaceStatus Draw(gfx::RenderSurface &surface, gfx::UiDrawData base = {}) const {
    if (!Active())
      return base.vertices.empty() ? gfx::SurfaceStatus::Ready : surface.RenderUi(base);
    auto frame = surface.FrameInfo();
    std::vector<gfx::UiVertex> vertices(base.vertices.begin(), base.vertices.end());
    std::vector<gfx::UiDrawCommand> commands(base.commands.begin(), base.commands.end());
    std::vector<gfx::UiTextureUpload> uploads(base.textureUploads.begin(),
                                              base.textureUploads.end());
    std::vector<std::uint32_t> indices(base.indices.size() / 4);
    if (!base.indices.empty()) {
      if (!base.indices32Bit || base.indices.size() % 4)
        return gfx::SurfaceStatus::InvalidDescriptor;
      std::memcpy(indices.data(), base.indices.data(), base.indices.size());
    }
    auto first = static_cast<unsigned>(indices.size());
    constexpr Id whiteId = 0x7ffffffffffffffeULL;
    std::uint32_t white = UINT32_MAX;
    bool whiteUsed = false;
    auto flush = [&] {
      if (first == indices.size())
        return;
      if (!whiteUsed)
        uploads.push_back({whiteId, 1, 1, 4, std::as_bytes(std::span{&white, 1}), true, true});
      whiteUsed = true;
      commands.push_back({0, 0, frame.width, frame.height, whiteId,
                          static_cast<unsigned>(indices.size()) - first, first});
      first = static_cast<unsigned>(indices.size());
    };
    auto quad = [&](float x, float y, float w, float h, std::uint32_t color) {
      auto start = static_cast<unsigned>(vertices.size());
      auto corner = [&](float u, float v) {
        vertices.push_back(
            {{u * frame.width / size_[0], v * frame.height / size_[1]}, {0.5F, 0.5F}, color});
      };
      corner(x, y);
      corner(x + w, y);
      corner(x + w, y + h);
      corner(x, y + h);
      for (auto k : {0, 1, 2, 0, 2, 3})
        indices.push_back(start + k);
    };
    for (auto &[id, w] : widgets_) {
      auto [x, y, width, height] = w.rect;
      if (w.button)
        quad(x, y, width, height, 0xff844327);
#if defined(NEXORA_PLAYER_TEXT)
      if (w.run) {
        const float sx = frame.width / size_[0], sy = frame.height / size_[1];
        auto bound = [](float v, unsigned extent) {
          return static_cast<unsigned>(std::clamp(v, 0.F, static_cast<float>(extent)));
        };
        auto left = bound(x * sx, frame.width), top = bound(y * sy, frame.height);
        auto right = bound((x + width) * sx, frame.width),
             bottom = bound((y + height) * sy, frame.height);
        if (left >= right || top >= bottom)
          continue;
        flush();
        auto run = w.run->View();
        auto start = static_cast<std::int32_t>(vertices.size());
        for (auto vertex : run.vertices) {
          vertex.position[0] = (x + vertex.position[0]) * sx;
          vertex.position[1] = (y + vertex.position[1]) * sy;
          vertices.push_back(vertex);
        }
        indices.resize(first + run.indices.size() / 4);
        std::memcpy(indices.data() + first, run.indices.data(), run.indices.size());
        auto cmd = run.commands.front();
        cmd.indexOffset = first;
        cmd.vertexOffset = start;
        cmd.clipX = static_cast<int>(left);
        cmd.clipY = static_cast<int>(top);
        cmd.clipWidth = right - left;
        cmd.clipHeight = bottom - top;
        commands.push_back(cmd);
        uploads.push_back(run.textureUploads.front());
        first = static_cast<unsigned>(indices.size());
        continue;
      }
#endif
      auto cell = std::min(width / static_cast<float>(4 * w.label.size() + 1), height / 7.F);
      x += cell;
      y += (height - 5 * cell) / 2;
      for (auto ch : w.label) {
        auto mask = glyphs[alphabet.find(ch)];
        for (int i = 0; i < 15; ++i)
          if (mask & (1u << (14 - i)))
            quad(x + float(i % 3) * cell, y + float(i / 3) * cell, cell, cell, UINT32_MAX);
        x += 4 * cell;
      }
    }
    flush();
    if (indices.empty())
      return gfx::SurfaceStatus::Ready;
    return surface.RenderUi({vertices, std::as_bytes(std::span(indices)), commands, uploads, true,
                             base.spriteInstances, base.atlasPrefetch});
  }
};

class Visuals {
  using Material = gfx::SceneMaterial;
  struct Texture {
    Id id;
    unsigned width, height;
    std::vector<std::byte> pixels;
  };
  std::vector<Material> palette_;
  std::map<unsigned, Material> changes_;
  std::map<unsigned, Texture> textures_;
  static constexpr Id firstTexture = 0x7000000000000000ULL;
  Id next_ = firstTexture;
  std::optional<gfx::SceneDirectionalShadow> shadow_;
  bool hdr_{};
  float exposure_{1}, bloom_{};
  gfx::SceneColorGrade grade_;
  bool Release(gfx::RenderSurface &surface, unsigned slot) {
    auto it = textures_.find(slot);
    if (it != textures_.end()) {
      if (surface.ReleaseSceneTextures({&it->second.id, 1}) != gfx::SurfaceStatus::Ready)
        return false;
      textures_.erase(it);
    }
    return true;
  }
  Material Current(unsigned slot) const {
    return changes_.contains(slot) ? changes_.at(slot) : palette_.at(slot);
  }

public:
  Canvas canvas;
  // Preserve the last visible scalar slots as well as overrides which can outlive
  // a scene change. External texels are supplied only after digest validation.
  void SaveConfiguration(std::ostream &out) const {
    canvas.SaveConfiguration(out);
    out << ' ' << hdr_ << ' ' << exposure_ << ' ' << bloom_ << ' ' << grade_.contrast << ' '
        << grade_.saturation << ' ' << bool(shadow_);
    if (shadow_)
      SaveValues(out, shadow_->lightViewProjection);
    auto material = [&](const Material &m) {
      SaveValues(out, m.baseColor);
      out << ' ' << m.metallic << ' ' << m.roughness << ' ' << m.occlusion;
      SaveValues(out, m.emission);
    };
    out << ' ' << palette_.size();
    for (const auto &m : palette_)
      material(m);
    out << ' ' << next_ << ' ' << changes_.size();
    for (const auto &[slot, m] : changes_) {
      out << ' ' << slot;
      material(m);
      out << ' ' << m.textureId;
      if (auto it = textures_.find(slot); it != textures_.end())
        out << ' ' << it->second.width << ' ' << it->second.height;
    }
  }
  bool RestoreConfiguration(std::istream &in) {
    bool shadow{};
    if (!canvas.RestoreConfiguration(in) ||
        !(in >> hdr_ >> exposure_ >> bloom_ >> grade_.contrast >> grade_.saturation >> shadow) ||
        !Bounded(exposure_, 32) || !Bounded(bloom_, 1) || !Bounded(grade_.contrast, 2) ||
        !Bounded(grade_.saturation, 2))
      return false;
    shadow_.reset();
    if (shadow && !Read(in, shadow_.emplace().lightViewProjection))
      return false;
    auto material = [&](Material &m) {
      return Read(in, m.baseColor) && (in >> m.metallic >> m.roughness >> m.occlusion) &&
             Read(in, m.emission) && gfx::ValidateSceneMaterials({&m, 1}, {});
    };
    unsigned count{};
    if (!(in >> count) || count > 64 || !textures_.empty() || !changes_.empty())
      return false;
    palette_.assign(count, Material{});
    for (auto &m : palette_)
      if (!material(m))
        return false;
    if (!(in >> next_ >> count) || next_ < firstTexture || next_ - firstTexture > (1ULL << 53) ||
        count > 64)
      return false;
    std::set<Id> ids;
    for (unsigned i = 0; i < count; ++i) {
      Material m;
      unsigned slot{};
      if (!(in >> slot) || slot >= 64 || changes_.contains(slot) || !material(m) ||
          !(in >> m.textureId))
        return false;
      if (m.textureId) {
        unsigned w{}, h{};
        if (m.textureId <= firstTexture || m.textureId > next_ || !ids.insert(m.textureId).second ||
            textures_.size() >= 8 || !(in >> w >> h) || !w || !h || w > 1024 || h > 1024)
          return false;
        textures_[slot] = {m.textureId, w, h, {}};
      }
      changes_[slot] = m;
    }
    return true;
  }
  bool RestoreTexture(std::istream &in, std::vector<std::byte> bytes) {
    unsigned slot{}, w{}, h{};
    if (!(in >> slot >> w >> h) || !End(in) || !textures_.contains(slot))
      return false;
    auto &t = textures_.at(slot);
    if (!t.pixels.empty() || w != t.width || h != t.height || bytes.size() != w * h * 4)
      return false;
    t.pixels = std::move(bytes);
    return true;
  }
  bool TexturesReady() const {
    return std::ranges::all_of(textures_,
                               [](const auto &entry) { return !entry.second.pixels.empty(); });
  }
  bool Command(const std::string &op, std::istream &in, std::ostream &out, game::GameWorld &world,
               gfx::RenderSurface &surface, std::vector<std::byte> bytes) {
    if (op.starts_with("ui_"))
      return canvas.Command(op, in, out, surface, bytes);
    if (op == "render_shadow") {
      gfx::SceneDirectionalShadow shadow;
      bool enabled{};
      if (!(in >> enabled) || !Read(in, shadow.lightViewProjection) || !End(in))
        return false;
      shadow_ = enabled ? std::optional{shadow} : std::nullopt;
      return true;
    }
    if (op == "render_settings") {
      float exposure{}, bloom{};
      gfx::SceneColorGrade grade;
      bool hdr{};
      if (!(in >> hdr >> exposure >> bloom >> grade.contrast >> grade.saturation) || !End(in) ||
          !Bounded(exposure, 32) || !Bounded(bloom, 1) || !Bounded(grade.contrast, 2) ||
          !Bounded(grade.saturation, 2))
        return false;
      hdr_ = hdr;
      exposure_ = exposure;
      bloom_ = bloom;
      grade_ = grade;
      return true;
    }
    if (op == "render_light" || op == "render_camera") {
      Id id{};
      if (!(in >> id))
        return false;
      auto e = world.InternalWorld().FindEntity(id);
      if (!e)
        return false;
      if (op == "render_light") {
        float v{};
        return e->light && (in >> v) && End(in) && Bounded(v, 65504) &&
               world.SetLight(id, runtime::LightComponent{v});
      }
      runtime::CameraComponent c;
      return e->camera && (in >> c.vertical_field_of_view >> c.near_plane >> c.far_plane) &&
             End(in) && c.vertical_field_of_view >= 1 && c.vertical_field_of_view <= 179 &&
             c.near_plane >= 0.0001 && c.far_plane > c.near_plane && c.far_plane <= 1e9 &&
             world.SetCamera(id, c);
    }
    if (op == "material_list") {
      out << R"(,"materials":[)";
      for (unsigned slot = 0; slot < palette_.size(); ++slot) {
        auto m = Current(slot);
        out << (slot ? "," : "") << R"({"slot":)" << slot << R"(,"texture":")" << m.textureId
            << R"(","color":[)" << m.baseColor[0] << ',' << m.baseColor[1] << ',' << m.baseColor[2]
            << R"(],"metallic":)" << m.metallic << R"(,"roughness":)" << m.roughness
            << R"(,"emission":[)" << m.emission[0] << ',' << m.emission[1] << ',' << m.emission[2]
            << "]}";
      }
      out << ']';
      return End(in);
    }
    unsigned slot{};
    if (!(in >> slot) || (slot >= palette_.size() && !changes_.contains(slot)))
      return false;
    if (op == "material_reset") {
      if (!End(in) || !Release(surface, slot))
        return false;
      changes_.erase(slot);
      return true;
    }
    if (slot >= palette_.size())
      return false;
    auto m = Current(slot);
    if (op == "material_set") {
      if (!(in >> m.baseColor[0] >> m.baseColor[1] >> m.baseColor[2] >> m.metallic >>
            m.roughness) ||
          !Read(in, m.emission) || !End(in) || !gfx::ValidateSceneMaterials({&m, 1}, {}))
        return false;
    } else if (op == "material_texture") {
      unsigned w{}, h{};
      if (!(in >> w >> h) || !End(in) || !w || !h || w > 1024 || h > 1024 ||
          bytes.size() != w * h * 4 || next_ - firstTexture >= (1ULL << 53) ||
          (!textures_.contains(slot) && textures_.size() >= 8) || !Release(surface, slot))
        return false;
      m.textureId = ++next_;
      textures_[slot] = {m.textureId, w, h, std::move(bytes)};
    } else
      return false;
    changes_[slot] = m;
    return true;
  }
  gfx::SurfaceStatus Draw(gfx::RenderSurface &surface, gfx::SceneDrawData draw) {
    palette_.assign(draw.materials.begin(), draw.materials.end());
    auto materials = palette_;
    std::vector<gfx::UiTextureUpload> uploads;
    for (auto &[slot, m] : changes_)
      if (slot < materials.size()) {
        materials[slot] = m;
        if (auto it = textures_.find(slot); it != textures_.end()) {
          auto &t = it->second;
          uploads.push_back({t.id, t.width, t.height, t.width * 4, t.pixels, false, true});
        }
      }
    draw.materials = materials;
    draw.textureUploads = uploads;
    draw.shadow = shadow_;
    draw.offscreen = hdr_ || bool(shadow_);
    draw.hdr = hdr_;
    if (hdr_) {
      draw.exposure = exposure_;
      draw.colorGrade = grade_;
      if (bloom_)
        draw.bloom = gfx::SceneBloom{bloom_};
    }
    auto status = surface.DrawScene(draw);
    if (status == gfx::SurfaceStatus::Ready && draw.offscreen)
      status = surface.CompositeScene();
    return status;
  }
};
} // namespace nexora::player::control
