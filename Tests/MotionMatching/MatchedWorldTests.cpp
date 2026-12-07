#include "Nexora/MotionMatchingIntegration/CharacterRuntime.h"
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
std::size_t allocations_seen{};
bool count_allocations{};
} // namespace
#if defined(__GNUC__)
__attribute__((visibility("default")))
#endif
void *operator new(std::size_t size) {
  if (count_allocations)
    ++allocations_seen;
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
std::vector<MotionMatchingClip> Clips() {
  std::vector<MotionMatchingClip> clips;
  for (unsigned id = 1; id <= 3; ++id) {
    MotionMatchingClip c;
    c.id = id;
    c.looping = id != 3;
    c.poses = Poses(id % 3);
    const double duration = c.looping ? 1 : .5;
    Require(c.root_translation.BuildFromPoseStorage(duration, c.poses), "compressed root source");
    ClipEventTrack events;
    const std::array keys{
        ClipEventKey{0, id * 10, 100 + id}, ClipEventKey{duration * .25, id * 10 + 1, 200 + id},
        ClipEventKey{c.looping ? duration * .75 : duration, id * 10 + 2, 300 + id}};
    Require(events.Build(duration, c.looping, keys), "selected events");
    c.events = std::move(events);
    clips.push_back(std::move(c));
  }
  return clips;
}
struct Fixture {
  std::vector<MotionMatchingClip> clips{Clips()};
  std::array<std::int32_t, 2> parents{-1, 0};
  std::array<math::Matrix4, 2> inverse{};
  std::vector<PoseSample> samples{{1, .25F, 1, {0}}, {2, .375F, 2, {10}}, {3, .125F, 4, {20}}};
  MotionMatchingConfig config{};
  Fixture() {
    inverse[1](1, 3) = -1;
    config.extract_root_rotation = true;
    config.search_interval_seconds = 0;
    config.minimum_hold_seconds = .25;
    config.minimum_cost_improvement = .01;
    config.continuation_window_seconds = .2;
    config.transition_seconds = .2;
  }
  bool Bind(MotionMatchingRuntime &m, std::uint64_t generation = 1) const {
    return m.Bind(generation, 77, parents, inverse, clips, {1, {1}}, samples, config);
  }
  bool Bind(MotionMatchingCharacterRuntime &m, std::uint64_t generation = 1) const {
    return m.Bind(generation, 77, parents, inverse, clips, {1, {1}}, samples, config);
  }
};
PoseQuery Query(unsigned id) {
  static constexpr std::array<float, 3> values{0, 10, 20};
  return {1, std::span(&values[id - 1], 1), std::uint64_t(1) << (id - 1), 0};
}
bool SameActor(const CharacterState &a, const CharacterState &b) {
  return a.position == b.position && a.velocity == b.velocity && a.ground == b.ground &&
         a.ground_body == b.ground_body && a.crouched == b.crouched;
}
bool Same(const MotionMatchingFrame &a, const MotionMatchingFrame &b) {
  if (a.tick != b.tick || a.generation != b.generation ||
      a.database_fingerprint != b.database_fingerprint || a.clip != b.clip ||
      a.clip_time != b.clip_time || a.feature_sample_time != b.feature_sample_time ||
      a.squared_distance != b.squared_distance || a.searched != b.searched ||
      a.switched != b.switched || a.events != b.events ||
      !Exact(a.root_rotation, b.root_rotation) ||
      a.pose.skinning_matrices != b.pose.skinning_matrices ||
      a.pose.joints.size() != b.pose.joints.size())
    return false;
  if (a.clip_displacement.x != b.clip_displacement.x ||
      a.clip_displacement.y != b.clip_displacement.y ||
      a.clip_displacement.z != b.clip_displacement.z)
    return false;
  for (std::size_t i = 0; i < a.pose.joints.size(); ++i) {
    const auto &x = a.pose.joints[i], &y = b.pose.joints[i];
    if (x.translation.x != y.translation.x || x.translation.y != y.translation.y ||
        x.translation.z != y.translation.z || x.scale.x != y.scale.x || x.scale.y != y.scale.y ||
        x.scale.z != y.scale.z || !Exact(x.rotation, y.rotation))
      return false;
  }
  return true;
}
void Stripped(const MotionMatchingFrame &f) {
  Require(f.pose.joints.size() == 2 && f.pose.skinning_matrices.size() == 2 &&
              Exact(f.pose.joints[0].rotation, {}) && f.pose.root_motion.x == 0 &&
              f.pose.root_motion.y == 0 && f.pose.root_motion.z == 0,
          "root stripped before visible history and palette");
  const math::Matrix4 identity;
  Require(f.pose.skinning_matrices[0] == identity.values, "entire root palette in place");
  for (auto x : f.pose.skinning_matrices[1])
    Require(std::isfinite(x), "finite full child palette");
}
std::optional<MotionMatchingCharacterFrame> Tick(MotionMatchingCharacterRuntime &m,
                                                 CharacterState &a, math::Quaternion &q,
                                                 unsigned clip, std::uint64_t tick, double seconds,
                                                 const PhysicsWorld &physics, bool ready = true,
                                                 double yaw = .4, SimulationVector external = {}) {
  CharacterController controller;
  return m.TickOriented(a, q, Query(clip), tick, seconds, yaw, physics, controller, ready,
                        external);
}
struct Destination final {
  World world{WorldKind::Play};
  Id scene{}, root{}, child{}, sentinel{};
};
Destination Target() {
  Destination d;
  d.scene = d.world.LoadScene("Character target");
  d.root = d.world.CreateEntity(d.scene).id;
  {
    auto &child = d.world.CreateEntity(d.scene);
    d.child = child.id;
    child.parent = d.root;
    child.light = true;
    child.light_data.intensity = 2.5;
  }
  {
    auto &sibling = d.world.CreateEntity(d.scene);
    d.sentinel = sibling.id;
    sibling.mesh_renderer = true;
    sibling.mesh_data.mesh = 78;
    sibling.mesh_data.material.shader = 9;
  }
  Transform root_pose;
  root_pose.x = 100;
  root_pose.y = 200;
  root_pose.z = -300;
  root_pose.sx = 2;
  root_pose.sy = 3;
  root_pose.sz = -4;
  const auto root_q = Axis(1, .6);
  root_pose.qx = root_q.x;
  root_pose.qy = root_q.y;
  root_pose.qz = root_q.z;
  root_pose.qw = root_q.w;
  Transform local;
  local.x = .25;
  local.y = .5;
  local.z = -.75;
  local.sx = .5;
  local.sy = 1.5;
  local.sz = 2;
  const auto child_q = Axis(2, .3);
  local.qx = child_q.x;
  local.qy = child_q.y;
  local.qz = child_q.z;
  local.qw = child_q.w;
  Transform sentinel;
  sentinel.x = 7;
  sentinel.y = 8;
  sentinel.z = 9;
  sentinel.sx = 1.25;
  sentinel.sy = 2.5;
  sentinel.sz = -.75;
  const auto sibling_q = Axis(1, .4);
  sentinel.qx = sibling_q.x;
  sentinel.qy = sibling_q.y;
  sentinel.qz = sibling_q.z;
  sentinel.qw = sibling_q.w;
  Require(d.world.SetTransforms(std::array{TransformWrite{d.root, root_pose},
                                           TransformWrite{d.child, local},
                                           TransformWrite{d.sentinel, sentinel}}) &&
              d.world.Activate(d.scene),
          "real active Play World target hierarchy");
  return d;
}
bool SameWorld(const Destination &a, const Destination &b) {
  const auto *ar = a.world.FindEntity(a.root), *br = b.world.FindEntity(b.root);
  const auto *ac = a.world.FindEntity(a.child), *bc = b.world.FindEntity(b.child);
  const auto *as = a.world.FindEntity(a.sentinel), *bs = b.world.FindEntity(b.sentinel);
  return ar && br && ac && bc && as && bs && ar->transform == br->transform && ar->parent == 0 &&
         br->parent == 0 && ac->parent == a.root && bc->parent == b.root &&
         ac->transform == bc->transform && ac->light && bc->light &&
         ac->light_data.intensity == bc->light_data.intensity && as->parent == 0 &&
         bs->parent == 0 && as->transform == bs->transform && as->mesh_renderer &&
         bs->mesh_renderer && as->mesh_data.mesh == 78 && bs->mesh_data.mesh == 78 &&
         as->mesh_data.material.shader == 9 && bs->mesh_data.material.shader == 9 &&
         a.world.WorldMatrix(a.root) == b.world.WorldMatrix(b.root) &&
         a.world.WorldMatrix(a.child) == b.world.WorldMatrix(b.child) &&
         a.world.FindScene(a.scene)->state == SceneState::Active &&
         b.world.FindScene(b.scene)->state == SceneState::Active;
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

std::optional<MotionMatchingCharacterFrame>
TickWorld(MotionMatchingCharacterRuntime &m, Destination &d, CharacterState &actor,
          math::Quaternion &q, unsigned clip, std::uint64_t tick, double seconds,
          const PhysicsWorld &physics, bool ready = true, double yaw = .4,
          SimulationVector external = {}) {
  CharacterController controller;
  return m.TickWorld(d.world, d.root, actor, q, Query(clip), tick, seconds, yaw, physics,
                     controller, ready, external);
}
void Model() {
  Fixture fixture;
  PhysicsWorld physics;
  for (unsigned scenario = 0; scenario < 2048; ++scenario) {
    MotionMatchingCharacterRuntime owner, control;
    Require(fixture.Bind(owner) && fixture.Bind(control), "independent actual character owners");
    auto actual = Target(), expected = Target();
    CharacterState actor, reference;
    auto q = Product(Axis(scenario % 3, .3), Axis((scenario + 1) % 3, -.2)), reference_q = q;
    const double yaw = .1 * (int(scenario % 13) - 6);
    MotionMatchingCharacterFrame retained;
    for (unsigned step = 0; step < 11; ++step) {
      const unsigned clip = step <= 2 || step == 10 ? 1 : step <= 5 ? 2 : 3;
      const double seconds = step == 1                                           ? .5
                             : step == 2                                         ? .75
                             : step == 3                                         ? .125
                             : step == 4 || step == 7 || step == 9 || step == 10 ? .25
                             : step == 5 || step == 8                            ? .5
                                                                                 : 0;
      const auto before = q;
      const auto result = TickWorld(owner, actual, actor, q, clip, step + 1, seconds, physics,
                                    step != 5, yaw, {0, 0, .2});
      const auto golden = Tick(control, reference, reference_q, clip, step + 1, seconds, physics,
                               step != 5, yaw, {0, 0, .2});
      Require(result && golden && Same(result->animation, golden->animation) &&
                  result->streaming_pending == golden->streaming_pending &&
                  SameActor(actor, reference) && Exact(q, reference_q),
              "World transaction equals explicit oriented character playback");
      RotationNear(q, reference_q);
      Publish(expected.world, expected.root, reference, reference_q);
      Require(SameWorld(actual, expected) &&
                  actual.world.SaveScene(actual.scene) == expected.world.SaveScene(expected.scene),
              "whole scene and exact root-child affine equal explicit publication");
      Stripped(result->animation);
      if (seconds == 0 || step == 5 || step == 9)
        Require(Exact(q, before) && Exact(result->animation.root_rotation, {}),
                "World zero/hold/endpoint never replay orientation");
      retained = *result;
      if (step == 4) {
        auto clone = owner.Clone();
        auto clone_world = actual;
        auto clone_actor = actor;
        auto clone_q = q;
        const auto next = TickWorld(*clone, clone_world, clone_actor, clone_q, 2, 6, .125, physics);
        Require(next && clone->LastTick() == 6 && owner.LastTick() == 5 &&
                    !SameWorld(actual, clone_world),
                "independent clone owns history without retaining World association");
      }
    }
    owner.Reset();
    Require(owner.LastTick() == 11 && !TickWorld(owner, actual, actor, q, 1, 12, .1, physics) &&
                bool(TickWorld(owner, actual, actor, q, 1, 12, 0, physics)) &&
                !TickWorld(owner, actual, actor, q, 1, 12, 0, physics),
            "reset retains fence and explicit zero bootstrap");
    Require(fixture.Bind(owner, 2) && !TickWorld(owner, actual, actor, q, 1, 12, 0, physics) &&
                bool(TickWorld(owner, actual, actor, q, 1, 13, 0, physics)) &&
                retained.animation.pose.joints.size() == 2,
            "rebind fence and retained owning frame");
  }
  PhysicsWorld wall;
  Require(wall.AddBody({1, {.8, 0, -10}, {1, 3, 10}, false, false, {}}), "real collision wall");
  MotionMatchingCharacterRuntime owner;
  auto destination = Target();
  CharacterState actor;
  math::Quaternion q;
  Require(fixture.Bind(owner) && TickWorld(owner, destination, actor, q, 1, 1, 0, wall, true, 0),
          "World wall bootstrap");
  const auto blocked = TickWorld(owner, destination, actor, q, 1, 2, 1, wall, true, 0);
  const auto root = destination.world.FindEntity(destination.root)->transform;
  Require(blocked && actor.position.x < .5 && root.x == actor.position.x &&
              root.y == actor.position.y && root.z == actor.position.z && !Exact(q, {}) &&
              blocked->animation.clip_time == .25,
          "resolved collision position and accepted root rotation reach real World once");
  std::cout << "MATCHED_WORLD_MODEL replay2048=1 explicit_publication=1 actual_motor=1 "
               "resolved_world=1 external_velocity=1 scale_preserved=1 child_affine=1 "
               "hierarchy=1 sentinel=1 selected_interval=1 forced_switch=1 loop=1 clamp=1 "
               "endpoint_once=1 interruption=1 events=1 root_stripped=1 full_palette=1 "
               "hold=1 zero=1 no_catchup=1 clone=1 owning=1 collision=1 reset_fence=1 "
               "rebind_fence=1\n";
}
void Limits() {
  Fixture fixture;
  PhysicsWorld physics;
  CharacterController controller;
  MotionMatchingCharacterRuntime owner;
  auto destination = Target();
  CharacterState actor;
  auto q = Axis(1, .4);
  Require(fixture.Bind(owner) && TickWorld(owner, destination, actor, q, 1, 1, 0, physics) &&
              TickWorld(owner, destination, actor, q, 1, 2, .125, physics),
          "actual World rollback baseline");
  const auto snapshot = destination.world.SaveScene(destination.scene);
  auto pristine = owner.Clone();
  auto reference = actor;
  auto reference_q = q;
  auto expected_world = destination;
  allocations_seen = 0;
  count_allocations = true;
  const auto golden = Tick(*pristine, reference, reference_q, 2, 3, .125, physics);
  count_allocations = false;
  const auto core_allocations = allocations_seen;
  Require(golden && core_allocations > 0, "positive actual non-World playback allocation count");
  Publish(expected_world.world, expected_world.root, reference, reference_q);
  for (unsigned kind = 0; kind < 5; ++kind) {
    auto invalid = destination;
    auto rotation = q;
    Id id = kind == 0   ? 0
            : kind == 1 ? std::numeric_limits<Id>::max()
            : kind == 2 ? invalid.child
                        : invalid.root;
    if (kind == 3)
      rotation = {0, 0, 0, 2};
    if (kind == 4) {
      const auto scene = invalid.world.LoadScene("invalid root");
      auto &entity = invalid.world.CreateEntity(scene);
      entity.transform.sx = 0;
      id = entity.id;
    }
    const auto before = rotation;
    allocation_failure_after = 0;
    const auto result = owner.TickWorld(invalid.world, id, actor, rotation, Query(2), 3, .125, .4,
                                        physics, controller);
    allocation_failure_after = -1;
    Require(!result && owner.LastTick() == 2 && owner.CurrentClip() == 1 &&
                owner.CurrentTime() == .375 && Exact(rotation, before) &&
                destination.world.SaveScene(destination.scene) == snapshot,
            "destination/unit guards before allocation and state publication");
  }
  unsigned failures = 0, late_failures = 0;
  bool done = false;
  for (long allowance = 0; allowance < 512 && !done; ++allowance) {
    auto trial = owner.Clone();
    auto target = destination;
    auto state = actor;
    auto rotation = q;
    allocation_failure_after = allowance;
    try {
      const auto result = TickWorld(*trial, target, state, rotation, 2, 3, .125, physics);
      allocation_failure_after = -1;
      Require(result && Same(result->animation, golden->animation) && SameActor(state, reference) &&
                  Exact(rotation, reference_q) && SameWorld(target, expected_world),
              "complete successful allocation sweep equals pristine control");
      done = true;
    } catch (const std::bad_alloc &) {
      allocation_failure_after = -1;
      ++failures;
      if (std::size_t(allowance) >= core_allocations)
        ++late_failures;
      Require(trial->LastTick() == 2 && trial->Generation() == 1 && trial->CurrentClip() == 1 &&
                  trial->CurrentTime() == .375 && SameActor(state, actor) && Exact(rotation, q) &&
                  target.world.SaveScene(target.scene) == snapshot,
              "all faults preserve full scene plus actor/q/owner/history/clock/tick");
      const auto retry = TickWorld(*trial, target, state, rotation, 2, 3, .125, physics);
      Require(retry && Same(retry->animation, golden->animation) && SameActor(state, reference) &&
                  Exact(rotation, reference_q) && SameWorld(target, expected_world),
              "same World tick retries full frame and scene exactly");
    }
  }
  Require(done && failures >= core_allocations + 3 && late_failures >= 3,
          "at least three actual late World failures after counted playback preparation");
  auto retired = destination;
  Require(retired.world.RequestUnload(retired.scene), "late scene lifecycle refusal");
  auto trial = owner.Clone();
  auto state = actor;
  auto rotation = q;
  const auto old_root = retired.world.FindEntity(retired.root)->transform;
  allocations_seen = 0;
  count_allocations = true;
  const auto rejected = TickWorld(*trial, retired, state, rotation, 2, 3, .125, physics);
  count_allocations = false;
  Require(!rejected && allocations_seen >= core_allocations + 3 && trial->LastTick() == 2 &&
              trial->CurrentClip() == 1 && trial->CurrentTime() == .375 &&
              SameActor(state, actor) && Exact(rotation, q) &&
              retired.world.FindEntity(retired.root)->transform == old_root &&
              retired.world.FindScene(retired.scene)->state == SceneState::Unloading,
          "late unload refusal keeps prepared selection and host state");
  auto replacement = destination;
  const auto recovered = TickWorld(*trial, replacement, state, rotation, 2, 3, .125, physics);
  Require(recovered && Same(recovered->animation, golden->animation) &&
              SameActor(state, reference) && Exact(rotation, reference_q) &&
              SameWorld(replacement, expected_world),
          "live destination same-tick retry");
  retired.world.EndFrame();
  allocation_failure_after = 0;
  const auto unloaded = TickWorld(owner, retired, actor, q, 2, 3, .125, physics);
  allocation_failure_after = -1;
  Require(!unloaded && owner.LastTick() == 2, "unloaded entity noalloc guard");
  auto bad_query = Query(2);
  bad_query.schema_version = 0;
  Require(!owner.TickWorld(destination.world, destination.root, actor, q, bad_query, 3, .125, .4,
                           physics, controller) &&
              owner.LastTick() == 2 && destination.world.SaveScene(destination.scene) == snapshot,
          "query failure publishes no World");
  auto hold_control = owner.Clone();
  auto held_actor = actor;
  auto held_q = q;
  allocations_seen = 0;
  count_allocations = true;
  const auto held_frame = hold_control->TickOriented(held_actor, held_q, bad_query, 3, .5, .4,
                                                     physics, controller, false);
  count_allocations = false;
  const auto hold_core_allocations = allocations_seen;
  Require(held_frame && hold_core_allocations > 0, "count real held output allocations");
  unsigned hold_failures = 0, late_hold_failures = 0;
  bool hold_done = false;
  for (long allowance = 0; allowance < 512 && !hold_done; ++allowance) {
    auto held_owner = owner.Clone();
    auto held_world = destination;
    auto held_state = actor;
    auto held_rotation = q;
    allocation_failure_after = allowance;
    try {
      const auto accepted =
          held_owner->TickWorld(held_world.world, held_world.root, held_state, held_rotation,
                                bad_query, 3, .5, .4, physics, controller, false);
      allocation_failure_after = -1;
      Require(accepted && Same(accepted->animation, held_frame->animation) &&
                  SameActor(held_state, held_actor) && Exact(held_rotation, held_q) &&
                  SameWorld(held_world, destination),
              "successful held World allocation sweep");
      hold_done = true;
    } catch (const std::bad_alloc &) {
      allocation_failure_after = -1;
      ++hold_failures;
      late_hold_failures += std::size_t(allowance) >= hold_core_allocations;
      Require(held_owner->LastTick() == 2 && held_owner->CurrentTime() == .375 &&
                  SameActor(held_state, actor) && Exact(held_rotation, q) &&
                  held_world.world.SaveScene(held_world.scene) == snapshot,
              "held allocation failure preserves scene and old velocity/clock/tick");
      const auto retry =
          held_owner->TickWorld(held_world.world, held_world.root, held_state, held_rotation,
                                bad_query, 3, .5, .4, physics, controller, false);
      Require(retry && Same(retry->animation, held_frame->animation) &&
                  SameActor(held_state, held_actor) && Exact(held_rotation, held_q) &&
                  SameWorld(held_world, destination),
              "held same-tick full-state retry");
    }
  }
  Require(hold_done && hold_failures >= hold_core_allocations + 3 && late_hold_failures >= 3,
          "three late held World faults after actual held output preparation");
  auto hold_world = destination;
  Require(hold_world.world.RequestUnload(hold_world.scene), "hold lifecycle target");
  const auto hold = owner.TickWorld(hold_world.world, hold_world.root, actor, q, bad_query, 3, .5,
                                    .4, physics, controller, false);
  Require(!hold && owner.LastTick() == 2 && owner.CurrentTime() == .375,
          "held output prepares but cannot partially publish when World refuses");
  auto live_hold = destination;
  const auto resumed = owner.TickWorld(live_hold.world, live_hold.root, actor, q, bad_query, 3, .5,
                                       .4, physics, controller, false);
  Require(resumed && resumed->streaming_pending && owner.LastTick() == 3 &&
              owner.CurrentTime() == .375 && Exact(resumed->animation.root_rotation, {}) &&
              resumed->animation.events.empty() &&
              live_hold.world.SaveScene(live_hold.scene) == snapshot,
          "hold ignores invalid query, preserves scene and has same-tick retry");
  auto overflow_owner = pristine->Clone();
  auto overflow_world = expected_world;
  auto overflow_actor = reference;
  overflow_actor.position.x = std::numeric_limits<double>::max();
  const auto overflow_before = overflow_actor;
  auto overflow_q = reference_q;
  Require(!TickWorld(*overflow_owner, overflow_world, overflow_actor, overflow_q, 2, 4, 1, physics,
                     true, 0, {std::numeric_limits<double>::max(), 0, 0}) &&
              overflow_owner->LastTick() == 3 && SameActor(overflow_actor, overflow_before) &&
              Exact(overflow_q, reference_q) && SameWorld(overflow_world, expected_world),
          "motor overflow precedes World publication");
  Fixture quota;
  quota.config.maximum_events_per_update = 1;
  MotionMatchingCharacterRuntime bounded;
  auto quota_world = Target();
  CharacterState bounded_actor;
  math::Quaternion bounded_q;
  Require(quota.Bind(bounded) &&
              TickWorld(bounded, quota_world, bounded_actor, bounded_q, 1, 1, 0, physics),
          "quota World bootstrap");
  const auto quota_snapshot = quota_world.world.SaveScene(quota_world.scene);
  Require(!TickWorld(bounded, quota_world, bounded_actor, bounded_q, 1, 2, 1, physics) &&
              bounded.LastTick() == 1 && bounded.CurrentTime() == .25 && Exact(bounded_q, {}) &&
              quota_world.world.SaveScene(quota_world.scene) == quota_snapshot,
          "event quota keeps complete scene and owner");
  Require(bool(TickWorld(bounded, quota_world, bounded_actor, bounded_q, 1, 2, .125, physics)),
          "quota same tick recovery");
  Fixture legacy_fixture;
  legacy_fixture.config.extract_root_rotation = false;
  MotionMatchingCharacterRuntime legacy, unbound;
  Require(legacy_fixture.Bind(legacy), "legacy binding remains available");
  allocation_failure_after = 0;
  const auto legacy_result =
      TickWorld(legacy, quota_world, bounded_actor, bounded_q, 1, 1, 0, physics);
  const auto unbound_result =
      TickWorld(unbound, quota_world, bounded_actor, bounded_q, 1, 1, 0, physics);
  allocation_failure_after = -1;
  Require(!legacy_result && !unbound_result && !legacy.LastTick() && !unbound.LastTick(),
          "World entry refuses unbound or non-oriented owners before allocation");
  std::cout << "MATCHED_WORLD_LIMITS destination_preflight=1 unit_preflight=1 parent_guard=1 "
               "invalid_trs=1 full_allocation=1 counted_core=1 late_world_allocation=1 "
               "whole_scene=1 whole_owner=1 same_tick_retry=1 unloading=1 unloaded=1 "
               "query_guard=1 hold_query=1 hold_world_rollback=1 hold_allocation=1 "
               "motor_overflow=1 event_quota=1\n";
}

void Quad(math::Quaternion q) {
  std::cout << '[' << q.x << ',' << q.y << ',' << q.z << ',' << q.w << ']';
}
template <class T> void Matrix(const T &m) {
  std::cout << '[';
  for (unsigned i = 0; i < 16; ++i) {
    if (i)
      std::cout << ',';
    std::cout << m[i];
  }
  std::cout << ']';
}
void TransformValue(const Transform &t) {
  std::cout << '[' << t.x << ',' << t.y << ',' << t.z << ',' << t.qx << ',' << t.qy << ',' << t.qz
            << ',' << t.qw << ',' << t.sx << ',' << t.sy << ',' << t.sz << ']';
}
void Wire() {
  Fixture f;
  f.config.transition_seconds = 0;
  unsigned id{};
  math::Quaternion initial;
  double first{}, yaw{};
  while (std::cin >> id >> initial.x >> initial.y >> initial.z >> initial.w >> first >> yaw) {
    MotionMatchingCharacterRuntime owner;
    Require(f.Bind(owner), "wire actual matching character");
    CharacterState actor;
    auto q = initial;
    PhysicsWorld physics;
    auto destination = Target();
    auto &world = destination.world;
    const auto root = destination.root;
    for (unsigned step = 0; step < 11; ++step) {
      const unsigned clip = step <= 2 || step == 10 ? 1 : step <= 5 ? 2 : 3;
      const double seconds = step == 1                                           ? first
                             : step == 2                                         ? 1.25 - first
                             : step == 3                                         ? .125
                             : step == 4 || step == 7 || step == 9 || step == 10 ? .25
                             : step == 5 || step == 8                            ? .5
                                                                                 : 0;
      const bool ready = step != 5;
      const auto output = TickWorld(owner, destination, actor, q, clip, step + 1, seconds, physics,
                                    ready, yaw, {0, 0, .2});
      Require(bool(output), "wire accepted oriented matching");
      const auto matrix = world.WorldMatrix(root);
      Require(bool(matrix), "wire actual World matrix");
      const auto &a = output->animation;
      std::cout << std::setprecision(17) << "{\"id\":" << id << ",\"phase\":" << step
                << ",\"tick\":" << *owner.LastTick() << ",\"animation_tick\":" << a.tick
                << ",\"clip\":" << a.clip << ",\"clock\":" << a.clip_time
                << ",\"feature_time\":" << a.feature_sample_time << ",\"switched\":" << a.switched
                << ",\"searched\":" << a.searched << ",\"hold\":" << output->streaming_pending
                << ",\"position\":[" << actor.position.x << ',' << actor.position.y << ','
                << actor.position.z << "],\"orientation\":";
      Quad(q);
      std::cout << ",\"root_delta\":";
      Quad(a.root_rotation);
      std::cout << ",\"root_joint\":";
      Quad(a.pose.joints[0].rotation);
      std::cout << ",\"clip_delta\":[" << a.clip_displacement.x << ',' << a.clip_displacement.y
                << ',' << a.clip_displacement.z << ']';
      std::cout << ",\"root_palette\":";
      Matrix(a.pose.skinning_matrices[0]);
      std::cout << ",\"child_palette\":";
      Matrix(a.pose.skinning_matrices[1]);
      std::cout << ",\"world_matrix\":";
      Matrix(*matrix);
      std::cout << ",\"child_world\":";
      Matrix(*world.WorldMatrix(destination.child));
      std::cout << ",\"child_local\":";
      TransformValue(world.FindEntity(destination.child)->transform);
      std::cout << ",\"sentinel\":";
      TransformValue(world.FindEntity(destination.sentinel)->transform);
      std::cout << ",\"hierarchy\":[" << (world.FindEntity(root)->parent == 0) << ','
                << (world.FindEntity(destination.child)->parent == root) << ','
                << (world.FindEntity(destination.sentinel)->parent == 0) << ']';
      std::cout << ",\"sentinel_components\":["
                << world.FindEntity(destination.sentinel)->mesh_renderer << ','
                << world.FindEntity(destination.sentinel)->mesh_data.mesh << ','
                << world.FindEntity(destination.sentinel)->mesh_data.material.shader << ']';
      std::cout << ",\"child_light\":" << world.FindEntity(destination.child)->light_data.intensity
                << ",\"scene_active\":"
                << (world.FindScene(destination.scene)->state == SceneState::Active);
      std::cout << ",\"events\":[";
      for (unsigned i = 0; i < a.events.size(); ++i) {
        if (i)
          std::cout << ',';
        const auto &e = a.events[i];
        std::cout << '[' << e.id << ',' << e.payload << ',' << e.clip_seconds << ','
                  << e.elapsed_seconds << ',' << e.cycle << ']';
      }
      std::cout << "],\"raw\":[";
      if (!step)
        for (unsigned c = 0; c < 3; ++c) {
          if (c)
            std::cout << ',';
          std::cout << '"';
          for (auto byte : f.clips[c].poses.Bytes())
            std::cout << std::hex << std::setw(2) << std::setfill('0') << unsigned(byte)
                      << std::dec;
          std::cout << '"';
        }
      std::cout << "]}\n";
    }
  }
}
} // namespace
int main(int argc, char **argv) {
  try {
    const std::string_view mode = argc > 1 ? argv[1] : "model";
    if (mode == "model")
      Model();
    else if (mode == "limits")
      Limits();
    else if (mode == "wire")
      Wire();
    else
      return 2;
    return 0;
  } catch (const std::exception &error) {
    allocation_failure_after = -1;
    count_allocations = false;
    std::cerr << error.what() << '\n';
    return 1;
  }
}
