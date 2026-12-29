#pragma once
#include "GameplayPlayer.h"
#include "Nexora/Runtime/GameplaySimulation.h"
#include "Nexora/Runtime/Presentation.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <sstream>

namespace nexora::player::control {
using Id = runtime::Id;
inline bool End(std::istream &in) { return !in.fail() && (in >> std::ws).eof(); }
template <class T, std::size_t N> bool Read(std::istream &in, std::array<T, N> &values) {
  for (auto &v : values)
    if (!(in >> v) || !std::isfinite(v) || std::abs(v) > 1e6)
      return false;
  return true;
}
inline bool Bounded(double v, double maximum) { return std::isfinite(v) && v >= 0 && v <= maximum; }

class Simulation {
  using Point = std::array<double, 3>;
  struct Box {
    Point extent{}, velocity{};
    double gravity{};
    bool dynamic{}, trigger{};
  };
  std::map<Id, Box> boxes_;
  std::vector<Id> bones_;
  static Point Center(const runtime::World &world, Id id) {
    auto &t = world.FindEntity(id)->transform;
    return {t.x, t.y, t.z};
  }
  static bool Extent(const Point &p) {
    return std::ranges::all_of(p, [](double v) { return v > 0; });
  }
#if NEXORA_PRESENTATION_ENABLED
  runtime::presentation::AnimationGraph graph_;
  struct Edge {
    Id to{};
    float after{}, blend{};
  };
  std::map<Id, Edge> edges_;
  std::set<Id> clips_;
  float elapsed_{};
  bool paused_{};
  bool Animation(const std::string &op, std::istream &in, std::ostream &out,
                 const runtime::World &world) {
    using namespace runtime::presentation;
    if (op == "animation_status") {
      out << R"(,"clip":")" << graph_.ActiveClip() << R"(","elapsed":)" << elapsed_
          << R"(,"paused":)" << (paused_ ? "true" : "false");
      return End(in);
    }
    if (op == "animation_skeleton") {
      unsigned count{};
      if (!(in >> count) || !count || count > 32)
        return false;
      std::vector<Joint> joints;
      std::vector<Id> bones;
      for (unsigned i = 0; i < count; ++i) {
        Id id{};
        if (!(in >> id) || boxes_.contains(id) || std::ranges::find(bones, id) != bones.end())
          return false;
        auto entity = world.FindEntity(id);
        if (!entity)
          return false;
        auto parent = std::ranges::find(bones, entity->parent);
        if (entity->parent && parent == bones.end())
          return false;
        joints.push_back(
            {entity->parent ? static_cast<int>(parent - bones.begin()) : -1, std::to_string(id)});
        bones.push_back(id);
      }
      Skeleton skeleton;
      if (!End(in) || !skeleton.Build(std::move(joints)) ||
          !graph_.SetSkeleton(std::move(skeleton)))
        return false;
      bones_ = std::move(bones);
      clips_.clear();
      edges_.clear();
      elapsed_ = 0;
      paused_ = false;
      return true;
    }
    if (op == "animation_clip") {
      AnimationAsset clip;
      unsigned n{};
      if (!(in >> clip.id >> clip.duration >> clip.looping >> n) || !n || n != bones_.size() ||
          clips_.size() >= 64 || !Bounded(clip.duration, 3600) || clip.duration < 0.001F)
        return false;
      for (unsigned i = 0; i < n; ++i) {
        AnimationTrack track;
        unsigned keys{};
        if (!(in >> track.joint >> keys) || !keys || keys > 32)
          return false;
        for (unsigned j = 0; j < keys; ++j) {
          std::array<float, 4> key{};
          if (!Read(in, key))
            return false;
          track.translations.push_back({key[0], {key[1], key[2], key[3]}});
        }
        clip.tracks.push_back(std::move(track));
      }
      auto id = clip.id;
      if (!End(in) || !graph_.AddClip(std::move(clip)))
        return false;
      clips_.insert(id);
      return true;
    }
    if (op == "animation_pause") {
      bool paused{};
      if (!(in >> paused) || !End(in))
        return false;
      paused_ = paused;
      return true;
    }
    Id id{};
    if (!(in >> id) || !clips_.contains(id))
      return false;
    if (op == "animation_transition") {
      Edge edge;
      if (!(in >> edge.to >> edge.after >> edge.blend) || !End(in) || !clips_.contains(edge.to) ||
          !Bounded(edge.after, 3600) || edge.after <= 0 || !Bounded(edge.blend, 60))
        return false;
      edges_[id] = edge;
      return true;
    }
    float blend{};
    if (op != "animation_play" || !(in >> blend) || !End(in) || !Bounded(blend, 60) ||
        !graph_.Play(id, blend))
      return false;
    elapsed_ = 0;
    paused_ = false;
    return true;
  }
#endif
public:
  void Reconcile(const runtime::World &world) {
    std::erase_if(boxes_, [&](auto &pair) {
      auto e = world.FindEntity(pair.first);
      return !e || e->parent;
    });
#if NEXORA_PRESENTATION_ENABLED
    if (std::ranges::any_of(bones_, [&](Id id) { return !world.FindEntity(id); })) {
      bones_.clear();
      graph_ = {};
      clips_.clear();
      edges_.clear();
      elapsed_ = 0;
      paused_ = false;
    }
#endif
  }
  bool Command(const std::string &op, std::istream &in, std::ostream &out,
               const runtime::World &world) {
    Reconcile(world);
#if NEXORA_PRESENTATION_ENABLED
    if (op.starts_with("animation_"))
      return Animation(op, in, out, world);
#endif
    if (op == "physics3d_remove") {
      Id id{};
      return (in >> id) && End(in) && boxes_.erase(id);
    }
    if (op == "physics3d_body") {
      Id id{};
      std::string mode;
      Box box;
      if (!(in >> id >> mode) || !Read(in, box.extent) || !Extent(box.extent) ||
          !Read(in, box.velocity) || !(in >> box.gravity >> box.trigger) || !End(in) ||
          !Bounded(std::abs(box.gravity), 1e6))
        return false;
      auto entity = world.FindEntity(id);
      if (!entity || entity->parent || std::ranges::find(bones_, id) != bones_.end() ||
          (!boxes_.contains(id) && boxes_.size() >= 128) || (mode != "dynamic" && mode != "static"))
        return false;
      box.dynamic = mode == "dynamic";
      boxes_[id] = box;
      return true;
    }
    Point origin{}, v{};
    if (!Read(in, origin) || !Read(in, v))
      return false;
    if (op == "physics3d_overlap" && Extent(v) && End(in)) {
      out << R"(,"ids":[)";
      bool comma = false;
      for (const auto &[id, box] : boxes_) {
        auto p = Center(world, id);
        bool hit = true;
        for (unsigned a = 0; a < 3; ++a)
          hit &= std::abs(p[a] - origin[a]) <= v[a] + box.extent[a];
        if (hit) {
          out << (comma ? ",\"" : "\"") << id << '"';
          comma = true;
        }
      }
      out << ']';
      return true;
    }
#if NEXORA_GAMEPLAY_SIMULATION_ENABLED
    double distance{};
    if (op == "physics3d_raycast" && (in >> distance) && End(in) && Bounded(distance, 1e6) &&
        distance > 0 && v != Point{}) {
      runtime::PhysicsWorld query;
      for (const auto &[id, b] : boxes_) {
        auto p = Center(world, id);
        auto h = b.extent;
        if (!query.AddBody({id,
                            {p[0] - h[0], p[1] - h[1], p[2] - h[2]},
                            {p[0] + h[0], p[1] + h[1], p[2] + h[2]},
                            b.dynamic,
                            b.trigger,
                            {}}))
          return false;
      }
      auto hit = query.Raycast({{origin[0], origin[1], origin[2]}, {v[0], v[1], v[2]}, distance});
      out << R"(,"hit":)";
      if (hit)
        out << R"({"id":")" << hit->body << R"(","distance":)" << hit->distance << R"(,"point":[)"
            << hit->point.x << ',' << hit->point.y << ',' << hit->point.z << R"(],"normal":[)"
            << hit->normal.x << ',' << hit->normal.y << ',' << hit->normal.z << "]}";
      else
        out << "null";
      return true;
    }
#endif
    return false;
  }
  bool Step(runtime::World &world) {
    if (boxes_.empty() && bones_.empty())
      return true;
    Reconcile(world);
    runtime::WorldCommandBuffer writes;
    // Sweep one axis at a time against the latest positions in stable entity order.
    std::map<Id, Point> centers;
    for (auto &[id, box] : boxes_)
      centers[id] = Center(world, id);
    for (auto &[id, b] : boxes_) {
      if (!b.dynamic)
        continue;
      auto &p = centers.at(id);
      b.velocity[1] += b.gravity / 60.;
      for (unsigned a = 0; a < 3; ++a) {
        auto delta = b.velocity[a] / 60.;
        if (!b.trigger)
          for (auto &[other, c] : boxes_) {
            if (id == other || c.trigger)
              continue;
            auto &q = centers.at(other);
            auto intersects = [&](unsigned k) {
              return std::abs(p[k] - q[k]) < b.extent[k] + c.extent[k];
            };
            if (!intersects((a + 1) % 3) || !intersects((a + 2) % 3))
              continue;
            double gap = std::abs(q[a] - p[a]) - b.extent[a] - c.extent[a];
            if (gap >= -1e-9 && std::abs(delta) >= gap && (q[a] - p[a]) * delta > 0) {
              delta = std::copysign(std::max(0., gap), delta);
              b.velocity[a] = 0;
            }
          }
        p[a] += delta;
      }
      writes.SetTransform(id,
                          runtime::WithPosition(world.FindEntity(id)->transform, p[0], p[1], p[2]));
    }
#if NEXORA_PRESENTATION_ENABLED
    if (!paused_ && graph_.ActiveClip()) {
      constexpr float dt = 1.F / 60;
      elapsed_ += dt;
      auto pose = graph_.Update(dt);
      if (pose.translations.size() != bones_.size())
        return false;
      for (std::size_t i = 0; i < bones_.size(); ++i) {
        auto id = bones_[i];
        auto p = pose.translations[i];
        writes.SetTransform(id,
                            runtime::WithPosition(world.FindEntity(id)->transform, p.x, p.y, p.z));
      }
      if (auto edge = edges_.find(graph_.ActiveClip());
          edge != edges_.end() && elapsed_ + 1e-6F >= edge->second.after) {
        if (!graph_.Play(edge->second.to, edge->second.blend))
          return false;
        elapsed_ = 0;
      }
    }
#endif
    return !writes.Size() || writes.Apply(world);
  }
};
} // namespace nexora::player::control
