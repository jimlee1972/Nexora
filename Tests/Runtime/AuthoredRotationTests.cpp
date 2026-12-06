#include "Nexora/AnimationIntegration/AuthoredCharacterPlayer.h"
#include "Nexora/Runtime/Runtime.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <limits>
#include <new>
#include <stdexcept>
#include <string_view>
#include <utility>
namespace {
long allocation_failure_after = -1;
}
#if defined(__GNUC__)
__attribute__((visibility("default")))
#endif
void *operator new(std::size_t size) {
  if (allocation_failure_after == 0) {
    allocation_failure_after = -1;
    throw std::bad_alloc();
  }
  if (allocation_failure_after > 0)
    --allocation_failure_after;
  if (auto *p = std::malloc(size ? size : 1))
    return p;
  throw std::bad_alloc();
}
void *operator new[](std::size_t size) { return ::operator new(size); }
void operator delete(void *p) noexcept { std::free(p); }
void operator delete[](void *p) noexcept { std::free(p); }
void operator delete(void *p, std::size_t) noexcept { std::free(p); }
void operator delete[](void *p, std::size_t) noexcept { std::free(p); }
using namespace nexora;
using namespace nexora::animation;
using namespace nexora::animation::integration;
using namespace nexora::runtime;
namespace {
void Require(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}
void Near(double a, double b, double tolerance = 5e-5) {
  Require(std::isfinite(a) && std::abs(a - b) < tolerance, "authored rotation numeric mismatch");
}
math::Quaternion Axis(unsigned axis, double angle) {
  std::array<float, 4> q{0, 0, 0, float(std::cos(angle / 2))};
  q[axis] = float(std::sin(angle / 2));
  return {q[0], q[1], q[2], q[3]};
}
math::Quaternion Product(math::Quaternion a, math::Quaternion b) {
  return {
      a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
      a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
bool Exact(math::Quaternion a, math::Quaternion b) {
  return std::bit_cast<std::array<std::uint32_t, 4>>(a) ==
         std::bit_cast<std::array<std::uint32_t, 4>>(b);
}
void RotationNear(math::Quaternion a, math::Quaternion b) {
  const double norm =
      std::hypot(std::hypot(double(a.x), double(a.y)), std::hypot(double(a.z), double(a.w)));
  Near(norm, 1, 2e-6);
  const double sign =
      double(a.x) * b.x + double(a.y) * b.y + double(a.z) * b.z + double(a.w) * b.w < 0 ? -1 : 1;
  Near(a.x, sign * b.x);
  Near(a.y, sign * b.y);
  Near(a.z, sign * b.z);
  Near(a.w, sign * b.w);
}
AnimationPoseStorage Poses(unsigned axis = 1, unsigned frames = 17) {
  std::vector<JointPose> poses(std::size_t(frames) * 2);
  for (unsigned f = 0; f < frames; ++f) {
    const double t = double(f) / std::max(1U, frames - 1);
    auto &a = poses[f * 2], &b = poses[f * 2 + 1];
    a.translation = {float(10 + t), 0, 0};
    a.rotation = Product(Axis(axis, .8 * t + .2),
                         Axis((axis + 1) % 3, .15 * std::sin(3.141592653589793 * t)));
    b.translation = {0, float(1 + .2 * t), 0};
    b.rotation = Axis(0, .25 * t);
    b.scale = {float(1 + .1 * t), 1, 1};
  }
  AnimationPoseStorage result;
  Require(result.Build(2, poses), "real compressed root-child poses");
  return result;
}
std::vector<AuthoredCharacterClip> Clips() {
  std::vector<AuthoredCharacterClip> clips;
  for (unsigned id = 1; id <= 3; ++id) {
    AuthoredCharacterClip c;
    c.id = id;
    c.duration = id == 3 ? .5 : 1;
    c.looping = id != 3;
    c.poses = Poses(id % 3);
    c.root_source = AuthoredRootSource::CompressedPoseTranslation;
    c.rotation_source = AuthoredRootRotationSource::CompressedPoseRotation;
    if (id == 3) {
      RootRotationTrack r;
      const std::array keys{RootRotationKey{0, Axis(2, .3)}, RootRotationKey{.25, Axis(0, .9)},
                            RootRotationKey{.5, Axis(1, 1.1)}};
      Require(r.Build(.5, keys), "separate noncommuting root source");
      c.root_rotation = std::move(r);
      c.rotation_source = AuthoredRootRotationSource::SeparateTrack;
    } else
      c.sync_markers = {{"L", 0}, {"R", .5}};
    ClipEventTrack events;
    const std::array keys{ClipEventKey{0, id * 10, 100 + id},
                          ClipEventKey{c.duration * .25, id * 10 + 1, 200 + id},
                          ClipEventKey{c.duration * (id == 3 ? 1 : .75), id * 10 + 2, 300 + id}};
    Require(events.Build(c.duration, c.looping, keys), "authored selected events");
    c.events = std::move(events);
    clips.push_back(std::move(c));
  }
  return clips;
}
RootRotationTrack Track(const AuthoredCharacterClip &c) {
  if (c.root_rotation)
    return *c.root_rotation;
  RootRotationTrack r;
  Require(r.BuildFromPoseStorage(c.duration, c.poses), "rotation reference source");
  return r;
}
bool Bind(AuthoredCharacterPlayer &p, std::span<const AuthoredCharacterClip> clips,
          std::uint64_t generation = 1, AuthoredCharacterConfig config = {},
          std::span<const AuthoredCharacterLayer> layers = {}) {
  const std::array<std::int32_t, 2> parents{-1, 0};
  std::array<math::Matrix4, 2> inverse{};
  inverse[1](1, 3) = -1;
  return p.Bind(generation, 77, parents, inverse, clips, config, {}, layers);
}
void Ground(PhysicsWorld &p) {
  Require(p.AddBody({1, {-1000, -1, -1000}, {1000, 0, 1000}, false, false, {}}), "actual floor");
}
bool SameActor(const CharacterState &a, const CharacterState &b) {
  return a.position == b.position && a.velocity == b.velocity && a.ground == b.ground &&
         a.ground_body == b.ground_body && a.crouched == b.crouched;
}
std::array<float, 10> Fields(const JointPose &p) {
  return {p.translation.x, p.translation.y, p.translation.z, p.rotation.x, p.rotation.y,
          p.rotation.z,    p.rotation.w,    p.scale.x,       p.scale.y,    p.scale.z};
}
bool SameFrame(const AuthoredCharacterFrame &a, const AuthoredCharacterFrame &b) {
  if (a.tick != b.tick || a.clip != b.clip || a.clip_seconds != b.clip_seconds ||
      a.events != b.events || a.layers != b.layers || a.synchronization != b.synchronization ||
      a.switched != b.switched || a.completed != b.completed ||
      a.streaming_pending != b.streaming_pending || a.world_root_motion != b.world_root_motion ||
      !Exact(a.root_rotation, b.root_rotation) ||
      a.pose.skinning_matrices != b.pose.skinning_matrices ||
      a.pose.joints.size() != b.pose.joints.size() ||
      a.movement.requested_motion != b.movement.requested_motion ||
      a.movement.actual_motion != b.movement.actual_motion ||
      a.movement.motion_error != b.movement.motion_error)
    return false;
  for (unsigned j = 0; j < a.pose.joints.size(); ++j)
    if (Fields(a.pose.joints[j]) != Fields(b.pose.joints[j]))
      return false;
  return true;
}
void InPlace(const AuthoredCharacterFrame &f) {
  Require(Exact(f.pose.joints[0].rotation, {}) && f.pose.joints[0].translation.x == 0 &&
              f.pose.root_motion.x == 0 && f.pose.root_motion.y == 0 && f.pose.root_motion.z == 0,
          "one root authority");
  const math::Matrix4 identity;
  for (unsigned n = 0; n < 16; ++n)
    Near(f.pose.skinning_matrices[0][n], identity[n]);
}
void Publish(World &w, Id id, const CharacterState &a, math::Quaternion q) {
  auto t = WithPosition(w.FindEntity(id)->transform, a.position.x, a.position.y, a.position.z);
  t.qx = q.x;
  t.qy = q.y;
  t.qz = q.z;
  t.qw = q.w;
  Require(w.SetTransforms(std::array{TransformWrite{id, t}}), "explicit World publication");
  const auto &actual = w.FindEntity(id)->transform;
  Require(actual.sx == 2 && actual.sy == 3 && actual.sz == -4, "World scale preserved");
}
void Model() {
  const auto clips = Clips();
  PhysicsWorld physics;
  Ground(physics);
  CharacterController controller;
  for (unsigned n = 0; n < 2048; ++n) {
    AuthoredCharacterPlayer p;
    Require(Bind(p, clips), "authored catalog");
    CharacterState a;
    auto q = Axis(0, .03 * (n % 19));
    auto step = [&](AuthoredClipCommand c, std::uint64_t tick, double seconds, bool ready = true) {
      const auto before = q;
      const auto clock = p.CurrentTime();
      const auto selected = p.CurrentClip();
      const bool switched = !selected || *selected != c.clip || c.restart;
      double begin = switched ? c.start_seconds : clock;
      const auto &clip = clips[c.clip - 1];
      const double end = clip.looping ? begin + seconds : std::min(clip.duration, begin + seconds);
      auto expected = before;
      if (ready && seconds > 0)
        expected = Product(before, *Track(clip).Delta(begin, end, clip.looping));
      auto f = p.TickOriented(a, q, c, tick, seconds, .03 * (n % 13), physics, controller, ready);
      Require(bool(f), "authored oriented interval");
      InPlace(*f);
      RotationNear(q, expected);
      if (!ready || !seconds)
        Require(Exact(q, before) && Exact(f->root_rotation, {}), "hold/zero exact rotation");
      return *f;
    };
    step({1}, 1, 0);
    step({1}, 2, .75);
    step({1}, 3, .5);
    const auto clock = p.CurrentTime();
    const auto pos = a.position;
    auto held = step({2}, 4, .5, false);
    Require(held.streaming_pending && held.clip == 1 && held.events.empty() && a.position == pos &&
                p.CurrentTime() == clock,
            "hold never queues incoming authority");
    step({1}, 5, 0);
    step({2, .375, .2}, 6, .125);
    step({2}, 7, .25);
    auto clone = p.Clone();
    auto b = a;
    auto qb = q;
    const auto f = step({3, .125, .2}, 8, .5);
    const auto copy =
        clone->TickOriented(b, qb, {3, .125, .2}, 8, .5, .03 * (n % 13), physics, controller);
    Require(copy && SameFrame(f, *copy) && SameActor(a, b) && Exact(q, qb) && f.completed,
            "owning interruption replay");
    const auto terminal = q;
    const auto terminal_frame = step({3}, 9, .125);
    Require(Exact(q, terminal) && terminal_frame.events.empty(), "nonloop endpoint applied once");
    World w;
    const auto scene = w.LoadScene("Authored rotation");
    const auto id = w.CreateEntity(scene).id;
    Transform t;
    t.sx = 2;
    t.sy = 3;
    t.sz = -4;
    Require(w.SetTransforms(std::array{TransformWrite{id, t}}), "world scale seed");
    Publish(w, id, a, q);
    Require(p.Seek(.25) && p.LastTick() == 9 &&
                !p.TickOriented(a, q, {3}, 9, 0, 0, physics, controller),
            "seek retains tick fence");
    Require(bool(p.TickOriented(a, q, {3}, 10, 0, 0, physics, controller)), "seek zero bootstrap");
  }
  AuthoredCharacterLayer layer;
  layer.additive.id = 9;
  layer.duration = 1;
  layer.looping = true;
  layer.additive.poses = Poses(2);
  layer.additive.reference.resize(2);
  AuthoredCharacterPlayer layered;
  Require(Bind(layered, clips, 1, {}, std::span(&layer, 1)), "layered rotation catalog");
  CharacterState a;
  math::Quaternion q;
  const std::array layers{AuthoredLayerCommand{9, 0, .5}};
  Require(bool(layered.TickOriented(a, q, {1}, 1, 0, 0, physics, controller, true, {}, layers)),
          "layered bootstrap");
  Require(bool(layered.TickOriented(a, q, {1}, 2, .25, 0, physics, controller, true, {}, layers)),
          "layer history");
  auto entry = layered.TickOriented(a, q, {2, 0, .2, false, AuthoredClipSync::MarkersOrPhase}, 3,
                                    .125, 0, physics, controller, true, {}, layers);
  Require(entry && entry->synchronization && entry->synchronization->marker_synced &&
              entry->synchronization->incoming_seconds == .25 && entry->layers.size() == 1,
          "marker entry and additive ownership");
  InPlace(*entry);
  PhysicsWorld wall;
  Ground(wall);
  Require(wall.AddBody({2, {.8, 0, -10}, {1, 3, 10}, false, false, {}}), "real wall");
  AuthoredCharacterPlayer blocked;
  Require(Bind(blocked, clips), "wall catalog");
  CharacterState s;
  math::Quaternion rotation;
  Require(bool(blocked.TickOriented(s, rotation, {1}, 1, 0, 0, wall, controller)),
          "wall bootstrap");
  auto f = blocked.TickOriented(s, rotation, {1}, 2, 1, 0, wall, controller);
  Require(f && f->movement.actual_motion.x < f->movement.requested_motion.x,
          "collision remains translation authority");
  RotationNear(rotation, *Track(clips[0]).Delta(0, 1, true));
  std::cout << "AUTHORED_ROTATION_MODEL replay2048=1 catalog=1 compressed=1 separate=1 "
               "selected_interval=1 loop=1 endpoint_once=1 interruption=1 owning=1 hold=1 "
               "zero_time=1 no_catchup=1 root_stripped=1 marker_entry=1 additive=1 actual_motor=1 "
               "collision=1 world_publication=1 scale_preserved=1 seek_fence=1\n";
}
void Limits() {
  auto clips = Clips();
  PhysicsWorld physics;
  Ground(physics);
  CharacterController controller;
  CharacterState actor;
  math::Quaternion q;
  AuthoredCharacterPlayer p;
  Require(Bind(p, clips), "limits catalog");
  Require(!p.Tick(actor, {1}, 1, 0, 0, physics, controller) &&
              !p.TickOriented(actor, q, {1}, 1, .1, 0, physics, controller),
          "explicit style and zero bootstrap");
  Require(bool(p.TickOriented(actor, q, {1}, 1, 0, 0, physics, controller)) &&
              bool(p.TickOriented(actor, q, {1}, 2, .25, 0, physics, controller)),
          "limit baseline");
  for (unsigned n = 0; n < 6; ++n) {
    auto bad = clips;
    if (n == 0)
      bad[0].rotation_source = static_cast<AuthoredRootRotationSource>(99);
    if (n == 1)
      bad[0].rotation_source = AuthoredRootRotationSource::SeparateTrack;
    if (n == 2) {
      bad[0].rotation_source = AuthoredRootRotationSource::None;
      bad[0].root_rotation = Track(clips[0]);
    }
    if (n == 3)
      bad[0].root_rotation = Track(clips[0]);
    if (n == 4)
      bad[2].duration = .75;
    if (n == 5) {
      bad[0].rotation_source = AuthoredRootRotationSource::SeparateTrack;
      bad[0].root_rotation = RootRotationTrack{};
    }
    Require(!Bind(p, bad, 2) && p.Generation() == 1 && p.CurrentTime() == .25 && p.LastTick() == 2,
            "source admission preserves owner");
  }
  auto maximal = clips;
  maximal[0].poses = Poses(1, 4096);
  AuthoredCharacterPlayer maximum_player;
  Require(Bind(maximum_player, maximal), "4096 compressed keys admitted through catalog");
  AnimationPoseStorage oversized;
  const std::vector<JointPose> too_many(4097 * 2);
  Require(!oversized.Build(2, too_many), "pose storage enforces extraction frame bound");
  const auto before = actor;
  const auto before_q = q;
  for (auto invalid : {math::Quaternion{0, 0, 0, 0}, math::Quaternion{0, 0, 0, 2},
                       math::Quaternion{NAN, 0, 0, 1}}) {
    allocation_failure_after = 0;
    const auto f = p.TickOriented(actor, invalid, {2}, 3, .125, 0, physics, controller);
    allocation_failure_after = -1;
    Require(!f && p.CurrentTime() == .25 && p.LastTick() == 2 && SameActor(actor, before) &&
                Exact(q, before_q),
            "unit guards before allocation");
  }
  auto legacy_clips = clips;
  for (auto &c : legacy_clips) {
    c.root_rotation.reset();
    c.rotation_source = AuthoredRootRotationSource::None;
  }
  AuthoredCharacterPlayer legacy;
  Require(Bind(legacy, legacy_clips), "legacy catalog defaults");
  CharacterState l;
  Require(bool(legacy.Tick(l, {1}, 1, 0, 0, physics, controller)) &&
              !legacy.TickOriented(l, q, {1}, 2, .1, 0, physics, controller),
          "mixed playback styles refused");
  Require(legacy.Seek(0) && bool(legacy.TickOriented(l, q, {1}, 2, 0, 0, physics, controller)),
          "seek opens explicit new zero-time style");
  Require(!legacy.Tick(l, {1}, 3, 0, 0, physics, controller), "reverse style mixing refused");
  legacy.Reset();
  Require(legacy.LastTick() == 2 && !legacy.Tick(l, {1}, 2, 0, 0, physics, controller) &&
              bool(legacy.Tick(l, {1}, 3, 0, 0, physics, controller)),
          "reset preserves fence");
  auto reference = p.Clone();
  auto expected_actor = actor;
  auto expected_q = q;
  const auto expected = reference->TickOriented(expected_actor, expected_q, {2, .125, .2}, 3, .125,
                                                0, physics, controller);
  Require(bool(expected), "transition reference");
  bool done = false;
  unsigned failures = 0;
  for (long allowed = 0; allowed < 256 && !done; ++allowed) {
    auto trial = p.Clone();
    auto state = actor;
    auto orientation = q;
    allocation_failure_after = allowed;
    try {
      const auto f =
          trial->TickOriented(state, orientation, {2, .125, .2}, 3, .125, 0, physics, controller);
      allocation_failure_after = -1;
      Require(f && SameFrame(*f, *expected) && SameActor(state, expected_actor) &&
                  Exact(orientation, expected_q),
              "allocation success equals pristine");
      done = true;
    } catch (const std::bad_alloc &) {
      allocation_failure_after = -1;
      ++failures;
      Require(trial->CurrentTime() == .25 && trial->CurrentClip() == 1 && trial->LastTick() == 2 &&
                  SameActor(state, actor) && Exact(orientation, q),
              "whole tick rollback");
      const auto f =
          trial->TickOriented(state, orientation, {2, .125, .2}, 3, .125, 0, physics, controller);
      Require(f && SameFrame(*f, *expected) && SameActor(state, expected_actor) &&
                  Exact(orientation, expected_q),
              "same-tick full history retry");
    }
  }
  Require(done && failures >= 8, "all staged allocation points swept");
  done = false;
  failures = 0;
  for (long allowed = 0; allowed < 192 && !done; ++allowed) {
    auto trial = p.Clone();
    allocation_failure_after = allowed;
    try {
      const auto ok = Bind(*trial, clips, 2);
      allocation_failure_after = -1;
      Require(ok, "bind success");
      done = true;
    } catch (const std::bad_alloc &) {
      allocation_failure_after = -1;
      ++failures;
      Require(trial->Generation() == 1 && trial->CurrentTime() == .25 && trial->LastTick() == 2,
              "bind allocation rollback");
      Require(Bind(*trial, clips, 2), "same-generation bind retry");
    }
  }
  Require(done && failures > 0, "complete rotation-source bind allocation sweep");
  AuthoredCharacterPlayer quota;
  Require(Bind(quota, clips, 1, {1, 1}), "event quota binding");
  CharacterState s;
  math::Quaternion r;
  Require(bool(quota.TickOriented(s, r, {1}, 1, 0, 0, physics, controller)), "quota bootstrap");
  Require(!quota.TickOriented(s, r, {1}, 2, .875, 0, physics, controller) &&
              quota.LastTick() == 1 && Exact(r, {}),
          "quota refuses all rotation and events");
  Require(bool(quota.TickOriented(s, r, {1}, 2, .125, 0, physics, controller)),
          "quota same tick retry");
  auto bad_actor = actor;
  bad_actor.position.x = std::numeric_limits<double>::max();
  auto trial = p.Clone();
  auto orientation = q;
  Require(!trial->TickOriented(bad_actor, orientation, {1}, 3, 1, 0, physics, controller, true,
                               {std::numeric_limits<double>::max(), 0, 0}) &&
              trial->LastTick() == 2 && Exact(orientation, q),
          "motor overflow never publishes rotation");
  Require(Bind(p, clips, 2) && p.LastTick() == 2 &&
              !p.TickOriented(actor, q, {1}, 3, .1, 0, physics, controller) &&
              bool(p.TickOriented(actor, q, {1}, 3, 0, 0, physics, controller)),
          "rebind keeps fence and bootstrap");
  auto moved = std::move(p);
  Require(p.Generation() == 0 && !p.LastTick() && moved.Generation() == 2, "move owns playback");
  std::cout << "AUTHORED_ROTATION_LIMITS source_admission=1 frame_bound=1 unit_preflight=1 "
               "explicit_style=1 style_epoch=1 bootstrap=1 tick_allocation=1 bind_allocation=1 "
               "whole_state=1 same_tick_retry=1 event_quota=1 motor_overflow=1 seek_reset_fence=1 "
               "rebind_fence=1 owning_move=1\n";
}
void Quad(math::Quaternion q) {
  std::cout << '[' << q.x << ',' << q.y << ',' << q.z << ',' << q.w << ']';
}
template <class T> void Matrix(const std::array<T, 16> &m) {
  std::cout << '[';
  for (unsigned n = 0; n < 16; ++n) {
    if (n)
      std::cout << ',';
    std::cout << m[n];
  }
  std::cout << ']';
}
void Wire() {
  const auto clips = Clips();
  unsigned id{};
  math::Quaternion initial;
  double first{}, second{}, yaw{};
  while (std::cin >> id >> initial.x >> initial.y >> initial.z >> initial.w >> first >> second >>
         yaw) {
    AuthoredCharacterPlayer p;
    Require(Bind(p, clips), "wire catalog");
    CharacterState a;
    auto q = initial;
    PhysicsWorld physics;
    Ground(physics);
    CharacterController controller;
    World w;
    const auto scene = w.LoadScene("Authored rotation producer");
    const auto entity = w.CreateEntity(scene).id;
    Transform t;
    t.sx = 2;
    t.sy = 3;
    t.sz = -4;
    Require(w.SetTransforms(std::array{TransformWrite{entity, t}}), "wire World scale");
    for (unsigned phase = 0; phase < 9; ++phase) {
      AuthoredClipCommand command{phase >= 5 ? 3U : phase >= 3 ? 2U : 1U};
      command.transition_seconds = 0;
      if (phase == 3 || phase == 4)
        command.start_seconds = .375;
      if (phase == 5)
        command.start_seconds = .125;
      const double seconds = phase == 1   ? first
                             : phase == 2 ? second
                             : phase == 3 ? .5
                             : phase == 4 ? .125
                             : phase == 5 ? .5
                             : phase == 6 ? .125
                             : phase == 8 ? .75
                                          : 0;
      if (phase == 8) {
        command.clip = 1;
        command.start_seconds = .75;
        command.restart = true;
      }
      const auto f =
          p.TickOriented(a, q, command, phase + 1, seconds, yaw, physics, controller, phase != 3);
      Require(bool(f), "wire oriented playback");
      Publish(w, entity, a, q);
      const auto matrix = w.WorldMatrix(entity);
      Require(bool(matrix), "actual World matrix");
      std::cout << std::setprecision(17) << "{\"id\":" << id << ",\"phase\":" << phase
                << ",\"tick\":" << *p.LastTick() << ",\"clip\":" << f->clip
                << ",\"clock\":" << p.CurrentTime() << ",\"position\":[" << a.position.x << ','
                << a.position.y << ',' << a.position.z << "],\"orientation\":";
      Quad(q);
      std::cout << ",\"root_delta\":";
      Quad(f->root_rotation);
      std::cout << ",\"root_motion\":[" << f->world_root_motion.x << ',' << f->world_root_motion.y
                << ',' << f->world_root_motion.z << "],\"root_joint\":";
      Quad(f->pose.joints[0].rotation);
      std::cout << ",\"root_palette\":";
      Matrix(f->pose.skinning_matrices[0].values);
      std::cout << ",\"child_palette\":";
      Matrix(f->pose.skinning_matrices[1].values);
      std::cout << ",\"world_matrix\":";
      Matrix(*matrix);
      std::cout << ",\"hold\":" << f->streaming_pending << ",\"completed\":" << f->completed
                << ",\"events\":[";
      for (unsigned e = 0; e < f->events.size(); ++e) {
        if (e)
          std::cout << ',';
        const auto &v = f->events[e];
        std::cout << '[' << v.id << ',' << v.payload << ',' << v.clip_seconds << ','
                  << v.elapsed_seconds << ',' << v.cycle << ']';
      }
      std::cout << "],\"raw\":[";
      if (phase == 0)
        for (unsigned c = 0; c < 3; ++c) {
          if (c)
            std::cout << ',';
          std::cout << '\"';
          for (auto byte : clips[c].poses.Bytes())
            std::cout << std::hex << std::setw(2) << std::setfill('0') << unsigned(byte)
                      << std::dec;
          std::cout << '\"';
        }
      std::cout << "]}\n";
    }
  }
}
} // namespace
int main(int argc, char **argv) {
  try {
    const std::string_view mode = argc > 1 ? argv[1] : "";
    if (mode == "model")
      Model();
    else if (mode == "limits")
      Limits();
    else if (mode == "wire")
      Wire();
    else
      return 2;
    return 0;
  } catch (const std::exception &e) {
    allocation_failure_after = -1;
    std::cerr << e.what() << '\n';
    return 1;
  }
}
