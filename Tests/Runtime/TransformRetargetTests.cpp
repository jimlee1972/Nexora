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
math::Quaternion Product(math::Quaternion a, math::Quaternion b) {
  return {
      a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
      a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
bool BindOwner(OrientedCharacterRuntime &owner, const AnimationPoseStorage &storage,
               math::Quaternion start = {}, math::Quaternion target = Axis(1, 1.2)) {
  const std::array<std::int32_t, 2> parents{-1, 0};
  std::array<math::Matrix4, 2> inverse{};
  inverse[1](1, 3) = -1;
  return owner.Bind(77, parents, inverse, Translation(storage), Rotation(storage, start, target));
}
bool BindDeadlines(OrientedCharacterRuntime &owner, const AnimationPoseStorage &storage,
                   double position_end, double rotation_end, double rotation_begin = 0) {
  RootTranslationTrack p;
  RootRotationTrack q;
  Require(p.BuildFromPoseStorage(1, storage) && q.BuildFromPoseStorage(1, storage),
          "deadline source curves");
  RootTranslationWarp translation;
  RootRotationWarp rotation;
  Require(translation.Bind(p, 0, position_end, true, {}, {2, 0, 0}, 0) &&
              rotation.Bind(q, rotation_begin, rotation_end, true, {}, Axis(1, 1.2)),
          "separate original deadlines");
  const std::array<std::int32_t, 2> parents{-1, 0};
  std::array<math::Matrix4, 2> inverse{};
  inverse[1](1, 3) = -1;
  return owner.Bind(77, parents, inverse, translation, rotation);
}
void Model() {
  const auto storage = Poses();
  PhysicsWorld physics;
  Ground(physics);
  CharacterController controller;
  World world;
  const auto scene = world.LoadScene("Transform retarget replay");
  const auto entity = world.CreateEntity(scene).id;
  Transform initial;
  initial.sx = 2;
  initial.sy = 3;
  initial.sz = -4;
  Require(world.SetTransforms(std::array{TransformWrite{entity, initial}}), "scaled reference");
  for (unsigned n = 0; n < 2048; ++n) {
    auto q = Axis(n % 3, .03 * (n % 17));
    OrientedCharacterRuntime owner;
    Require(BindOwner(owner, storage, q), "actual transform owner");
    CharacterState actor;
    Require(bool(owner.Tick(actor, q, Sample(storage, 0), 0, physics, controller, 1)), "bootstrap");
    const auto first = owner.Tick(actor, q, Sample(storage, .25), .25, physics, controller, 2);
    Require(bool(first), "initial interval");
    const SimulationVector p1{2.5 + .01 * (n % 17), 0, .15 + .03 * (n % 11)},
        p2{2 + .02 * (n % 19), 0, -.2 - .02 * (n % 13)};
    const auto q1 = Axis((n + 1) % 3, .1 + .03 * (n % 23)),
               q2 = Axis((n + 2) % 3, -.2 - .025 * (n % 19));
    const auto before = actor;
    const auto old_q = q;
    Require(owner.RetargetTransform(actor, q, p1, q1) && SameActor(actor, before) &&
                QuatSame(q, old_q) && owner.Time() == .25 && owner.LastTick() == 2,
            "one setter/no immediate actor-orientation publication");
    auto zero = owner.Tick(actor, q, Sample(storage, .25), 0, physics, controller, 3);
    Require(zero && QuatSame(q, old_q) && SameActor(actor, before) &&
                zero->character.pose.skinning_matrices == first->character.pose.skinning_matrices,
            "zero-time target update preserves visual sample");
    auto step = owner.Tick(actor, q, Sample(storage, .375), .125, physics, controller, 4);
    Require(bool(step), "both updated windows");
    InPlace(*step);
    const auto held_position = actor.position;
    const auto held_q = q;
    auto held = owner.Tick(actor, q, Sample(storage, .9), 3, physics, controller, 5, false);
    Require(held && owner.Time() == .375 && actor.position == held_position &&
                QuatSame(q, held_q) &&
                held->character.pose.skinning_matrices == step->character.pose.skinning_matrices,
            "held pair freezes clip/pose/placement");
    Require(owner.RetargetTransform(actor, q, p1, q1) && owner.RetargetTransform(actor, q, p2, q2),
            "latest same-clock pair during hold");
    Require(!owner.Seek(.25) && owner.Time() == .375 && owner.LastTick() == 5,
            "both rebased domains retire earlier seeks");
    auto resume_zero = owner.Tick(actor, q, Sample(storage, .375), 0, physics, controller, 6);
    Require(resume_zero && QuatSame(q, held_q) && actor.position == held_position,
            "no immediate turn/move or catchup");
    auto clone = owner;
    auto clone_actor = actor;
    auto clone_q = q;
    auto end = owner.Tick(actor, q, Sample(storage, 1), .625, physics, controller, 7);
    auto other = clone.Tick(clone_actor, clone_q, Sample(storage, 1), .625, physics, controller, 7);
    Require(end && other && SameFrame(*end, *other) && SameActor(actor, clone_actor),
            "owning paired binding replay");
    NearValue(actor.position.x, p2.x);
    NearValue(actor.position.z, p2.z);
    Require(actor.position.y == 0, "actual floor");
    Near(q, q2);
    InPlace(*end);
    Publish(world, entity, actor, q);
    Require(!owner.RetargetTransform(actor, q, p1, q1), "original deadlines cannot extend");
    const auto post = owner.Tick(actor, q, Sample(storage, 1.125), .125, physics, controller, 8);
    Require(bool(post), "authored post-deadline interval");
    NearValue(actor.position.x,
              p2.x + RootValue(storage, 1.125, false) - RootValue(storage, 1, false));
    NearValue(actor.position.z, p2.z);
    Near(q, Product(q2, Axis(1, RootValue(storage, 1.125, true) - RootValue(storage, 1, true))));
    InPlace(*post);
    Publish(world, entity, actor, q);
  }
  PhysicsWorld wall;
  Ground(wall);
  Require(wall.AddBody({2, {1, 0, -10}, {1.2, 3, 10}, false, false, {}}), "real wall");
  OrientedCharacterRuntime blocked;
  Require(BindOwner(blocked, storage), "wall owner");
  CharacterState actor;
  math::Quaternion q{};
  Require(bool(blocked.Tick(actor, q, Sample(storage, 0), 0, wall, controller, 1)) &&
              bool(blocked.Tick(actor, q, Sample(storage, .25), .25, wall, controller, 2)),
          "wall bootstrap");
  Require(blocked.RetargetTransform(actor, q, {3, 0, 0}, Axis(2, .8)), "wall pair update");
  const auto collision = blocked.Tick(actor, q, Sample(storage, 1), .75, wall, controller, 3);
  Require(collision && actor.position.x < 1 &&
              collision->character.movement.actual_motion.x <
                  collision->character.movement.requested_motion.x,
          "physics still resolves requested translation");
  Near(q, Axis(2, .8));
  InPlace(*collision);
  Publish(world, entity, actor, q);
  std::cout
      << "TRANSFORM_RETARGET_MODEL replay2048=1 dual_target=1 no_snap=1 deadline=1 actual_motor=1 "
         "root_stripped=1 hold=1 latest_pair=1 zero_time=1 no_catchup=1 retired_seek=1 owning=1 "
         "world_publication=1 scale_preserved=1 exact_post=1 collision=1\n";
}
void Limits() {
  const auto storage = Poses();
  PhysicsWorld physics;
  Ground(physics);
  CharacterController controller;
  OrientedCharacterRuntime baseline;
  Require(BindOwner(baseline, storage), "limit owner");
  CharacterState actor;
  math::Quaternion q{};
  Require(bool(baseline.Tick(actor, q, Sample(storage, 0), 0, physics, controller, 1)) &&
              bool(baseline.Tick(actor, q, Sample(storage, .25), .25, physics, controller, 2)),
          "limit bootstrap");
  Require(baseline.RetargetTranslation(actor, {2.2, 0, .3}) &&
              baseline.RetargetRotationContinuous(q, Axis(0, .7)),
          "existing component bindings and tangents");
  const SimulationVector target_position{3, 0, -.4};
  const auto target_rotation = Axis(2, 1.1);
  const auto pose = Sample(storage, .375);
  auto old_owner = baseline;
  auto old_actor = actor;
  auto old_q = q;
  const auto old_frame = old_owner.Tick(old_actor, old_q, pose, .125, physics, controller, 3);
  Require(bool(old_frame), "old binding reference");
  auto updated = baseline;
  Require(updated.RetargetTransform(actor, q, target_position, target_rotation),
          "paired binding reference");
  auto new_owner = updated;
  auto new_actor = actor;
  auto new_q = q;
  const auto new_frame = new_owner.Tick(new_actor, new_q, pose, .125, physics, controller, 3);
  Require(bool(new_frame), "updated frame reference");
  auto unchanged = [&](OrientedCharacterRuntime &trial) {
    Require(trial.Time() == .25 && trial.LastTick() == 2, "clock/fence untouched");
    auto probe = trial;
    auto state = actor;
    auto orientation = q;
    const auto f = probe.Tick(state, orientation, pose, .125, physics, controller, 3);
    Require(f && SameFrame(*f, *old_frame) && SameActor(state, old_actor),
            "both bindings/tangents/history unchanged");
  };
  for (unsigned fault = 0; fault < 8; ++fault) {
    auto trial = baseline;
    auto request = actor;
    auto orientation = q;
    auto position = target_position;
    auto rotation = target_rotation;
    if (fault == 0)
      orientation = {0, 0, 0, 0};
    if (fault == 1)
      orientation = {0, 0, 0, 2};
    if (fault == 2)
      orientation.x = std::numeric_limits<float>::quiet_NaN();
    if (fault == 3)
      rotation = {0, 0, 0, 0};
    if (fault == 4)
      rotation.w = std::numeric_limits<float>::infinity();
    if (fault == 5)
      request.position.x = std::numeric_limits<double>::quiet_NaN();
    if (fault == 6)
      position.x = std::numeric_limits<double>::infinity();
    if (fault == 7)
      position.z = std::numeric_limits<double>::quiet_NaN();
    allocation_failure_after = 0;
    const bool accepted = trial.RetargetTransform(request, orientation, position, rotation);
    allocation_failure_after = -1;
    Require(!accepted, "scalar preflight before any allocation");
    unchanged(trial);
  }
  auto overflow = baseline;
  Require(!overflow.RetargetTransform(actor, q, {std::numeric_limits<double>::max(), 0, 0},
                                      target_rotation),
          "late endpoint float overflow after rotation preparation");
  unchanged(overflow);
  for (unsigned mode = 0; mode < 2; ++mode) {
    OrientedCharacterRuntime expired;
    Require(BindDeadlines(expired, storage, mode ? 1 : .5, mode ? .5 : 1), "asymmetric deadlines");
    CharacterState state;
    math::Quaternion orientation{};
    Require(
        bool(expired.Tick(state, orientation, Sample(storage, 0), 0, physics, controller, 1)) &&
            bool(expired.Tick(state, orientation, Sample(storage, .5), .5, physics, controller, 2)),
        "deadline bootstrap");
    auto reference = expired;
    auto ref_state = state;
    auto ref_q = orientation;
    const auto expected =
        reference.Tick(ref_state, ref_q, Sample(storage, .625), .125, physics, controller, 3);
    Require(bool(expected), "deadline old path");
    if (mode)
      allocation_failure_after = 0;
    const bool accepted =
        expired.RetargetTransform(state, orientation, target_position, target_rotation);
    allocation_failure_after = -1;
    Require(!accepted && expired.Time() == .5 && expired.LastTick() == 2,
            "either deadline refuses whole pair");
    const auto frame =
        expired.Tick(state, orientation, Sample(storage, .625), .125, physics, controller, 3);
    Require(frame && SameFrame(*frame, *expected) && SameActor(state, ref_state),
            "late/early deadline preserves opposite component");
  }
  OrientedCharacterRuntime independent;
  Require(BindDeadlines(independent, storage, .75, 1), "independent active deadlines");
  CharacterState independent_actor;
  math::Quaternion independent_q{};
  Require(bool(independent.Tick(independent_actor, independent_q, Sample(storage, 0), 0, physics,
                                controller, 1)) &&
              bool(independent.Tick(independent_actor, independent_q, Sample(storage, .25), .25,
                                    physics, controller, 2)),
          "independent deadline bootstrap");
  Require(independent.RetargetTransform(independent_actor, independent_q, {3, 0, -.3}, Axis(2, .8)),
          "both independent windows active");
  const auto position_end = independent.Tick(independent_actor, independent_q, Sample(storage, .75),
                                             .5, physics, controller, 3);
  Require(bool(position_end), "position's original deadline");
  NearValue(independent_actor.position.x, 3);
  NearValue(independent_actor.position.z, -.3);
  Require(!independent.RetargetTransform(independent_actor, independent_q, {2, 0, 0}, Axis(0, 1)),
          "expired first component cannot extend either deadline");
  const auto rotation_end = independent.Tick(independent_actor, independent_q, Sample(storage, 1),
                                             .25, physics, controller, 4);
  Require(bool(rotation_end), "rotation's original deadline");
  Near(independent_q, Axis(2, .8));
  NearValue(independent_actor.position.x,
            3 + RootValue(storage, 1, false) - RootValue(storage, .75, false));
  NearValue(independent_actor.position.z, -.3);
  OrientedCharacterRuntime early;
  Require(BindDeadlines(early, storage, 1, 1, .5), "not-yet-active rotation window");
  CharacterState early_actor;
  math::Quaternion early_q{};
  Require(bool(early.Tick(early_actor, early_q, Sample(storage, 0), 0, physics, controller, 1)),
          "early bootstrap");
  allocation_failure_after = 0;
  const bool early_ok =
      early.RetargetTransform(early_actor, early_q, target_position, target_rotation);
  allocation_failure_after = -1;
  Require(!early_ok && early.Time() == 0 && early.LastTick() == 1,
          "before rotation window preflight");
  OrientedCharacterRuntime unbound;
  allocation_failure_after = 0;
  const bool unbound_ok = unbound.RetargetTransform(actor, q, target_position, target_rotation);
  allocation_failure_after = -1;
  Require(!unbound_ok && !unbound.LastTick(), "unbound noalloc refusal");
  unsigned failures = 0;
  bool done = false;
  for (long allowed = 0; allowed < 32 && !done; ++allowed) {
    auto trial = baseline;
    allocation_failure_after = allowed;
    try {
      const bool accepted = trial.RetargetTransform(actor, q, target_position, target_rotation);
      allocation_failure_after = -1;
      Require(accepted, "successful pair allocation sweep");
      auto state = actor;
      auto orientation = q;
      const auto frame = trial.Tick(state, orientation, pose, .125, physics, controller, 3);
      Require(frame && SameFrame(*frame, *new_frame) && SameActor(state, new_actor),
              "successful two-source publication");
      done = true;
    } catch (const std::bad_alloc &) {
      allocation_failure_after = -1;
      ++failures;
      unchanged(trial);
      Require(trial.RetargetTransform(actor, q, target_position, target_rotation),
              "same-clock pair retry");
      auto state = actor;
      auto orientation = q;
      const auto frame = trial.Tick(state, orientation, pose, .125, physics, controller, 3);
      Require(frame && SameFrame(*frame, *new_frame) && SameActor(state, new_actor),
              "retry both targets exactly");
    }
  }
  Require(done && failures >= 2,
          "both rotation-copy and final translation-copy failures exercised");
  unsigned tick_failures = 0;
  done = false;
  for (long allowed = 0; allowed < 192 && !done; ++allowed) {
    auto trial = updated;
    auto state = actor;
    auto orientation = q;
    allocation_failure_after = allowed;
    try {
      const auto f = trial.Tick(state, orientation, pose, .125, physics, controller, 3);
      allocation_failure_after = -1;
      Require(f && SameFrame(*f, *new_frame) && SameActor(state, new_actor), "paired Tick success");
      done = true;
    } catch (const std::bad_alloc &) {
      allocation_failure_after = -1;
      ++tick_failures;
      Require(trial.Time() == .25 && trial.LastTick() == 2 && SameActor(state, actor) &&
                  QuatSame(orientation, q),
              "paired Tick whole state rollback");
      const auto f = trial.Tick(state, orientation, pose, .125, physics, controller, 3);
      Require(f && SameFrame(*f, *new_frame) && SameActor(state, new_actor),
              "paired tangents survive Tick failure");
    }
  }
  Require(done && tick_failures > 0, "complete Tick allocation sweep");
  Require(!updated.Seek(.125) && BindOwner(updated, storage) && updated.Seek(0) &&
              updated.LastTick() == 2,
          "seek/rebind tick fence");
  Require(updated.RetargetTransform(actor, q, target_position, target_rotation) &&
              !updated.Tick(actor, q, pose, .125, physics, controller, 3),
          "pair rebase retains zero bootstrap policy");
  auto boot = updated.Tick(actor, q, Sample(storage, 0), 0, physics, controller, 3);
  Require(bool(boot), "zero bootstrap after pair");
  InPlace(*boot);
  std::cout << "TRANSFORM_RETARGET_LIMITS independent_deadlines=1 scalar_preflight=1 strong_pair=1 "
               "late_translation_overflow=1 "
               "translation_deadline=1 rotation_deadline=1 window_guard=1 unbound=1 "
               "two_source_allocations=1 "
               "same_clock_retry=1 tick_allocation=1 whole_state=1 retired_seek=1 rebind_fence=1 "
               "bootstrap=1\n";
}
void Wire() {
  unsigned identity{};
  std::array<math::Quaternion, 4> goals{};
  std::array<SimulationVector, 2> positions{};
  double first{}, second{};
  const auto storage = Poses();
  while (std::cin >> identity >> goals[0].x >> goals[0].y >> goals[0].z >> goals[0].w >>
         goals[1].x >> goals[1].y >> goals[1].z >> goals[1].w >> goals[2].x >> goals[2].y >>
         goals[2].z >> goals[2].w >> goals[3].x >> goals[3].y >> goals[3].z >> goals[3].w >>
         first >> second >> positions[0].x >> positions[0].y >> positions[0].z >> positions[1].x >>
         positions[1].y >> positions[1].z) {
    OrientedCharacterRuntime owner;
    Require(BindOwner(owner, storage, goals[0], goals[1]), "wire pair owner");
    PhysicsWorld physics;
    Ground(physics);
    CharacterController controller;
    CharacterState actor;
    auto orientation = goals[0];
    World world;
    const auto scene = world.LoadScene("Transform producer");
    const auto entity = world.CreateEntity(scene).id;
    Transform value;
    value.sx = 2;
    value.sy = 3;
    value.sz = -4;
    Require(world.SetTransforms(std::array{TransformWrite{entity, value}}), "wire scale");
    for (unsigned phase = 0; phase < 7; ++phase) {
      if (phase == 2)
        Require(owner.RetargetTransform(actor, orientation, positions[0], goals[2]),
                "wire first pair");
      if (phase == 4)
        Require(owner.RetargetTransform(actor, orientation, positions[0], goals[2]) &&
                    owner.RetargetTransform(actor, orientation, positions[1], goals[3]),
                "wire latest pair");
      const bool ready = phase != 3;
      const double seconds = phase == 1   ? first
                             : phase == 2 ? second
                             : phase == 3 ? 3
                             : phase == 5 ? 1 - owner.Time()
                             : phase == 6 ? .125
                                          : 0;
      const auto frame =
          owner.Tick(actor, orientation, Sample(storage, owner.Time() + (ready ? seconds : 0)),
                     seconds, physics, controller, phase + 1, ready);
      Require(bool(frame), "wire full transform interval");
      Publish(world, entity, actor, orientation);
      const auto world_matrix = world.WorldMatrix(entity);
      Require(bool(world_matrix), "actual World matrix");
      std::cout << std::setprecision(17) << "{\"id\":" << identity << ",\"phase\":" << phase
                << ",\"tick\":" << *owner.LastTick() << ",\"clock\":" << owner.Time()
                << ",\"position\":[" << actor.position.x << ',' << actor.position.y << ','
                << actor.position.z << "],\"orientation\":";
      Quad(orientation);
      std::cout << ",\"root_delta\":";
      Quad(frame->root_rotation);
      std::cout << ",\"root_motion\":[" << frame->character.pose.root_motion.x << ','
                << frame->character.pose.root_motion.y << ',' << frame->character.pose.root_motion.z
                << ']';
      std::cout << ",\"root_joint\":";
      Quad(frame->character.pose.joints[0].rotation);
      std::cout << ",\"root_palette\":";
      Matrix(frame->character.pose.skinning_matrices[0]);
      std::cout << ",\"child_palette\":";
      Matrix(frame->character.pose.skinning_matrices[1]);
      std::cout << ",\"world_matrix\":";
      Matrix(*world_matrix);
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
