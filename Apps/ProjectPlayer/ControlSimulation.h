#pragma once
#include "ControlContacts.h"
#include "ControlSkinning.h"
#include "Nexora/Runtime/GameplaySimulation.h"
#include "Nexora/Runtime/Presentation.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <sstream>
#include <type_traits>

namespace nexora::player::control {
class Simulation : private Contacts {
  Skinning skin_;
  static bool Radius(std::istream &in, Body &b) {
    return (in >> b.radius) && Bounded(b.radius, 1e6) && b.radius >= 1e-6;
  }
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
  // Runtime AnimationGraph owns translation and playback. Sample the optional
  // channels on the same two clocks, using the skeleton bind pose for missing keys.
  using Rotation = std::array<double, 4>;
  template <class T> struct Key {
    float time;
    T value;
  };
  struct Track {
    std::vector<Key<Rotation>> rotations;
    std::vector<Key<Point>> scales;
  };
  struct Channels {
    float duration{};
    bool loop{};
    std::vector<Track> tracks;
  };
  std::map<Id, Channels> clips_;
  std::vector<runtime::Transform> bind_;
  std::vector<int> parents_;
  std::array<bool, 32> drivesRotation_{}, drivesScale_{};
  Id previous_{};
  float previousTime_{}, blend_{};
  static double Dot(const Rotation &a, const Rotation &b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
  }
  static bool Normalize(Rotation &rotation) {
    auto length = std::sqrt(Dot(rotation, rotation));
    if (length < 1e-9)
      return false;
    for (auto &v : rotation)
      v /= length;
    return true;
  }
  static Rotation Interpolate(const Rotation &a, Rotation b, double t) {
    auto cosine = Dot(a, b);
    if (cosine < 0) {
      for (auto &v : b)
        v = -v;
      cosine = -cosine;
    }
    double start = 1 - t, end = t;
    if (cosine < 0.9995) {
      auto angle = std::acos(cosine);
      start = std::sin(start * angle) / std::sin(angle);
      end = std::sin(end * angle) / std::sin(angle);
    }
    for (unsigned i = 0; i < 4; ++i)
      b[i] = a[i] * start + b[i] * end;
    Normalize(b);
    return b;
  }
  static Point Interpolate(const Point &a, Point b, double t) {
    for (unsigned i = 0; i < 3; ++i)
      b[i] = std::lerp(a[i], b[i], t);
    return b;
  }
  template <class T>
  static bool Keys(std::istream &in, std::vector<Key<T>> &keys, float duration,
                   [[maybe_unused]] bool restoring) {
    unsigned count{};
    if (!(in >> count) || count > 32)
      return false;
    for (unsigned i = 0; i < count; ++i) {
      Key<T> key{};
      if (!(in >> key.time) || !Bounded(key.time, duration) ||
          (i && key.time <= keys.back().time) || !Read(in, key.value))
        return false;
      if constexpr (std::is_same_v<T, Rotation>) {
        if (restoring ? std::abs(Dot(key.value, key.value) - 1) > 1e-12 : !Normalize(key.value))
          return false;
      } else if (!Extent(key.value))
        return false;
      keys.push_back(key);
    }
    return true;
  }
  template <class T> static T Sample(const std::vector<Key<T>> &keys, float time, T fallback) {
    if (keys.empty())
      return fallback;
    auto next = std::ranges::upper_bound(keys, time, {}, &Key<T>::time);
    if (next == keys.begin())
      return next->value;
    auto &left = *(next - 1);
    if (next == keys.end())
      return left.value;
    return Interpolate(left.value, next->value, (time - left.time) / (next->time - left.time));
  }
  runtime::Transform SamplePose(Id clip, float clock, std::size_t joint) const {
    const auto &channels = clips_.at(clip);
    auto time =
        channels.loop ? std::fmod(clock, channels.duration) : std::min(clock, channels.duration);
    auto &track = channels.tracks[joint];
    auto pose = bind_[joint];
    auto q = Sample(track.rotations, time, Rotation{pose.qx, pose.qy, pose.qz, pose.qw});
    auto s = Sample(track.scales, time, Point{pose.sx, pose.sy, pose.sz});
    pose.qx = q[0];
    pose.qy = q[1];
    pose.qz = q[2];
    pose.qw = q[3];
    pose.sx = s[0];
    pose.sy = s[1];
    pose.sz = s[2];
    return pose;
  }
  bool Play(Id id, float blend) {
    auto from = graph_.ActiveClip();
    if (!graph_.Play(id, blend))
      return false;
    previous_ = blend > 0 ? from : 0;
    previousTime_ = elapsed_;
    blend_ = blend;
    elapsed_ = 0;
    return true;
  }

  float elapsed_{};
  bool paused_{};
  bool Animation(const std::string &op, std::istream &in, std::ostream &out,
                 const runtime::World &world, bool restoring = false) {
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
      std::vector<runtime::presentation::Joint> joints;
      std::vector<Id> bones;
      std::vector<int> parents;
      for (unsigned i = 0; i < count; ++i) {
        Id id{};
        if (!(in >> id) || bodies_.contains(id) || std::ranges::find(bones, id) != bones.end())
          return false;
        auto entity = world.FindEntity(id);
        if (!entity)
          return false;
        int index = -1;
        if (restoring) {
          // The entity may have been reparented since the skeleton was bound.
          if (!(in >> index) || index < -1 || index >= static_cast<int>(i))
            return false;
        } else if (entity->parent) {
          auto parent = std::ranges::find(bones, entity->parent);
          if (parent == bones.end())
            return false;
          index = static_cast<int>(parent - bones.begin());
        }
        parents.push_back(index);
        joints.push_back({index, std::to_string(id)});
        bones.push_back(id);
      }
      Skeleton skeleton;
      if ((!restoring && !End(in)) || !skeleton.Build(std::move(joints)) ||
          !graph_.SetSkeleton(std::move(skeleton)))
        return false;
      skin_ = {};
      bones_ = std::move(bones);
      parents_ = std::move(parents);
      bind_.clear();
      drivesRotation_.fill(false);
      drivesScale_.fill(false);
      for (auto id : bones_)
        bind_.push_back(world.FindEntity(id)->transform);
      previous_ = 0;
      previousTime_ = blend_ = 0;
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
      Channels channels{clip.duration, clip.looping, {}};
      channels.tracks.resize(n);
      for (unsigned i = 0; i < n; ++i) {
        AnimationTrack track;
        unsigned keys{};
        if (!(in >> track.joint >> keys) || !keys || keys > 32)
          return false;
        for (unsigned j = 0; j < keys; ++j) {
          std::array<float, 4> key{};
          if (!Read(in, key))
            return false;
          track.translations.push_back({key[0], { key[1], key[2], key[3] }});
        }
        if (track.joint >= n)
          return false;
        auto &extra = channels.tracks[track.joint];
        if (!Keys(in, extra.rotations, clip.duration, restoring) ||
            !Keys(in, extra.scales, clip.duration, restoring))
          return false;
        auto &bind = bind_[track.joint];
        if (!restoring && !extra.scales.empty() && !Extent({bind.sx, bind.sy, bind.sz}))
          return false;
        clip.tracks.push_back(std::move(track));
      }
      auto id = clip.id;
      if ((!restoring && !End(in)) || !graph_.AddClip(std::move(clip)))
        return false;
      for (std::size_t i = 0; i < channels.tracks.size(); ++i) {
        drivesRotation_[i] |= !channels.tracks[i].rotations.empty();
        drivesScale_[i] |= !channels.tracks[i].scales.empty();
      }
      clips_.emplace(id, std::move(channels));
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
      if (!(in >> edge.to >> edge.after >> edge.blend) ||
          (restoring ? edges_.contains(id) : !End(in)) || !clips_.contains(edge.to) ||
          !Bounded(edge.after, 3600) || edge.after <= 0 || !Bounded(edge.blend, 60))
        return false;
      edges_[id] = edge;
      return true;
    }
    float blend{};
    if (op != "animation_play" || !(in >> blend) || !End(in) || !Bounded(blend, 60) ||
        !Play(id, blend))
      return false;
    paused_ = false;
    return true;
  }
#endif
public:
  bool SaveConfiguration(std::ostream &out) const {
    SaveDynamics(out);
    out << ' ' << !bones_.empty();
#if NEXORA_PRESENTATION_ENABLED
    if (!bones_.empty()) {
      out << ' ' << bones_.size();
      for (std::size_t i = 0; i < bones_.size(); ++i)
        out << ' ' << bones_[i] << ' ' << parents_[i];
      out << ' ' << clips_.size();
      auto channel = [&](const auto &keys) {
        out << ' ' << keys.size();
        for (const auto &key : keys) {
          out << ' ' << key.time;
          SaveValues(out, key.value);
        }
      };
      for (const auto &[id, channels] : clips_) {
        const auto *clip = graph_.FindClip(id);
        if (!clip || clip->tracks.size() != bones_.size())
          return false;
        out << ' ' << id << ' ' << clip->duration << ' ' << clip->looping << ' '
            << clip->tracks.size();
        for (const auto &track : clip->tracks) {
          out << ' ' << track.joint << ' ' << track.translations.size();
          for (const auto &key : track.translations)
            out << ' ' << key.time << ' ' << key.value.x << ' ' << key.value.y << ' '
                << key.value.z;
          const auto &extra = channels.tracks[track.joint];
          channel(extra.rotations);
          channel(extra.scales);
        }
      }
      out << ' ' << edges_.size();
      for (const auto &[from, edge] : edges_)
        out << ' ' << from << ' ' << edge.to << ' ' << edge.after << ' ' << edge.blend;
    }
#endif
    skin_.SaveWeights(out);
    return bool(out);
  }
  bool RestoreConfiguration(std::istream &in, const runtime::World &world,
                            std::span<const runtime::StaticRenderItem> items,
                            const runtime::GameSceneSession *session) {
    bool skeleton{};
    if (!RestoreDynamics(in, world) || !(in >> skeleton) || !bones_.empty())
      return false;
    if (skeleton) {
#if NEXORA_PRESENTATION_ENABLED
      std::ostringstream unused;
      unsigned count{};
      if (!Animation("animation_skeleton", in, unused, world, true) || !(in >> count) || count > 64)
        return false;
      for (unsigned i = 0; i < count; ++i)
        if (!Animation("animation_clip", in, unused, world, true))
          return false;
      if (!(in >> count) || count > clips_.size())
        return false;
      for (unsigned i = 0; i < count; ++i)
        if (!Animation("animation_transition", in, unused, world, true))
          return false;
#else
      return false;
#endif
    }
    return skin_.RestoreWeights(in, world, bones_, items, session);
  }
  void Save(std::ostream &out) const {
    out << ' ' << bodies_.size();
    for (auto &[id, b] : bodies_) {
      out << ' ' << id;
      SaveValues(out, b.velocity);
      SaveValues(out, b.momentum);
    }
    out << ' ' << bones_.size();
#if NEXORA_PRESENTATION_ENABLED
    for (auto &t : bind_)
      WritePose(out, t);
    out << ' ' << graph_.ActiveClip() << ' ' << elapsed_ << ' ' << previous_ << ' ' << previousTime_
        << ' ' << blend_ << ' ' << paused_;
#endif
    skin_.Save(out);
  }
  bool Restore(std::istream &in, [[maybe_unused]] bool direct = false) {
    std::size_t count{};
    if (!(in >> count) || count != bodies_.size())
      return false;
    for (auto &[id, b] : bodies_) {
      Id key{};
      if (!(in >> key) || key != id)
        return false;
      for (auto *v : {&b.velocity, &b.momentum})
        for (double &x : *v)
          if (!(in >> x) || !Bounded(std::abs(x), 1e40) || (!b.dynamic && x != 0))
            return false;
    }
    if (!(in >> count) || count != bones_.size())
      return false;
#if NEXORA_PRESENTATION_ENABLED
    for (std::size_t i = 0; i < bind_.size(); ++i) {
      auto &t = bind_[i];
      if (!ReadPose(in, t) || (drivesScale_[i] && !Extent({t.sx, t.sy, t.sz})))
        return false;
    }
    Id active{};
    if (!(in >> active >> elapsed_ >> previous_ >> previousTime_ >> blend_ >> paused_) ||
        !Bounded(elapsed_, 1e9) || !Bounded(previousTime_, 1e9) || !Bounded(blend_, 60) ||
        (!direct && bool(active) != bool(graph_.ActiveClip())) ||
        !graph_.RestorePlayback(active, elapsed_, previous_, previousTime_, blend_))
      return false;
#endif
    return skin_.Restore(in);
  }
  bool HasSkin() const { return skin_.Active(); }
  bool AttachSkin(Nexora::Presentation::SceneDrawData &draw, bool reduced,
                  std::vector<Nexora::Presentation::SceneVertex> &fallback) const {
    return skin_.Attach(draw, reduced, fallback);
  }
  bool Deform(std::span<runtime::StaticRenderItem> items, const runtime::World &world,
              Nexora::Presentation::RenderSurface *surface = nullptr) {
    return skin_.Apply(items, world, bones_, surface);
  }
  bool SkinCommand(const std::string &op, std::istream &in, std::ostream &out,
                   const runtime::World &world, std::span<const runtime::StaticRenderItem> items) {
    Reconcile(world);
    return skin_.Command(op, in, out, world, bones_, items);
  }
  void Reconcile(const runtime::World &world) {
    std::erase_if(bodies_, [&](auto &pair) {
      auto e = world.FindEntity(pair.first);
      return !e || e->parent;
    });
    PruneJoints();
    skin_.Prune(world);
#if NEXORA_PRESENTATION_ENABLED
    if (std::ranges::any_of(bones_, [&](Id id) { return !world.FindEntity(id); })) {
      skin_ = {};
      bones_.clear();
      parents_.clear();
      bind_.clear();
      drivesRotation_.fill(false);
      drivesScale_.fill(false);
      previousTime_ = blend_ = 0;
      previous_ = 0;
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
    if (op == "physics3d_surface" || op == "physics3d_angular" || op == "physics3d_impulse" ||
        op.starts_with("physics3d_joint"))
      return DynamicsCommand(op, in, out, world);
    if (op == "physics3d_remove") {
      Id id{};
      if (!(in >> id) || !End(in) || !bodies_.erase(id))
        return false;
      PruneJoints();
      return true;
    }
    if (op == "physics3d_velocity" || op == "physics3d_status") {
      Id id{};
      if (!(in >> id) || !bodies_.contains(id))
        return false;
      auto &b = bodies_.at(id);
      if (op == "physics3d_velocity") {
        Point velocity;
        if (!b.dynamic || !Read(in, velocity) || !End(in))
          return false;
        b.velocity = velocity;
      } else if (!End(in))
        return false;
      b.Orient(world.FindEntity(id)->transform);
      out << R"(,"friction":)" << b.friction << R"(,"restitution":)" << b.restitution;
      out << R"(,"mass":)" << b.mass << R"(,"damping":)" << b.damping << R"(,"momentum":)";
      VectorJson(out, b.momentum);
      out << R"(,"angularVelocity":)";
      VectorJson(out, b.InverseInertia(b.momentum));
      out << R"(,"torque":)";
      VectorJson(out, b.torque);
      out << R"(,"shape":")" << (b.radius ? "sphere" : "box") << R"(","velocity":[)"
          << b.velocity[0] << ',' << b.velocity[1] << ',' << b.velocity[2] << R"(],"dynamic":)"
          << (b.dynamic ? "true" : "false") << R"(,"trigger":)" << (b.trigger ? "true" : "false");
      return true;
    }
    if (op == "physics3d_body" || op == "physics3d_sphere") {
      Id id{};
      std::string mode;
      Body box;
      if (!(in >> id >> mode) ||
          (op == "physics3d_sphere" ? !Radius(in, box)
                                    : (!Read(in, box.extent) || !Extent(box.extent))) ||
          !Read(in, box.velocity) || !(in >> box.gravity >> box.trigger) || !End(in) ||
          !Bounded(std::abs(box.gravity), 1e6))
        return false;
      auto entity = world.FindEntity(id);
      if (!entity || entity->parent || std::ranges::find(bones_, id) != bones_.end() ||
          (!bodies_.contains(id) && bodies_.size() >= 128) ||
          (mode != "dynamic" && mode != "static"))
        return false;
      box.dynamic = mode == "dynamic";
      if (!box.dynamic)
        box.velocity = {};
      if (bodies_.erase(id))
        PruneJoints();
      bodies_[id] = box;
      return true;
    }
    Point origin{};
    if (!Read(in, origin))
      return false;
    if (op == "physics3d_overlap" || op == "physics3d_overlap_sphere") {
      Body volume;
      if (op == "physics3d_overlap_sphere" ? !Radius(in, volume)
                                           : (!Read(in, volume.extent) || !Extent(volume.extent)))
        return false;
      if (!End(in))
        return false;
      out << R"(,"ids":[)";
      bool comma = false;
      for (auto &[id, body] : bodies_) {
        body.Orient(world.FindEntity(id)->transform);
        if (Measure(body, volume, Center(world, id), origin).gap <= 1e-9) {
          out << (comma ? ",\"" : "\"") << id << '"';
          comma = true;
        }
      }
      out << ']';
      return true;
    }
#if NEXORA_GAMEPLAY_SIMULATION_ENABLED
    double distance{};
    Point v{};
    if (op == "physics3d_raycast" && Read(in, v) && (in >> distance) && End(in) &&
        Bounded(distance, 1e6) && distance > 0 && v != Point{}) {
      std::optional<runtime::PhysicsHit> hit;
      auto length = std::hypot(v[0], v[1], v[2]);
      if (!std::isfinite(length) || length < 1e-12)
        return false;
      for (auto &component : v)
        component /= length;
      for (auto &[id, b] : bodies_) {
        if (b.trigger)
          continue;
        auto center = Center(world, id);
        if (!b.radius) {
          b.Orient(world.FindEntity(id)->transform);
          Point n{};
          auto t = RayBox(b, center, origin, v, distance, n);
          if (t && (!hit || *t < hit->distance)) {
            auto p = Add(origin, Mul(v, *t));
            hit = runtime::PhysicsHit{id, *t, {p[0], p[1], p[2]}, { n[0], n[1], n[2] }};
          }
          continue;
        }
        double projection = 0, offset = -b.radius * b.radius;
        for (unsigned i = 0; i < 3; ++i) {
          double d = origin[i] - center[i];
          projection += d * v[i];
          offset += d * d;
        }
        double discriminant = projection * projection - offset;
        if (discriminant < 0)
          continue;
        double t = offset <= 0 ? 0 : -projection - std::sqrt(discriminant);
        if (t < 0 || t > distance || (hit && hit->distance <= t))
          continue;
        runtime::SimulationVector point{origin[0] + t * v[0], origin[1] + t * v[1],
                                        origin[2] + t * v[2]};
        runtime::SimulationVector normal{};
        if (offset > 0)
          normal = {(point.x - center[0]) / b.radius, (point.y - center[1]) / b.radius,
                    (point.z - center[2]) / b.radius};
        hit = runtime::PhysicsHit{id, t, point, normal};
      }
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
    if (bodies_.empty() && bones_.empty())
      return true;
    Reconcile(world);
    runtime::WorldCommandBuffer writes;
    std::map<Id, Point> centers;
    for (auto &[id, b] : bodies_) {
      centers[id] = Center(world, id);
      b.Orient(world.FindEntity(id)->transform);
      if (b.dynamic) {
        b.velocity[1] += b.gravity / 60.;
        b.momentum = Mul(Add(b.momentum, Mul(b.torque, 1. / 60)), std::exp(-b.damping / 60));
      }
    }
    Solve(centers);
    AdvanceBodies(world, centers, writes);
#if NEXORA_PRESENTATION_ENABLED
    if (!paused_ && graph_.ActiveClip()) {
      constexpr float dt = 1.F / 60;
      elapsed_ += dt;
      if (previous_) {
        previousTime_ += dt;
        if (elapsed_ >= blend_)
          previous_ = 0;
      }
      auto pose = graph_.Update(dt);
      if (pose.translations.size() != bones_.size())
        return false;
      for (std::size_t i = 0; i < bones_.size(); ++i) {
        auto id = bones_[i];
        auto p = pose.translations[i];
        auto t = SamplePose(graph_.ActiveClip(), elapsed_, i);
        if (previous_) {
          auto a = SamplePose(previous_, previousTime_, i);
          double alpha = elapsed_ / blend_;
          auto q = Interpolate(Rotation{a.qx, a.qy, a.qz, a.qw}, Rotation{t.qx, t.qy, t.qz, t.qw},
                               alpha);
          t.qx = q[0];
          t.qy = q[1];
          t.qz = q[2];
          t.qw = q[3];
          t.sx = std::lerp(a.sx, t.sx, alpha);
          t.sy = std::lerp(a.sy, t.sy, alpha);
          t.sz = std::lerp(a.sz, t.sz, alpha);
        }
        // Translation-only clips retain control of position alone.
        const auto &live = world.FindEntity(id)->transform;
        if (!drivesRotation_[i]) {
          t.qx = live.qx;
          t.qy = live.qy;
          t.qz = live.qz;
          t.qw = live.qw;
        }
        if (!drivesScale_[i]) {
          t.sx = live.sx;
          t.sy = live.sy;
          t.sz = live.sz;
        }
        writes.SetTransform(id, runtime::WithPosition(t, p.x, p.y, p.z));
      }
      if (auto edge = edges_.find(graph_.ActiveClip());
          edge != edges_.end() && elapsed_ + 1e-6F >= edge->second.after) {
        if (!Play(edge->second.to, edge->second.blend))
          return false;
      }
    }
#endif
    return !writes.Size() || writes.Apply(world);
  }
};
} // namespace nexora::player::control
