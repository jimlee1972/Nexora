#include "Nexora/AnimationIntegration/OrientedCharacterRuntime.h"
#include "Nexora/Runtime/Runtime.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <limits>
#include <new>
#include <numeric>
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
void Require(bool ok, const char *message) {
  if (!ok)
    throw std::runtime_error(message);
}
math::Quaternion Axis(unsigned axis, double angle) {
  std::array<float, 4> q{0, 0, 0, float(std::cos(angle / 2))};
  q[axis] = float(std::sin(angle / 2));
  return {q[0], q[1], q[2], q[3]};
}
void Near(math::Quaternion a, math::Quaternion b) {
  const double an =
      std::hypot(std::hypot(double(a.x), double(a.y)), std::hypot(double(a.z), double(a.w)));
  const double bn =
      std::hypot(std::hypot(double(b.x), double(b.y)), std::hypot(double(b.z), double(b.w)));
  Require(std::isfinite(an) && std::abs(an - 1) < 2e-6, "finite unit rotation");
  const double sign =
      double(a.x) * b.x + double(a.y) * b.y + double(a.z) * b.z + double(a.w) * b.w < 0 ? -1 : 1;
  const std::array<double, 4> av{a.x, a.y, a.z, a.w}, bv{b.x, b.y, b.z, b.w};
  for (unsigned n = 0; n < 4; ++n)
    Require(std::abs(av[n] / an - sign * bv[n] / bn) < 4e-5,
            "rotation composition/reference mismatch");
}
AnimationPoseStorage Poses(unsigned frames = 17, unsigned joints = 2) {
  std::vector<JointPose> values(std::size_t(frames) * joints);
  for (unsigned f = 0; f < frames; ++f) {
    const double t = double(f) / std::max(1U, frames - 1);
    auto &root = values[std::size_t(f) * joints];
    root.translation = {float(10 + t), 0, 0};
    root.rotation = Axis(1, t * .8);
    for (unsigned j = 1; j < joints; ++j) {
      auto &child = values[std::size_t(f) * joints + j];
      child.translation = {0, float(1 + .2 * t), 0};
      child.rotation = Axis(0, .25 * std::sin(t * 3.141592653589793));
      child.scale = {float(1 + .1 * t), 1, 1};
    }
  }
  AnimationPoseStorage result;
  Require(result.Build(joints, values), "actual compressed oriented fixture");
  return result;
}
std::vector<JointPose> Sample(const AnimationPoseStorage &storage, double time) {
  auto pose = storage.Sample((time - std::floor(time)) * (storage.FrameCount() - 1));
  Require(bool(pose), "actual compressed sample");
  return std::move(*pose);
}
RootTranslationWarp Translation(const AnimationPoseStorage &storage, float target = 2) {
  RootTranslationTrack track;
  Require(track.BuildFromPoseStorage(1, storage), "actual extracted translation");
  RootTranslationWarp warp;
  Require(warp.Bind(track, 0, 1, true, {}, {target, 0, 0}, 0), "translation warp");
  return warp;
}
RootRotationWarp Rotation(const AnimationPoseStorage &storage, math::Quaternion start = {},
                          math::Quaternion target = Axis(1, 1.2)) {
  RootRotationTrack track;
  Require(track.BuildFromPoseStorage(1, storage), "actual extracted rotation");
  RootRotationWarp warp;
  Require(warp.Bind(track, 0, 1, true, start, target), "rotation warp");
  return warp;
}
bool Bind(OrientedCharacterRuntime &owner, const AnimationPoseStorage &storage, double time = 0,
          math::Quaternion reference = {}) {
  const std::array<std::int32_t, 2> parents{-1, 0};
  std::array<math::Matrix4, 2> inverse{};
  inverse[1](1, 3) = -1;
  return owner.Bind(77, parents, inverse, Translation(storage), Rotation(storage), time, {},
                    reference);
}
void Ground(PhysicsWorld &world) {
  Require(world.AddBody({1, {-100, -1, -100}, {100, 0, 100}, false, false, {}}), "real ground");
}
bool QuatSame(math::Quaternion a, math::Quaternion b) {
  return std::bit_cast<std::array<std::uint32_t, 4>>(a) ==
         std::bit_cast<std::array<std::uint32_t, 4>>(b);
}
bool SameActor(const CharacterState &a, const CharacterState &b) {
  return a.position == b.position && a.velocity == b.velocity && a.ground == b.ground &&
         a.crouched == b.crouched && a.ground_body == b.ground_body;
}
std::array<float, 10> Fields(const JointPose &p) {
  return {p.translation.x, p.translation.y, p.translation.z, p.rotation.x, p.rotation.y,
          p.rotation.z,    p.rotation.w,    p.scale.x,       p.scale.y,    p.scale.z};
}
bool SameFrame(const OrientedCharacterFrame &a, const OrientedCharacterFrame &b) {
  const auto &x = a.character, &y = b.character;
  if (x.tick != y.tick || x.clip_seconds != y.clip_seconds ||
      x.streaming_pending != y.streaming_pending || !QuatSame(a.world_rotation, b.world_rotation) ||
      !QuatSame(a.root_rotation, b.root_rotation) || x.pose.skeleton != y.pose.skeleton ||
      x.pose.skinning_matrices != y.pose.skinning_matrices ||
      x.pose.joints.size() != y.pose.joints.size())
    return false;
  for (unsigned n = 0; n < x.pose.joints.size(); ++n)
    if (Fields(x.pose.joints[n]) != Fields(y.pose.joints[n]))
      return false;
  return x.pose.root_motion.x == y.pose.root_motion.x &&
         x.pose.root_motion.y == y.pose.root_motion.y &&
         x.pose.root_motion.z == y.pose.root_motion.z &&
         x.movement.requested_motion == y.movement.requested_motion &&
         x.movement.actual_motion == y.movement.actual_motion &&
         x.movement.motion_error == y.movement.motion_error &&
         x.movement.ground == y.movement.ground;
}
void NearValue(double a, double b) {
  Require(std::isfinite(a) && std::abs(a - b) < 3e-5, "independent oriented value mismatch");
}
void InPlace(const OrientedCharacterFrame &f) {
  Near(f.character.pose.joints[0].rotation, {});
  const math::Matrix4 identity;
  for (unsigned n = 0; n < 16; ++n)
    NearValue(f.character.pose.skinning_matrices[0][n], identity.values[n]);
}
double RootValue(const AnimationPoseStorage &storage, double time, bool rotation) {
  const auto bytes = storage.Bytes();
  const double cycle = std::floor(time), frame = (time - cycle) * (storage.FrameCount() - 1);
  const unsigned left = unsigned(std::floor(frame)),
                 right = std::min(left + 1, storage.FrameCount() - 1);
  auto word = [&](std::size_t at) { return unsigned(bytes[at]) + (unsigned(bytes[at + 1]) << 8); };
  auto value = [&](unsigned f) {
    const auto at = 16 + storage.JointCount() * 48 + std::size_t(f) * storage.JointCount() * 20;
    if (!rotation)
      return double(float(10 + double(word(at)) / 65535));
    const auto y = word(at + 8), w = word(at + 12);
    const int iy = y < 32768 ? int(y) : int(y) - 65536, iw = w < 32768 ? int(w) : int(w) - 65536;
    return 2 * std::atan2(double(iy), double(iw));
  };
  const auto first = value(0), last = value(storage.FrameCount() - 1);
  return cycle * (last - first) + std::lerp(value(left), value(right), frame - left) - first;
}
void Publish(World &world, Id entity, const CharacterState &state, math::Quaternion orientation) {
  auto transform = WithPosition(world.FindEntity(entity)->transform, state.position.x,
                                state.position.y, state.position.z);
  transform.qx = orientation.x;
  transform.qy = orientation.y;
  transform.qz = orientation.z;
  transform.qw = orientation.w;
  Require(world.SetTransforms(std::array{TransformWrite{entity, transform}}),
          "explicit World transform publication");
  const auto actual = world.FindEntity(entity)->transform;
  Require(actual.x == state.position.x && actual.y == state.position.y &&
              actual.z == state.position.z,
          "world position matches resolved actor");
  Require(actual.sx == 2 && actual.sy == 3 && actual.sz == -4, "world scale retained");
  Near({float(actual.qx), float(actual.qy), float(actual.qz), float(actual.qw)}, orientation);
}
void Model() {
  const auto storage = Poses();
  PhysicsWorld physics;
  Ground(physics);
  CharacterController controller;
  OrientedCharacterRuntime owner;
  Require(Bind(owner, storage), "oriented owner");
  CharacterState state;
  math::Quaternion orientation{};
  Require(!owner.Tick(state, orientation, Sample(storage, .25), .25, physics, controller, 1) &&
              !owner.LastTick(),
          "positive bootstrap rejected without moving");
  auto bootstrap = owner.Tick(state, orientation, Sample(storage, 0), 0, physics, controller, 1);
  Require(bool(bootstrap), "zero bootstrap");
  InPlace(*bootstrap);
  World world;
  const auto scene = world.LoadScene("Oriented character");
  const auto entity = world.CreateEntity(scene).id;
  Transform initial;
  initial.sx = 2;
  initial.sy = 3;
  initial.sz = -4;
  Require(world.SetTransforms(std::array{TransformWrite{entity, initial}}), "reference entity");
  std::optional<OrientedCharacterFrame> retained;
  std::vector<std::array<float, 16>> saved;
  const auto end_yaw = RootValue(storage, 1, true);
  for (unsigned n = 1; n <= 2048; ++n) {
    const double time = double(n) / 512;
    auto frame =
        owner.Tick(state, orientation, Sample(storage, time), 1. / 512, physics, controller, n + 1);
    Require(bool(frame), "real motor/pose/rotation tick");
    InPlace(*frame);
    const double u = std::min(1., time), weight = u * u * (3 - 2 * u);
    Near(orientation, Axis(1, RootValue(storage, time, true) + (1.2 - end_yaw) * weight));
    NearValue(state.position.x, RootValue(storage, time, false) + weight);
    Require(state.position.y == 0 && state.ground == CharacterGroundState::OnGround,
            "actual floor authority");
    Publish(world, entity, state, orientation);
    if (n == 1) {
      retained = *frame;
      saved = frame->character.pose.skinning_matrices;
    }
  }
  Require(retained && retained->character.pose.skinning_matrices == saved && owner.Seek(.5),
          "owning output survives seek");
  Require(retained->character.pose.skinning_matrices == saved, "retained palette lifetime");
  OrientedCharacterRuntime held;
  Require(Bind(held, storage), "held owner");
  CharacterState actor;
  math::Quaternion q{};
  Require(bool(held.Tick(actor, q, Sample(storage, 0), 0, physics, controller, 1)),
          "held bootstrap");
  auto first = held.Tick(actor, q, Sample(storage, .25), .25, physics, controller, 2);
  Require(bool(first), "first interval");
  const auto before = actor.position;
  const auto old_q = q;
  auto pending = held.Tick(actor, q, Sample(storage, .75), 4, physics, controller, 3, false);
  Require(pending && pending->character.streaming_pending && held.Time() == .25 &&
              actor.position == before && QuatSame(q, old_q) &&
              pending->character.pose.skinning_matrices == first->character.pose.skinning_matrices,
          "hold freezes pose/position/rotation/clock");
  Near(pending->root_rotation, {});
  auto resumed = held.Tick(actor, q, Sample(storage, .5), .25, physics, controller, 4);
  Require(bool(resumed) && held.Time() == .5, "resume consumes only own interval");
  NearValue(actor.position.x, RootValue(storage, .5, false) + .5);
  q = {-q.x, -q.y, -q.z, -q.w};
  const auto sign = q;
  const auto old_actor = actor;
  auto zero = held.Tick(actor, q, Sample(storage, .5), 0, physics, controller, 5);
  Require(zero && QuatSame(q, sign) && SameActor(actor, old_actor),
          "zero-time preserves actor and exact orientation bits");
  auto clone = held;
  auto clone_state = actor;
  auto clone_q = q;
  auto a = held.Tick(actor, q, Sample(storage, .625), .125, physics, controller, 6);
  auto b = clone.Tick(clone_state, clone_q, Sample(storage, .625), .125, physics, controller, 6);
  Require(a && b && SameFrame(*a, *b) && SameActor(actor, clone_state),
          "cloned owner deterministic");
  auto target = Sample(storage, .9), previous = Sample(storage, .8);
  Require(held.BeginTransition(target, previous, .4), "root-stripped transition");
  auto transition = held.Tick(actor, q, target, .125, physics, controller, 7);
  Require(bool(transition), "transition tick");
  InPlace(*transition);
  Require(held.BeginTransition(Sample(storage, .2), {}, .2), "visible interruption");
  auto interrupted = held.Tick(actor, q, Sample(storage, .2), 0, physics, controller, 8);
  Require(bool(interrupted), "zero-time interrupted pose");
  InPlace(*interrupted);
  Require(held.Seek(0) && !held.Tick(actor, q, Sample(storage, .25), .25, physics, controller, 9),
          "seek requires bootstrap");
  Require(bool(held.Tick(actor, q, Sample(storage, 0), 0, physics, controller, 9)),
          "seek bootstrap");
  Require(Bind(held, storage) &&
              !held.Tick(actor, q, Sample(storage, 0), 0, physics, controller, 9),
          "rebind preserves accepted tick fence");
  Require(bool(held.Tick(actor, q, Sample(storage, 0), 0, physics, controller, 10)),
          "rebind new tick bootstrap");
  PhysicsWorld blocked;
  Ground(blocked);
  Require(blocked.AddBody({2, {1, 0, -10}, {1.2, 3, 10}, false, false, {}}), "real wall");
  OrientedCharacterRuntime wall;
  Require(Bind(wall, storage), "wall owner");
  CharacterState wall_state;
  math::Quaternion wall_q{};
  Require(bool(wall.Tick(wall_state, wall_q, Sample(storage, 0), 0, blocked, controller, 1)),
          "wall bootstrap");
  auto collision = wall.Tick(wall_state, wall_q, Sample(storage, 1), 1, blocked, controller, 2);
  Require(collision && wall_state.position.x < 1 &&
              collision->character.movement.actual_motion.x <
                  collision->character.movement.requested_motion.x,
          "wall resolves translation independently");
  Near(wall_q, Axis(1, 1.2));
  InPlace(*collision);
  const auto moved_time = wall.Time();
  auto moved = std::move(wall);
  Require(wall.Time() == 0 && !wall.LastTick() &&
              !wall.Tick(wall_state, wall_q, Sample(storage, 0), 0, physics, controller, 3) &&
              moved.Time() == moved_time,
          "moved-from owner unbound");
  std::cout << "ORIENTED_CHARACTER_MODEL replay2048=1 compressed=1 root_once=1 root_stripped=1 "
               "actual_motor=1 collision=1 world_publication=1 scale_preserved=1 owning=1 "
               "clone_move=1 streaming_hold=1 no_catchup=1 zero_time=1 transition=1 interruption=1 "
               "seek_fence=1 rebind_fence=1\n";
}
void Limits() {
  const auto storage = Poses();
  PhysicsWorld physics;
  Ground(physics);
  CharacterController controller;
  OrientedCharacterRuntime baseline;
  Require(Bind(baseline, storage), "limit binding");
  CharacterState actor;
  math::Quaternion q{};
  Require(bool(baseline.Tick(actor, q, Sample(storage, 0), 0, physics, controller, 1)),
          "limit bootstrap");
  Require(bool(baseline.Tick(actor, q, Sample(storage, .25), .25, physics, controller, 2)),
          "limit sample1");
  Require(bool(baseline.Tick(actor, q, Sample(storage, .5), .25, physics, controller, 3)),
          "limit sample2");
  auto next = Sample(storage, .625);
  auto expected_owner = baseline;
  auto expected_actor = actor;
  auto expected_q = q;
  auto expected =
      expected_owner.Tick(expected_actor, expected_q, next, .125, physics, controller, 4);
  Require(bool(expected), "reference retry");
  for (unsigned fault = 0; fault < 9; ++fault) {
    auto trial = baseline;
    auto state = actor;
    auto orientation = q;
    auto bad = next;
    double seconds = .125;
    if (fault == 0)
      orientation = {0, 0, 0, 0};
    if (fault == 1)
      orientation = {0, 0, 0, 2};
    if (fault == 2)
      orientation.x = std::numeric_limits<float>::quiet_NaN();
    if (fault == 3)
      bad[0].rotation = {0, 0, 0, 0};
    if (fault == 4)
      bad[0].rotation.w = std::numeric_limits<float>::infinity();
    if (fault == 5)
      seconds = -1;
    if (fault == 6)
      seconds = std::numeric_limits<double>::infinity();
    if (fault == 7)
      bad[0].scale.x = 0;
    if (fault == 8) {
      bad[0].scale.x = 2;
      bad[1].scale.x = std::numeric_limits<float>::max();
    }
    const auto old = orientation;
    Require(!trial.Tick(state, orientation, bad, seconds, physics, controller, 4) &&
                SameActor(state, actor) && QuatSame(old, orientation) && trial.Time() == .5 &&
                trial.LastTick() == 3,
            "all input/matrix refusals preserve whole actor-orientation-owner");
  }
  std::vector<JointPose> too_many(513);
  allocation_failure_after = 0;
  const auto large = baseline.Tick(actor, q, too_many, .125, physics, controller, 4);
  allocation_failure_after = -1;
  Require(!large && baseline.Time() == .5, "bound target before allocation");
  auto overflow = actor;
  overflow.position.x = std::numeric_limits<double>::max();
  const auto old_overflow = overflow;
  auto overflow_q = q;
  Require(!baseline.Tick(overflow, overflow_q, next, .125, physics, controller, 4, true,
                         {std::numeric_limits<double>::max(), 0, 0}) &&
              SameActor(overflow, old_overflow) && QuatSame(overflow_q, q),
          "motor/math overflow preserves orientation");
  const auto replacement_translation = Translation(storage, 3);
  const auto replacement_rotation = Rotation(storage, {}, Axis(0, .7));
  const auto previous_pose = Sample(storage, .5);
  const std::array<std::int32_t, 2> replacement_parents{-1, 0};
  std::array<math::Matrix4, 2> replacement_inverse{};
  replacement_inverse[1](1, 3) = -1;
  unsigned failures = 0;
  for (unsigned operation = 0; operation < 4; ++operation) {
    bool done = false;
    for (long allowed = 0; allowed < 192 && !done; ++allowed) {
      auto trial = baseline;
      auto state = actor;
      auto orientation = q;
      auto other = expected_owner;
      allocation_failure_after = allowed;
      try {
        bool ok = true;
        if (operation == 0)
          ok = trial.Bind(77, replacement_parents, replacement_inverse, replacement_translation,
                          replacement_rotation, .2, {}, Axis(2, .4));
        if (operation == 1) {
          const auto result = trial.Tick(state, orientation, next, .125, physics, controller, 4);
          ok = result && SameFrame(*result, *expected) && SameActor(state, expected_actor) &&
               QuatSame(orientation, expected_q);
        }
        if (operation == 2)
          ok = trial.BeginTransition(next, previous_pose, .3);
        if (operation == 3)
          trial = other;
        allocation_failure_after = -1;
        Require(ok, "successful full allocation sweep");
        done = true;
      } catch (const std::bad_alloc &) {
        allocation_failure_after = -1;
        ++failures;
        Require(SameActor(state, actor) && QuatSame(orientation, q) && trial.Time() == .5 &&
                    trial.LastTick() == 3,
                "allocation failure preserves actor/orientation/time/fence");
        auto retry = trial.Tick(state, orientation, next, .125, physics, controller, 4);
        Require(retry && SameFrame(*retry, *expected) && SameActor(state, expected_actor),
                "same tick retry matches pristine pose-motor-history-binding");
      }
    }
    Require(done, "bounded allocation sweep finishes");
  }
  Require(failures >= 4, "four ownership/final-admission paths exercised");
  auto invalid = next;
  invalid[0].rotation = {0, 0, 0, 0};
  Require(!baseline.BeginTransition(invalid, next, .3) &&
              !baseline.BeginTransition(next, invalid, .3),
          "invalid original root not masked in transitions");
  const auto full = Poses(1, 512);
  std::vector<std::int32_t> parents(512, 0);
  parents[0] = -1;
  std::vector<math::Matrix4> inverse(512);
  OrientedCharacterRuntime maximum;
  Require(maximum.Bind(77, parents, inverse, Translation(full), Rotation(full)), "512joint owner");
  CharacterState full_state;
  math::Quaternion full_q{};
  const auto all = maximum.Tick(full_state, full_q, Sample(full, 0), 0, physics, controller, 1);
  Require(all && all->character.pose.joints.size() == 512 &&
              all->character.pose.skinning_matrices.size() == 512,
          "full512joint palette");
  auto referenced = baseline;
  Require(Bind(referenced, storage, 0, {0, 0, 2, 2}), "nonunit reference normalized");
  CharacterState reference_state;
  math::Quaternion reference_q{};
  auto reference =
      referenced.Tick(reference_state, reference_q, Sample(storage, 0), 0, physics, controller, 4);
  Require(bool(reference), "reference-root bootstrap");
  Near(reference->character.pose.joints[0].rotation, Axis(2, 1.57079632679489661923));
  auto retargeted = baseline;
  Require(retargeted.RetargetTranslation(actor, {3, 0, 0}), "position-only explicit retarget");
  auto rt_state = actor;
  auto rt_q = q;
  auto rt = retargeted.Tick(rt_state, rt_q, next, .125, physics, controller, 4);
  Require(bool(rt), "retargeted tick");
  Near(rt_q, expected_q);
  Require(baseline.Seek(1000000) &&
              bool(baseline.Tick(actor, q, Sample(storage, 0), 0, physics, controller, 4)),
          "large clock bootstrap");
  Require(!baseline.Tick(actor, q, next, 1e-20, physics, controller, 5) && baseline.LastTick() == 4,
          "lost positive clock increment refuses");
  std::cout << "ORIENTED_CHARACTER_LIMITS unit_orientation=1 raw_root_validation=1 bounds512=1 "
               "matrix_overflow=1 motor_overflow=1 bind_allocation=1 tick_allocation=1 "
               "transition_allocation=1 copy_allocation=1 strong_state=1 same_tick_retry=1 "
               "root_reference=1 translation_retarget=1 clock_precision=1\n";
}
void Quad(math::Quaternion q) {
  std::cout << '[' << q.x << ',' << q.y << ',' << q.z << ',' << q.w << ']';
}
template <class T> void Matrix(const std::array<T, 16> &m) {
  std::cout << '[';
  for (unsigned i = 0; i < 16; ++i) {
    if (i)
      std::cout << ',';
    std::cout << m[i];
  }
  std::cout << ']';
}
void Wire() {
  unsigned identity{};
  math::Quaternion start{}, target{};
  std::array<double, 3> deltas{};
  std::array<unsigned, 3> readiness{};
  const auto storage = Poses();
  while (std::cin >> identity >> start.x >> start.y >> start.z >> start.w >> target.x >> target.y >>
         target.z >> target.w >> deltas[0] >> readiness[0] >> deltas[1] >> readiness[1] >>
         deltas[2] >> readiness[2]) {
    const std::array<std::int32_t, 2> parents{-1, 0};
    std::array<math::Matrix4, 2> inverse{};
    inverse[1](1, 3) = -1;
    OrientedCharacterRuntime owner;
    Require(
        owner.Bind(77, parents, inverse, Translation(storage), Rotation(storage, start, target)),
        "wire oriented binding");
    PhysicsWorld physics;
    Ground(physics);
    CharacterController controller;
    CharacterState actor;
    auto orientation = start;
    World world;
    const auto scene = world.LoadScene("Oriented producer");
    const auto entity = world.CreateEntity(scene).id;
    Transform value;
    value.sx = 2;
    value.sy = 3;
    value.sz = -4;
    Require(world.SetTransforms(std::array{TransformWrite{entity, value}}), "wire reference actor");
    for (unsigned phase = 0; phase < 4; ++phase) {
      const double seconds = phase ? deltas[phase - 1] : 0;
      const bool ready = phase ? bool(readiness[phase - 1]) : true;
      const double sample_time = owner.Time() + (ready ? seconds : 0);
      auto frame = owner.Tick(actor, orientation, Sample(storage, sample_time), seconds, physics,
                              controller, phase + 1, ready);
      Require(bool(frame), "wire admitted oriented tick");
      Publish(world, entity, actor, orientation);
      const auto published_matrix = world.WorldMatrix(entity);
      Require(bool(published_matrix), "actual world matrix");
      std::cout << std::setprecision(17) << "{\"id\":" << identity << ",\"phase\":" << phase
                << ",\"tick\":" << *owner.LastTick() << ",\"clock\":" << owner.Time()
                << ",\"position\":[" << actor.position.x << ',' << actor.position.y << ','
                << actor.position.z << "],\"orientation\":";
      Quad(orientation);
      std::cout << ",\"root_delta\":";
      Quad(frame->root_rotation);
      std::cout << ",\"root_joint\":";
      Quad(frame->character.pose.joints[0].rotation);
      std::cout << ",\"root_palette\":";
      Matrix(frame->character.pose.skinning_matrices[0]);
      std::cout << ",\"child_palette\":";
      Matrix(frame->character.pose.skinning_matrices[1]);
      std::cout << ",\"world_matrix\":";
      Matrix(*published_matrix);
      std::cout << ",\"hold\":" << frame->character.streaming_pending
                << ",\"scale\":[2,3,-4],\"nps1\":\"";
      if (phase == 0)
        for (auto b : storage.Bytes())
          std::cout << std::hex << std::setw(2) << std::setfill('0') << unsigned(b);
      std::cout << std::dec << "\"}\n";
    }
  }
}
} // namespace
int main(int argc, char **argv) {
  try {
    const std::string_view mode = argc > 1 ? argv[1] : "model";
    if (mode == "--wire")
      Wire();
    else if (mode == "limits")
      Limits();
    else {
      Require(mode == "model", "mode");
      Model();
    }
    return 0;
  } catch (const std::exception &e) {
    allocation_failure_after = -1;
    std::cerr << e.what() << '\n';
    return 1;
  }
}
