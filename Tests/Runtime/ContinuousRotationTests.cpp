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
std::array<double, 3> RotationRate(math::Quaternion q, double seconds) {
  const double sine = std::hypot(std::hypot(double(q.x), double(q.y)), double(q.z));
  const double scale = sine ? 2 * std::atan2(sine, double(q.w)) / (sine * seconds) : 0;
  return {q.x * scale, q.y * scale, q.z * scale};
}
std::array<double, 3> EndpointRate(const RootRotationWarp &warp, double t, bool forward) {
  constexpr double epsilon = 2e-4;
  const auto a = forward ? warp.Delta(t, t + epsilon) : warp.Delta(t - epsilon, t);
  const auto b =
      forward ? warp.Delta(t + epsilon, t + 2 * epsilon) : warp.Delta(t - 2 * epsilon, t - epsilon);
  Require(a && b, "admitted one-sided angular rate samples");
  const auto first = RotationRate(*a, epsilon), second = RotationRate(*b, epsilon);
  std::array<double, 3> result{};
  for (unsigned n = 0; n < 3; ++n)
    result[n] = 1.5 * first[n] - .5 * second[n];
  return result;
}
double RateDifference(std::array<double, 3> a, std::array<double, 3> b) {
  return std::hypot(std::hypot(a[0] - b[0], a[1] - b[1]), a[2] - b[2]);
}
void AngularContinuity() {
  RootRotationTrack source;
  const std::array<RootRotationKey, 3> keys{{{0, {}}, {.5, Axis(0, .7)}, {1, Axis(1, .9)}}};
  Require(source.Build(1, keys), "noncommuting continuity source");
  RootRotationWarp warp;
  auto actual = Axis(2, .3);
  double begin = 0;
  Require(warp.Bind(source, 0, 1, false, actual, Axis(1, 1.4)), "angular rate initial window");
  const std::array<double, 4> clocks{.2, .35, .65, .8};
  const std::array<math::Quaternion, 4> targets{Axis(0, -1.1), Axis(2, 1.2), Axis(1, -.9),
                                                Axis(0, .8)};
  for (unsigned n = 0; n < clocks.size(); ++n) {
    const auto t = clocks[n];
    actual = Product(actual, *warp.Delta(begin, t));
    const auto before = EndpointRate(warp, t, false);
    auto control = warp;
    Require(control.Retarget(t, actual, targets[n]), "explicit C0 negative control");
    allocation_failure_after = 0;
    const bool accepted = warp.RetargetContinuous(t, actual, targets[n]);
    allocation_failure_after = -1;
    Require(accepted, "noalloc continuous rebase");
    const auto after = EndpointRate(warp, t, true);
    Require(RateDifference(before, after) < .004,
            "angular velocity continuity/noncommuting right Jacobian");
    if (n == 0)
      Require(RateDifference(before, EndpointRate(control, t, true)) > .1,
              "rate oracle distinguishes C0 reset");
    begin = t;
  }
  Near(Product(actual, *warp.Delta(begin, 1)), targets.back());
  RootRotationTrack stationary;
  const std::array<RootRotationKey, 2> fixed{{{0, {}}, {1, {}}}};
  Require(stationary.Build(1, fixed), "constant source isolates correction rate");
  for (unsigned n = 0; n < 2; ++n) {
    const auto first = n ? math::Quaternion{1, 0, 0, 0} : Axis(0, 1e-8);
    const auto target = n ? math::Quaternion{0, 1, 0, 0} : Axis(1, 5e-8);
    RootRotationWarp turn;
    Require(turn.Bind(stationary, 0, 1, false, {}, first), "small/half-turn binding");
    const auto orientation = *turn.Delta(0, .3);
    const auto before = EndpointRate(turn, .3, false);
    Require(turn.RetargetContinuous(.3, orientation, target), "small/half-turn continuous rebase");
    const auto after = EndpointRate(turn, .3, true);
    Require(RateDifference(before, after) < (n ? .004 : 1e-11), "stable tiny-angle/half-turn rate");
    if (!n)
      Require(std::hypot(std::hypot(before[0], before[1]), before[2]) > 1e-9,
              "tiny velocity is measured");
    Near(Product(orientation, *turn.Delta(.3, 1)), target);
  }
}
void Model() {
  AngularContinuity();
  RootRotationTrack authored;
  const std::array<RootRotationKey, 3> keys{{{0, {}}, {.5, Axis(0, .7)}, {1, Axis(1, .9)}}};
  Require(authored.Build(1, keys), "noncommuting source");
  RootRotationWarp warp;
  Require(warp.Bind(authored, .125, .875, false, Axis(2, .4), Axis(0, .8)), "initial target");
  const auto fingerprint = warp.SourceFingerprint();
  const auto actual = Axis(1, .3), target = Axis(2, 1);
  allocation_failure_after = 0;
  const bool retargeted = warp.RetargetContinuous(.375, actual, target);
  allocation_failure_after = -1;
  Require(retargeted && warp.MinimumTime() == .375 && warp.WindowBegin() == .375 &&
              warp.WindowEnd() == .875 && warp.SourceFingerprint() == fingerprint,
          "rebased metadata/noalloc");
  Near(Product(actual, *warp.Delta(.375, .875)), target);
  Require(!warp.Delta(.25, .5) && !warp.Delta(.25, .25), "retired sampling clocks");
  Require(QuatSame(*warp.Delta(.9, 1), *authored.Delta(.9, 1, false)),
          "exact post-deadline increments");
  auto copied = warp;
  Require(copied.RetargetContinuous(.5, Axis(0, .2), Axis(1, .6)), "independent copy");
  Near(Product(actual, *warp.Delta(.375, .875)), target);
  auto moved = std::move(copied);
  Require(!copied.Delta(.5, .5) && copied.MinimumTime() == 0 && moved.MinimumTime() == .5,
          "move ownership");
  Require(warp.Bind(authored, .125, .875, false, {}, target) && warp.MinimumTime() == 0 &&
              warp.Delta(0, .125),
          "Bind restores original clock domain");
  const auto storage = Poses();
  PhysicsWorld physics;
  Ground(physics);
  CharacterController controller;
  World world;
  const auto scene = world.LoadScene("Retarget replay");
  const auto entity = world.CreateEntity(scene).id;
  Transform initial;
  initial.sx = 2;
  initial.sy = 3;
  initial.sz = -4;
  Require(world.SetTransforms(std::array{TransformWrite{entity, initial}}), "scaled reference");
  for (unsigned n = 0; n < 2048; ++n) {
    auto q = Axis(n % 3, .03 * (n % 17));
    const auto start = q;
    const auto t1 = Axis((n + 1) % 3, .1 + .03 * (n % 23)),
               t2 = Axis((n + 2) % 3, -.2 - .025 * (n % 19));
    OrientedCharacterRuntime owner;
    Require(BindOwner(owner, storage, start), "actual owner");
    CharacterState actor;
    Require(bool(owner.Tick(actor, q, Sample(storage, 0), 0, physics, controller, 1)), "bootstrap");
    auto first = owner.Tick(actor, q, Sample(storage, .25), .25, physics, controller, 2);
    Require(bool(first), "first interval");
    const auto saved_q = q;
    const auto saved_actor = actor;
    allocation_failure_after = 0;
    const bool updated = owner.RetargetRotationContinuous(q, t1);
    allocation_failure_after = -1;
    Require(updated && QuatSame(q, saved_q) && SameActor(actor, saved_actor) &&
                owner.Time() == .25 && owner.LastTick() == 2,
            "no immediate publication/noalloc");
    Require(!owner.Seek(.125) && owner.Time() == .25 && owner.LastTick() == 2,
            "retired seek strong state");
    auto step = owner.Tick(actor, q, Sample(storage, .375), .125, physics, controller, 3);
    Require(bool(step), "new target interval");
    InPlace(*step);
    const auto held_q = q;
    auto held = owner.Tick(actor, q, Sample(storage, .9), 3, physics, controller, 4, false);
    Require(held && owner.Time() == .375 && QuatSame(q, held_q) &&
                held->character.pose.skinning_matrices == step->character.pose.skinning_matrices,
            "hold freezes active target path");
    Require(owner.RetargetRotationContinuous(q, t1) && owner.RetargetRotationContinuous(q, t2),
            "same-clock latest target during hold");
    auto zero = owner.Tick(actor, q, Sample(storage, .375), 0, physics, controller, 5);
    Require(zero && QuatSame(q, held_q), "zero-time after retarget exact");
    auto clone = owner;
    auto clone_actor = actor;
    auto clone_q = q;
    auto end = owner.Tick(actor, q, Sample(storage, 1), .625, physics, controller, 6);
    auto other = clone.Tick(clone_actor, clone_q, Sample(storage, 1), .625, physics, controller, 6);
    Require(end && other && SameFrame(*end, *other) && SameActor(actor, clone_actor),
            "owning retarget replay");
    Near(q, t2);
    InPlace(*end);
    NearValue(actor.position.x, RootValue(storage, 1, false) + 1);
    Publish(world, entity, actor, q);
    Require(!owner.RetargetRotationContinuous(q, t1), "original deadline cannot extend");
    auto post = owner.Tick(actor, q, Sample(storage, 1.125), .125, physics, controller, 7);
    Require(bool(post), "post-deadline interval");
    Near(q, Product(t2, Axis(1, RootValue(storage, 1.125, true) - RootValue(storage, 1, true))));
    InPlace(*post);
    Publish(world, entity, actor, q);
  }
  std::cout << "CONTINUOUS_ROTATION_MODEL angular_velocity=1 c0_control=1 right_jacobian=1 "
               "repeated_axes=1 tiny_angle=1 half_turn=1 replay2048=1 noncommuting=1 no_snap=1 "
               "deadline=1 "
               "retired_clocks=1 exact_post=1 source_identity=1 owning=1 actual_motor=1 "
               "root_stripped=1 hold=1 same_clock_latest=1 zero_time=1 no_catchup=1 "
               "world_publication=1 scale_preserved=1\n";
}
void Limits() {
  static_assert(noexcept(std::declval<RootRotationWarp &>().RetargetContinuous(0, {}, {})));
  static_assert(
      noexcept(std::declval<OrientedCharacterRuntime &>().RetargetRotationContinuous({}, {})));
  const auto storage = Poses();
  RootRotationTrack source;
  Require(source.BuildFromPoseStorage(1, storage), "limits source");
  RootRotationWarp baseline;
  Require(baseline.Bind(source, .125, .875, false, {}, Axis(0, .7)), "limits binding");
  Require(baseline.RetargetContinuous(.375, Axis(1, .3), Axis(2, .8)), "limits retarget");
  const auto golden = *baseline.Delta(.375, .875);
  const auto golden_mid = *baseline.Delta(.375, .6);
  auto stress = baseline;
  const auto actual = Product(Axis(1, .3), *stress.Delta(.375, .51));
  const auto old_rate = EndpointRate(stress, .51, false);
  allocation_failure_after = 0;
  bool stress_ok = true;
  for (unsigned n = 0; n < 4096; ++n)
    stress_ok = stress_ok && stress.RetargetContinuous(.51, actual, Axis(n % 3, .2 + .0001 * n));
  allocation_failure_after = -1;
  Require(stress_ok && RateDifference(old_rate, EndpointRate(stress, .51, true)) < .004,
          "4096 same-clock velocity-preserving updates");
  Near(Product(actual, *stress.Delta(.51, .875)), Axis(4095 % 3, .2 + .0001 * 4095));
  auto reset = stress;
  const auto target = Axis(2, .8);
  Require(reset.Retarget(.51, actual, target), "old C0 setter still resets tangent");
  RootRotationWarp fresh;
  Require(fresh.Bind(source, .51, .875, false, actual, target), "fresh zero-tangent reference");
  Require(QuatSame(*reset.Delta(.51, .65), *fresh.Delta(.51, .65)),
          "C0 reset retains exact zero-tangent sampling");
  Require(stress.Bind(source, .51, .875, false, actual, target) &&
              QuatSame(*stress.Delta(.51, .65), *fresh.Delta(.51, .65)),
          "Bind clears inherited tangent");
  for (unsigned fault = 0; fault < 12; ++fault) {
    auto trial = baseline;
    double seconds = .5;
    auto a = Axis(0, .1), b = Axis(1, .6);
    if (fault == 0)
      seconds = -1;
    if (fault == 1)
      seconds = .25;
    if (fault == 2)
      seconds = .875;
    if (fault == 3)
      seconds = 1;
    if (fault == 4)
      seconds = std::numeric_limits<double>::quiet_NaN();
    if (fault == 5)
      seconds = std::numeric_limits<double>::infinity();
    if (fault == 6)
      a = {0, 0, 0, 0};
    if (fault == 7)
      b = {0, 0, 0, 0};
    if (fault == 8)
      a.x = std::numeric_limits<float>::infinity();
    if (fault == 9)
      b.w = std::numeric_limits<float>::quiet_NaN();
    if (fault == 10)
      a = {0, 0, 0, 1e-13F};
    if (fault == 11)
      b = {0, 0, 0, 1e-13F};
    allocation_failure_after = 0;
    const bool accepted = trial.RetargetContinuous(seconds, a, b);
    allocation_failure_after = -1;
    Require(!accepted && trial.WindowBegin() == .375 && trial.MinimumTime() == .375 &&
                trial.WindowEnd() == .875 &&
                trial.SourceFingerprint() == baseline.SourceFingerprint() &&
                QuatSame(*trial.Delta(.375, .875), golden) &&
                QuatSame(*trial.Delta(.375, .6), golden_mid),
            "invalid noalloc whole binding preservation");
  }
  RootRotationWarp unbound;
  Require(!unbound.RetargetContinuous(0, {}, {}), "unbound refusal");
  std::vector<RootRotationKey> many(4096);
  for (unsigned i = 0; i < 4096; ++i)
    many[i] = {double(i) / 4095, Axis(i % 3, double(i) / 4095)};
  Require(source.Build(1, many), "full4096 keys");
  RootRotationWarp large;
  Require(large.Bind(source, 0, 1000000, true, {}, Axis(1, .8)), "million-cycle window");
  const auto max = std::numeric_limits<float>::max();
  allocation_failure_after = 0;
  const bool accepted = large.RetargetContinuous(999999.5, {max, 0, 0, max}, {0, max, 0, max});
  const auto last = large.Delta(999999.5, 1000000);
  allocation_failure_after = -1;
  Require(accepted && last && large.MinimumTime() == 999999.5, "no owning source copy/full limits");
  Near(Product(Axis(0, 1.5707963267948966), *last), Axis(1, 1.5707963267948966));
  RootRotationWarp tiny;
  const auto epsilon = std::numeric_limits<double>::denorm_min();
  Require(tiny.Bind(source, 0, epsilon, false, {}, Axis(1, .4)), "tiny window");
  allocation_failure_after = 0;
  const bool tiny_ok = tiny.RetargetContinuous(0, {}, Axis(2, .6));
  allocation_failure_after = -1;
  Require(tiny_ok, "smallest remaining window");
  Near(*tiny.Delta(0, epsilon), Axis(2, .6));
  RootRotationWarp tiny_velocity;
  Require(tiny_velocity.Bind(source, 0, 16 * epsilon, false, {}, Axis(1, .4)),
          "subnormal window with nonzero inherited correction rate");
  const auto tiny_actual = *tiny_velocity.Delta(0, 4 * epsilon);
  allocation_failure_after = 0;
  const bool tiny_ratio = tiny_velocity.RetargetContinuous(4 * epsilon, tiny_actual, Axis(2, .6));
  const auto tiny_end = tiny_velocity.Delta(4 * epsilon, 16 * epsilon);
  allocation_failure_after = -1;
  Require(tiny_ratio && tiny_end,
          "duration ratio avoids overflowing intermediate angular velocity");
  Near(Product(tiny_actual, *tiny_end), Axis(2, .6));
  PhysicsWorld physics;
  Ground(physics);
  CharacterController controller;
  OrientedCharacterRuntime owner;
  Require(BindOwner(owner, storage), "owner limits");
  CharacterState actor;
  math::Quaternion q{};
  Require(bool(owner.Tick(actor, q, Sample(storage, 0), 0, physics, controller, 1)) &&
              bool(owner.Tick(actor, q, Sample(storage, .25), .25, physics, controller, 2)),
          "limits bootstrap");
  Require(owner.RetargetRotationContinuous(q, Axis(2, .9)), "active owner target");
  auto expected_owner = owner;
  auto expected_actor = actor;
  auto expected_q = q;
  const auto pose = Sample(storage, .375);
  const auto expected =
      expected_owner.Tick(expected_actor, expected_q, pose, .125, physics, controller, 3);
  Require(bool(expected), "pristine retry");
  for (unsigned n = 0; n < 4; ++n) {
    auto trial = owner;
    auto invalid = q;
    auto invalid_target = Axis(1, .4);
    if (n == 0)
      invalid = {0, 0, 0, 2};
    if (n == 1)
      invalid = {0, 0, 0, 0};
    if (n == 2)
      invalid_target = {0, 0, 0, 0};
    if (n == 3)
      invalid_target.x = std::numeric_limits<float>::infinity();
    const auto old_actor = actor;
    allocation_failure_after = 0;
    const bool ok = trial.RetargetRotationContinuous(invalid, invalid_target);
    allocation_failure_after = -1;
    Require(!ok && SameActor(actor, old_actor) && trial.Time() == .25 && trial.LastTick() == 2,
            "unit wrapper refusal/noalloc");
    auto s = actor;
    auto orientation = q;
    const auto result = trial.Tick(s, orientation, pose, .125, physics, controller, 3);
    Require(result && SameFrame(*result, *expected) && SameActor(s, expected_actor),
            "invalid retarget retry exact");
  }
  bool done = false;
  unsigned failures = 0;
  for (long allowed = 0; allowed < 192 && !done; ++allowed) {
    auto trial = owner;
    auto state = actor;
    auto orientation = q;
    allocation_failure_after = allowed;
    try {
      const auto frame = trial.Tick(state, orientation, pose, .125, physics, controller, 3);
      allocation_failure_after = -1;
      Require(frame && SameFrame(*frame, *expected) && SameActor(state, expected_actor),
              "successful retargeted tick sweep");
      done = true;
    } catch (const std::bad_alloc &) {
      allocation_failure_after = -1;
      ++failures;
      Require(SameActor(state, actor) && QuatSame(orientation, q) && trial.Time() == .25 &&
                  trial.LastTick() == 2,
              "retarget binding and full state rollback");
      const auto retry = trial.Tick(state, orientation, pose, .125, physics, controller, 3);
      Require(retry && SameFrame(*retry, *expected) && SameActor(state, expected_actor),
              "same tick retarget binding survives failure");
    }
  }
  Require(done && failures > 0 && !owner.Seek(.125) && owner.Time() == .25,
          "history minimum and strong retry");
  Require(BindOwner(owner, storage) && owner.Seek(0) && owner.LastTick() == 2,
          "rebind restores clock not tick");
  Require(owner.RetargetRotationContinuous(q, Axis(0, .7)) &&
              !owner.Tick(actor, q, pose, .125, physics, controller, 3),
          "retarget retains bootstrap policy");
  auto bootstrap = owner.Tick(actor, q, Sample(storage, 0), 0, physics, controller, 3);
  Require(bool(bootstrap), "restored zero bootstrap");
  InPlace(*bootstrap);
  std::cout << "CONTINUOUS_ROTATION_LIMITS tiny_velocity_ratio=1 same_clock4096=1 c0_reset=1 "
               "bind_reset=1 "
               "invalid_clock=1 invalid_quaternion=1 strong_binding=1 "
               "no_allocation=1 "
               "keys4096=1 million_cycles=1 huge_quaternion=1 tiny_window=1 unit_owner=1 "
               "tick_allocation=1 same_tick_retry=1 retired_seek=1 rebind_fence=1 bootstrap=1\n";
}
void Wire() {
  unsigned identity{};
  std::array<math::Quaternion, 4> goals{};
  double first{}, second{};
  const auto storage = Poses();
  while (std::cin >> identity >> goals[0].x >> goals[0].y >> goals[0].z >> goals[0].w >>
         goals[1].x >> goals[1].y >> goals[1].z >> goals[1].w >> goals[2].x >> goals[2].y >>
         goals[2].z >> goals[2].w >> goals[3].x >> goals[3].y >> goals[3].z >> goals[3].w >>
         first >> second) {
    OrientedCharacterRuntime owner;
    Require(BindOwner(owner, storage, goals[0], goals[1]), "wire owner");
    PhysicsWorld physics;
    Ground(physics);
    CharacterController controller;
    CharacterState actor;
    auto orientation = goals[0];
    World world;
    const auto scene = world.LoadScene("Retarget producer");
    const auto entity = world.CreateEntity(scene).id;
    Transform value;
    value.sx = 2;
    value.sy = 3;
    value.sz = -4;
    Require(world.SetTransforms(std::array{TransformWrite{entity, value}}), "wire scale");
    for (unsigned phase = 0; phase < 7; ++phase) {
      if (phase == 2)
        Require(owner.RetargetRotationContinuous(orientation, goals[2]), "first wire retarget");
      if (phase == 4)
        Require(owner.RetargetRotationContinuous(orientation, goals[2]) &&
                    owner.RetargetRotationContinuous(orientation, goals[3]),
                "latest same-clock wire retarget");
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
      Require(bool(frame), "wire retarget interval");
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
