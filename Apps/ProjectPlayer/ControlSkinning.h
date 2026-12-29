#pragma once
#include "ControlMath.h"
#include "Nexora/Runtime/GameSceneSession.h"
#include <set>

namespace nexora::player::control {
class Skinning {
  struct Influence {
    unsigned joint{};
    double weight{};
    bool operator==(const Influence &) const = default;
  };
  using Weights = std::array<Influence, 4>;
  struct Binding {
    std::shared_ptr<const runtime::CookedMesh> source;
    std::vector<Matrix> bind;
    std::vector<Weights> weights;
  };
  std::map<Id, Binding> bindings_;
  struct Bone {
    Matrix transform, inverse;
  };
  using Palette = std::vector<Bone>;
  std::vector<Nexora::Presentation::SceneSkinJoint> gpuPalette_;
  std::vector<Nexora::Presentation::SceneSkinWeights> gpuWeights_;
  // Match PrepareSceneView's first-occurrence order. Each bound instance
  // receives a private geometry range, while ordinary meshes stay shared.
  bool Pack(std::span<const runtime::StaticRenderItem> items, const runtime::World &world,
            std::span<const Id> bones) {
    std::set<const runtime::CookedMesh *> shared;
    for (auto &item : items) {
      if (!item.mesh)
        return false;
      auto it = bindings_.find(item.entity);
      if (it == bindings_.end() && !shared.insert(item.mesh.get()).second)
        continue;
      auto first = gpuWeights_.size();
      if (item.mesh->vertices.size() > 65535 - first)
        return false;
      gpuWeights_.resize(first + item.mesh->vertices.size());
      if (it == bindings_.end())
        continue;
      auto &binding = it->second;
      if (item.mesh != binding.source || gpuPalette_.size() + bones.size() > 4096)
        return false;
      Palette palette;
      if (!Build(palette, world, item.entity, bones, binding))
        return false;
      auto offset = static_cast<std::uint32_t>(gpuPalette_.size());
      for (auto &bone : palette) {
        auto &joint = gpuPalette_.emplace_back();
        for (unsigned k = 0; k < 16; ++k) {
          if (!Bounded(std::abs(bone.transform[k]), 1e6) ||
              !Bounded(std::abs(bone.inverse[k]), 1e6))
            return false;
          joint.transform[k] = static_cast<float>(bone.transform[k]);
          joint.inverse[k] = static_cast<float>(bone.inverse[k]);
        }
      }
      for (std::size_t i = 0; i < binding.weights.size(); ++i) {
        auto &v = gpuWeights_[first + i];
        for (unsigned k = 0; k < 4; ++k) {
          v.joints[k] = offset + binding.weights[i][k].joint;
          v.weights[k] = static_cast<float>(binding.weights[i][k].weight);
        }
      }
    }
    return !gpuPalette_.empty();
  }
  static bool Build(Palette &palette, const runtime::World &world, Id id, std::span<const Id> bones,
                    const Binding &binding) {
    auto mesh = world.WorldMatrix(id);
    if (!mesh || bones.size() != binding.bind.size())
      return false;
    auto local = Inverse(*mesh);
    if (!local)
      return false;
    for (auto joint : bones) {
      auto pose = world.WorldMatrix(joint);
      if (!pose)
        return false;
      auto t = runtime::MultiplyMatrices(runtime::MultiplyMatrices(*local, *pose),
                                         binding.bind[palette.size()]);
      auto inv = Inverse(t);
      if (!inv)
        return false;
      palette.push_back({t, *inv});
    }
    return true;
  }
  static Point XYZ(const auto &v) { return {v[0], v[1], v[2]}; }
  static bool Vertex(auto &v, const Palette &palette, const Weights &weights) {
    if (!weights.front().weight)
      return true;
    Point p{}, n{}, t{}, bitangent{};
    for (auto [joint, w] : weights) {
      if (!w)
        break;
      const auto &b = palette[joint];
      p = Add(p, Mul(Add(Direction(b.transform, XYZ(v.position)), Column(b.transform, 3)), w));
      n = Add(n, Mul(TransposeDirection(b.inverse, XYZ(v.normal)), w));
      t = Add(t, Mul(Direction(b.transform, XYZ(v.tangent)), w));
      bitangent =
          Add(bitangent, Mul(Direction(b.transform, Cross(XYZ(v.normal), XYZ(v.tangent))), w));
    }
    if (!Unit(n)) {
      n = XYZ(v.normal);
      if (!Unit(n))
        return false;
    }
    t = Sub(t, Mul(n, Inner(t, n)));
    if (!Unit(t)) {
      t = Cross(n, Axis(std::abs(n[0]) < .8 ? 0 : 1));
      if (!Unit(t))
        return false;
    }
    if (Inner(Cross(n, t), bitangent) < 0)
      v.tangent[3] *= -1;
    for (unsigned i = 0; i < 3; ++i) {
      if (!Bounded(std::abs(p[i]), std::numeric_limits<float>::max()))
        return false;
      v.position[i] = static_cast<float>(p[i]);
      v.normal[i] = static_cast<float>(n[i]);
      v.tangent[i] = static_cast<float>(t[i]);
    }
    return true;
  }
  // Bound instances stop sharing geometry. Admit the expanded draw before allocating.
  bool Fits(std::span<const runtime::StaticRenderItem> items, Id id) const {
    std::set<const runtime::CookedMesh *> shared;
    std::size_t vertices{}, indices{};
    for (auto &item : items) {
      auto mesh = item.mesh.get();
      if (!mesh)
        return false;
      if (item.entity != id && !bindings_.contains(item.entity) && !shared.insert(mesh).second)
        continue;
      vertices += mesh->vertices.size();
      indices += mesh->indices.size();
      if (vertices > 65535 || indices > 1048576)
        return false;
    }
    return true;
  }

public:
  bool Active() const { return !bindings_.empty(); }
  void Prune(const runtime::World &world) {
    std::erase_if(bindings_, [&](auto &entry) { return !world.FindEntity(entry.first); });
  }
  bool Attach(Nexora::Presentation::SceneDrawData &draw, bool reduced,
              std::vector<Nexora::Presentation::SceneVertex> &fallback) const {
    if (!Active() || gpuPalette_.empty())
      return true;
    if (gpuWeights_.size() != draw.vertices.size())
      return false;
    draw.retainMeshGeometry = false;
    if (!reduced) {
      draw.skinPalette = gpuPalette_;
      draw.skinWeights = gpuWeights_;
      return true;
    }
    // The budget can change after extraction, even between attempts on the same
    // frame. Deform the packed rest pose before LOD remaps its vertex indices.
    Palette palette(gpuPalette_.size());
    for (std::size_t i = 0; i < palette.size(); ++i) {
      std::ranges::copy(gpuPalette_[i].transform, palette[i].transform.begin());
      std::ranges::copy(gpuPalette_[i].inverse, palette[i].inverse.begin());
    }
    fallback.assign(draw.vertices.begin(), draw.vertices.end());
    for (std::size_t i = 0; i < fallback.size(); ++i) {
      Weights weights{};
      for (unsigned k = 0; k < weights.size(); ++k)
        weights[k] = {gpuWeights_[i].joints[k], gpuWeights_[i].weights[k]};
      if (!Vertex(fallback[i], palette, weights))
        return false;
    }
    draw.vertices = fallback;
    return true;
  }
  bool Apply(std::span<runtime::StaticRenderItem> items, const runtime::World &world,
             std::span<const Id> bones, Nexora::Presentation::RenderSurface *surface) {
    gpuWeights_.clear();
    gpuPalette_.clear();
    if (!Active() || std::ranges::any_of(bones, [&](Id id) { return !world.FindEntity(id); }))
      return true;
    bool gpu = surface && surface->PrepareSceneSkinning() && Pack(items, world, bones);
    if (!gpu) {
      gpuPalette_.clear();
      gpuWeights_.clear();
    }
    for (auto &item : items) {
      auto it = bindings_.find(item.entity);
      if (it == bindings_.end())
        continue;
      const auto &binding = it->second;
      if (binding.source != item.mesh)
        return false;
      auto copy = std::make_shared<runtime::CookedMesh>(*binding.source);
      if (gpu) {
        item.mesh = std::move(copy);
        continue;
      }
      Palette palette;
      if (!Build(palette, world, item.entity, bones, binding))
        return false;
      for (std::size_t i = 0; i < copy->vertices.size(); ++i)
        if (!Vertex(copy->vertices[i], palette, binding.weights[i]))
          return false;
      item.mesh = std::move(copy);
    }
    return true;
  }
  bool Command(const std::string &op, std::istream &in, std::ostream &out,
               const runtime::World &world, std::span<const Id> bones,
               std::span<const runtime::StaticRenderItem> items) {
    Id id{};
    if (!(in >> id) || bones.empty())
      return false;
    if (op == "animation_unskin") {
      if (!End(in) || !bindings_.erase(id))
        return false;
      gpuPalette_.clear();
      gpuWeights_.clear();
      return true;
    }
    unsigned first{};
    if (!(in >> first))
      return false;
    if (op == "animation_skin_status") {
      if (!End(in) || !bindings_.contains(id))
        return false;
      auto &binding = bindings_.at(id);
      Palette palette;
      if (first >= binding.weights.size() || !Build(palette, world, id, bones, binding))
        return false;
      auto v = binding.source->vertices[first];
      if (!Vertex(v, palette, binding.weights[first]))
        return false;
      out << R"(,"gpuPrepared":)" << (gpuPalette_.empty() ? "false" : "true");
      out << R"(,"vertices":)" << binding.weights.size() << R"(,"position":)";
      VectorJson(out, XYZ(v.position));
      out << R"(,"normal":)";
      VectorJson(out, XYZ(v.normal));
      out << R"(,"influences":[)";
      bool comma = false;
      for (auto [joint, w] : binding.weights[first])
        if (w) {
          if (comma)
            out << ',';
          comma = true;
          out << R"({"joint":)" << joint << R"(,"weight":)" << w << '}';
        }
      out << ']';
      return true;
    }
    unsigned count{}, n{};
    if (op != "animation_skin" || !(in >> count >> n) || !count || !n || n > 4)
      return false;
    auto item = std::ranges::find(items, id, &runtime::StaticRenderItem::entity);
    if (item == items.end() || !item->mesh || first >= item->mesh->vertices.size() ||
        count > item->mesh->vertices.size() - first)
      return false;
    Weights weights{};
    double sum{};
    std::set<unsigned> used;
    for (unsigned i = 0; i < n; ++i) {
      auto &[joint, w] = weights[i];
      if (!(in >> joint >> w) || joint >= bones.size() || !used.insert(joint).second ||
          !Bounded(w, 1e6) || !w)
        return false;
      sum += w;
    }
    if (!End(in))
      return false;
    for (auto &entry : weights) {
      if (entry.weight && entry.weight / sum == 0)
        return false;
      entry.weight /= sum;
    }
    if (!bindings_.contains(id)) {
      auto mesh = world.WorldMatrix(id);
      if (!mesh || !Inverse(*mesh) || !Fits(items, id))
        return false;
      Binding binding;
      binding.source = item->mesh;
      for (auto joint : bones) {
        auto t = world.WorldMatrix(joint);
        if (!t)
          return false;
        auto inv = Inverse(*t);
        if (!inv)
          return false;
        binding.bind.push_back(runtime::MultiplyMatrices(*inv, *mesh));
      }
      binding.weights.resize(item->mesh->vertices.size());
      bindings_.emplace(id, std::move(binding));
    }
    auto &binding = bindings_.at(id);
    if (binding.source != item->mesh)
      return false;
    std::fill_n(binding.weights.begin() + first, count, weights);
    gpuPalette_.clear();
    gpuWeights_.clear();
    return true;
  }
  // Store the final vertex ranges. A later edit may split or replace an earlier range.
  void SaveWeights(std::ostream &out) const {
    out << ' ' << bindings_.size();
    for (const auto &[id, binding] : bindings_) {
      const auto &vertices = binding.weights;
      out << ' ' << id << ' ' << vertices.size();
      for (std::size_t first = 0; first < vertices.size();) {
        std::size_t end = first + 1;
        const auto &weights = vertices[first];
        while (end < vertices.size() && vertices[end] == weights)
          ++end;
        unsigned used = 0;
        while (used < weights.size() && weights[used].weight > 0)
          ++used;
        out << ' ' << end - first << ' ' << used;
        for (unsigned i = 0; i < used; ++i)
          out << ' ' << weights[i].joint << ' ' << weights[i].weight;
        first = end;
      }
    }
  }
  bool RestoreWeights(std::istream &in, const runtime::World &world, std::span<const Id> bones,
                      std::span<const runtime::StaticRenderItem> items,
                      const runtime::GameSceneSession *session) {
    std::size_t count{};
    if (!(in >> count) || count > 65535 || (count && bones.empty()))
      return false;
    bindings_.clear();
    gpuPalette_.clear();
    gpuWeights_.clear();
    if (!count)
      return true;
    std::map<Id, const runtime::StaticRenderItem *> sources;
    if (session) {
      // A live entity can temporarily have no renderer. Recover its bound rest mesh
      // from the immutable instance mapping, not the current visible draw list.
      for (const auto &instance : session->View().instances) {
        for (const auto &item : instance.source->RenderItems()) {
          auto it = instance.entities.find(item.entity);
          if (it == instance.entities.end() || !sources.emplace(it->second, &item).second)
            return false;
        }
      }
    } else {
      for (const auto &item : items)
        sources.emplace(item.entity, &item);
    }
    if (count > sources.size())
      return false;
    std::size_t remaining = 65535;
    for (std::size_t i = 0; i < count; ++i) {
      Id id{};
      std::size_t vertices{};
      if (!(in >> id >> vertices) || !vertices || vertices > remaining || !world.FindEntity(id) ||
          !sources.contains(id) || bindings_.contains(id))
        return false;
      auto &binding = bindings_[id];
      binding.source = sources.at(id)->mesh;
      if (!binding.source || binding.source->vertices.size() != vertices)
        return false;
      remaining -= vertices;
      binding.bind.resize(bones.size());
      binding.weights.reserve(vertices);
      bool bound = false;
      while (binding.weights.size() < vertices) {
        unsigned run{}, used{};
        Weights weights{};
        if (!(in >> run >> used) || !run || run > vertices - binding.weights.size() ||
            used > weights.size())
          return false;
        double sum{};
        for (unsigned j = 0; j < used; ++j) {
          auto &[index, w] = weights[j];
          if (!(in >> index >> w) || index >= bones.size() || !Bounded(w, 1) || !w)
            return false;
          for (unsigned k = 0; k < j; ++k)
            if (weights[k].joint == index)
              return false;
          sum += w;
        }
        if (used && std::abs(sum - 1) > 1e-12)
          return false;
        bound |= used != 0;
        binding.weights.insert(binding.weights.end(), run, weights);
      }
      if (!bound)
        return false;
    }
    if (!session)
      return Fits(items, 0);
    auto live = runtime::CaptureGameSceneRenderItems(session->View());
    return live && Fits(*live, 0);
  }
  void Save(std::ostream &out) const {
    out << ' ' << bindings_.size();
    for (auto &[id, binding] : bindings_) {
      out << ' ' << id;
      for (auto &m : binding.bind)
        SaveValues(out, m);
    }
  }
  bool Restore(std::istream &in) {
    std::size_t count{};
    if (!(in >> count) || count != bindings_.size())
      return false;
    for (auto &[id, binding] : bindings_) {
      Id key{};
      if (!(in >> key) || key != id)
        return false;
      for (auto &m : binding.bind) {
        for (auto &v : m)
          if (!(in >> v) || !std::isfinite(v))
            return false;
        if (m[3] || m[7] || m[11] || m[15] != 1 || !Inverse(m))
          return false;
      }
    }
    return true;
  }
};
} // namespace nexora::player::control
