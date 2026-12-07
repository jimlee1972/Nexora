#include "Nexora/AnimationIntegration/AuthoredCharacterStateMachine.h"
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
    Near(f.pose.skinning_matrices[0][n], identity.values[n]);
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

constexpr std::int64_t ExactInteger = 9007199254740993LL;
CharacterAnimationTransition Edge(std::uint64_t id, std::uint64_t from, std::uint64_t to,
                                  std::uint64_t trigger, std::int32_t priority = 0) {
  CharacterAnimationTransition e;
  e.id = id;
  e.from = from;
  e.to = to;
  e.priority = priority;
  e.blend_seconds = .2;
  if (trigger)
    e.conditions.push_back(
        {trigger, CharacterAnimationCompare::Triggered, CharacterAnimationTrigger{}});
  return e;
}
CharacterAnimationProgram Program() {
  CharacterAnimationProgram p;
  p.initial_state = 10;
  p.states = {{30, 3, .125}, {10, 1, 0}, {20, 2, .375}};
  p.parameters = {{11, CharacterAnimationTrigger{}},
                  {12, CharacterAnimationTrigger{}},
                  {13, CharacterAnimationTrigger{}},
                  {14, ExactInteger},
                  {15, true}};
  auto first = Edge(100, 10, 20, 11, 10);
  first.minimum_state_seconds = 1;
  first.exit_normalized_time = 1.25;
  first.synchronization = AuthoredClipSync::MarkersOrPhase;
  first.conditions.push_back({14, CharacterAnimationCompare::Equal, ExactInteger});
  auto losing = Edge(101, 0, 30, 12, 9);
  losing.scope = CharacterAnimationTransitionScope::AnyState;
  losing.minimum_state_seconds = 1;
  losing.exit_normalized_time = 1.25;
  auto attack = Edge(110, 20, 30, 13);
  attack.minimum_state_seconds = .125;
  auto done = Edge(120, 30, 10, 0);
  done.require_completed = true;
  done.conditions = {{15, CharacterAnimationCompare::Equal, true}};
  p.transitions = {losing, done, attack, first};
  return p;
}
bool Bind(AuthoredCharacterStateMachine &m, std::span<const AuthoredCharacterClip> clips,
          const CharacterAnimationProgram &program = Program(), std::uint64_t generation = 1,
          AuthoredCharacterConfig config = {},
          std::span<const AuthoredCharacterLayer> layers = {}) {
  const std::array<std::int32_t, 2> parents{-1, 0};
  std::array<math::Matrix4, 2> inverse{};
  inverse[1](1, 3) = -1;
  return m.Bind(generation, 77, parents, inverse, clips, program, config, {}, layers);
}
AuthoredCharacterLayer Layer() {
  AuthoredCharacterLayer layer;
  layer.additive.id = 9;
  layer.duration = 1;
  layer.looping = true;
  layer.additive.poses = Poses(2);
  layer.additive.reference.resize(2);
  return layer;
}
bool SameFrame(const CharacterAnimationStateFrame &a, const CharacterAnimationStateFrame &b) {
  return a.state == b.state && a.state_seconds == b.state_seconds && a.transition == b.transition &&
         SameFrame(a.playback, b.playback);
}
void Arm(AuthoredCharacterStateMachine &m) {
  Require(m.FireTrigger(11) && m.FireTrigger(12) && m.GetInteger(14) == ExactInteger,
          "typed inputs above double exact range");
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
void Model() {
  const auto clips = Clips();
  const auto program = Program();
  const auto layer = Layer();
  const std::array layers{AuthoredLayerCommand{9, 0, .5}};
  PhysicsWorld physics;
  Ground(physics);
  CharacterController controller;
  for (unsigned n = 0; n < 2048; ++n) {
    auto destination = Target();
    auto control_destination = Target();
    Destination clone_destination;
    AuthoredCharacterStateMachine m;
    AuthoredCharacterPlayer control;
    Require(Bind(m, clips, program, 1, {}, std::span(&layer, 1)) &&
                Bind(control, clips, 1, {}, std::span(&layer, 1)),
            "oriented state and explicit control owners");
    Arm(m);
    CharacterState actor, reference_actor;
    auto q = Axis(0, .03 * (n % 19)), reference_q = q;
    const double yaw = .03 * (n % 13);
    const std::array<std::uint64_t, 10> states{10, 10, 10, 10, 20, 20, 30, 30, 10, 10};
    const std::array<std::uint64_t, 10> edges{0, 0, 0, 0, 100, 0, 110, 0, 120, 0};
    const std::array<double, 10> seconds{0, .75, .5, .5, 0, .125, .125, .5, 0, .25};
    const std::array<double, 10> residency{0, .75, 1.25, 1.25, 0, .125, .125, .625, 0, .25};
    std::unique_ptr<AuthoredCharacterStateMachine> clone;
    CharacterState clone_actor;
    math::Quaternion clone_q;
    for (unsigned phase = 0; phase < 10; ++phase) {
      if (phase == 5)
        Require(m.ResetTrigger(12) && m.FireTrigger(13),
                "host inputs after losing trigger retained");
      const auto before = q;
      const auto f = m.TickWorld(destination.world, destination.root, actor, q, phase + 1,
                                 seconds[phase], yaw, physics, controller, phase != 3, {}, layers);
      AuthoredClipCommand command{states[phase] / 10,
                                  states[phase] == 20   ? .375
                                  : states[phase] == 30 ? .125
                                                        : 0,
                                  .2, edges[phase] != 0};
      if (phase == 4)
        command.synchronization = AuthoredClipSync::MarkersOrPhase;
      if (!edges[phase])
        command.transition_seconds = 0;
      const auto expected =
          control.TickOriented(reference_actor, reference_q, command, phase + 1, seconds[phase],
                               yaw, physics, controller, phase != 3, {}, layers);
      Require(f && expected && SameFrame(f->playback, *expected) &&
                  SameActor(actor, reference_actor) && Exact(q, reference_q),
              "typed graph equals independent explicit player script");
      Publish(control_destination.world, control_destination.root, reference_actor, reference_q);
      Require(SameWorld(destination, control_destination),
              "root/child exact affine and sentinel World publication matches control");
      Require(f->state == states[phase] && f->transition.value_or(0) == edges[phase] &&
                  f->state_seconds == residency[phase],
              "previous accepted boundary graph decisions");
      InPlace(f->playback);
      if (phase == 0 || phase == 3 || phase == 4 || phase == 8)
        Require(Exact(q, before) && Exact(f->playback.root_rotation, {}),
                "bootstrap/hold/zero transition exact orientation");
      if (phase <= 3)
        Require(m.TriggerPending(11) == true && m.TriggerPending(12) == true,
                "bootstrap minimum exit and hold retain latches");
      if (phase == 4)
        Require(m.TriggerPending(11) == false && m.TriggerPending(12) == true &&
                    f->playback.synchronization && f->playback.synchronization->marker_synced &&
                    f->playback.synchronization->incoming_seconds == .25,
                "winning marker edge consumes participating trigger only");
      if (phase == 5) {
        Require(m.TriggerPending(13) == true, "minimum residency delays next edge");
        clone = m.Clone();
        clone_destination = destination;
        clone_actor = actor;
        clone_q = q;
      }
      if (phase == 6) {
        const auto copy =
            clone->TickWorld(clone_destination.world, clone_destination.root, clone_actor, clone_q,
                             phase + 1, seconds[phase], yaw, physics, controller, true, {}, layers);
        Require(copy && SameFrame(*f, *copy) && SameActor(actor, clone_actor) &&
                    Exact(q, clone_q) && m.TriggerPending(13) == false,
                "independent graph clone interruption/trigger replay");
        Require(SameWorld(destination, clone_destination),
                "clones borrow independent World destinations");
      }
      if (phase == 7)
        Require(f->playback.completed, "nonloop completion reaches graph next boundary");
      Require(f->playback.layers.size() == 1, "graph forwards authored additive clocks");
    }
    Require(destination.world.SaveScene(destination.scene) ==
                control_destination.world.SaveScene(control_destination.scene),
            "whole World scene record retained");
    m.Reset();
    Require(m.LastTick() == 10 && m.CurrentState() == 10 && m.TriggerPending(11) == false &&
                !m.TickWorld(destination.world, destination.root, actor, q, 10, 0, yaw, physics,
                             controller) &&
                !m.TickWorld(destination.world, destination.root, actor, q, 11, .125, yaw, physics,
                             controller),
            "reset preserves tick fence and bootstrap");
    Require(bool(m.TickWorld(destination.world, destination.root, actor, q, 11, 0, yaw, physics,
                             controller)),
            "fresh graph zero bootstrap");
  }
  auto self = program;
  self.transitions = {Edge(130, 0, 10, 11)};
  self.transitions[0].scope = CharacterAnimationTransitionScope::AnyState;
  self.transitions[0].allow_any_state_reentry = true;
  auto reentry_destination = Target();
  AuthoredCharacterStateMachine reentry;
  Require(Bind(reentry, clips, self), "AnyState reentry program");
  Arm(reentry);
  CharacterState a;
  math::Quaternion q;
  Require(bool(reentry.TickWorld(reentry_destination.world, reentry_destination.root, a, q, 1, 0, 0,
                                 physics, controller)),
          "AnyState bootstrap never evaluates edges");
  auto f = reentry.TickWorld(reentry_destination.world, reentry_destination.root, a, q, 2, .125, 0,
                             physics, controller);
  Require(f && f->transition == 130 && reentry.TriggerPending(11) == false,
          "explicit AnyState self restart");
  RotationNear(q, *Track(clips[0]).Delta(0, .125, true));
  const auto before = q;
  Require(reentry.FireTrigger(11), "refire self trigger");
  f = reentry.TickWorld(reentry_destination.world, reentry_destination.root, a, q, 3, 0, 0, physics,
                        controller);
  Require(f && f->transition == 130 && Exact(q, before) && Exact(f->playback.root_rotation, {}),
          "zero self edge never replays orientation");
  auto fixed = program;
  fixed.transitions.clear();
  auto wall_destination = Target();
  AuthoredCharacterStateMachine wall_owner;
  Require(Bind(wall_owner, clips, fixed), "fixed graph for wall");
  PhysicsWorld wall;
  Ground(wall);
  Require(wall.AddBody({2, {.8, 0, -10}, {1, 3, 10}, false, false, {}}), "real graph wall");
  CharacterState blocked;
  math::Quaternion rotation;
  Require(bool(wall_owner.TickWorld(wall_destination.world, wall_destination.root, blocked,
                                    rotation, 1, 0, 0, wall, controller)),
          "wall graph bootstrap");
  auto collision = wall_owner.TickWorld(wall_destination.world, wall_destination.root, blocked,
                                        rotation, 2, 1, 0, wall, controller, true, {0, 0, .1});
  Require(collision && collision->playback.movement.actual_motion.x <
                           collision->playback.movement.requested_motion.x,
          "graph keeps real translation collision authority");
  RotationNear(rotation, *Track(clips[0]).Delta(0, 1, true));
  auto actual = wall_destination.world.FindEntity(wall_destination.root)->transform;
  Require(actual.x == blocked.position.x && actual.y == blocked.position.y &&
              actual.z == blocked.position.z && collision->playback.world_root_motion.z == 0,
          "publish resolved collision position, never requested displacement");
  Near(collision->playback.movement.requested_motion.z, .1);
  // The existing bounded controller cancels all horizontal motion at an unsteppable wall.
  // Independently witness accepted external velocity against the unobstructed floor world.
  const auto previous = blocked.position;
  const auto external =
      wall_owner.TickWorld(wall_destination.world, wall_destination.root, blocked, rotation, 3,
                           .125, 0, physics, controller, true, {0, 0, .2});
  Require(external && external->playback.world_root_motion.z == 0,
          "external velocity remains separate from authored root metadata");
  Near(blocked.position.z - previous.z, .025);
  Near(external->playback.movement.actual_motion.z, .025);
  actual = wall_destination.world.FindEntity(wall_destination.root)->transform;
  Require(actual.x == blocked.position.x && actual.y == blocked.position.y &&
              actual.z == blocked.position.z,
          "publish accepted external velocity from resolved actor position");
  Require(actual.sx == 2 && actual.sy == 3 && actual.sz == -4,
          "visual scale never rescales motor motion");
  std::cout << "STATE_WORLD_MODEL replay2048=1 explicit_publication=1 root_entity=1 actual_motor=1 "
               "resolved_world=1 external_velocity=1 scale_preserved=1 child_affine=1 sentinel=1 "
               "hierarchy=1 trigger_commit=1 marker_entry=1 any_reentry=1 hold=1 zero_transition=1 "
               "no_catchup=1 interruption=1 owning=1 additive=1 collision=1 root_stripped=1 "
               "reset_fence=1\n";
}

void Limits() {
  const auto clips = Clips();
  const auto program = Program();
  const auto layer = Layer();
  const std::array layers{AuthoredLayerCommand{9, 0, .5}};
  PhysicsWorld physics;
  Ground(physics);
  CharacterController controller;
  auto destination = Target();
  AuthoredCharacterStateMachine m;
  Require(Bind(m, clips, program, 1, {}, std::span(&layer, 1)),
          "World transaction baseline binding");
  Arm(m);
  CharacterState actor;
  math::Quaternion q;
  Require(bool(m.TickWorld(destination.world, destination.root, actor, q, 1, 0, 0, physics,
                           controller, true, {}, layers)) &&
              bool(m.TickWorld(destination.world, destination.root, actor, q, 2, .75, 0, physics,
                               controller, true, {}, layers)) &&
              bool(m.TickWorld(destination.world, destination.root, actor, q, 3, .5, 0, physics,
                               controller, true, {}, layers)),
          "eligible World graph baseline");
  const auto snapshot = destination.world.SaveScene(destination.scene);
  Require(bool(snapshot), "baseline full World snapshot");
  auto expected_owner = m.Clone();
  auto expected_actor = actor;
  auto expected_q = q;
  auto expected_destination = destination;
  allocations_seen = 0;
  count_allocations = true;
  const auto expected = expected_owner->TickOriented(expected_actor, expected_q, 4, .125, 0,
                                                     physics, controller, true, {}, layers);
  count_allocations = false;
  const auto core_allocations = allocations_seen;
  Require(expected && expected->transition == 100 && core_allocations > 0,
          "control graph allocation count and selected transition");
  Publish(expected_destination.world, expected_destination.root, expected_actor, expected_q);
  for (unsigned kind = 0; kind < 5; ++kind) {
    auto invalid = destination;
    Id id = kind == 0   ? 0
            : kind == 1 ? std::numeric_limits<Id>::max()
            : kind == 2 ? invalid.child
                        : invalid.root;
    auto orientation = q;
    if (kind == 3)
      orientation = {0, 0, 0, 2};
    if (kind == 4) {
      auto scene = invalid.world.LoadScene("invalid root");
      auto &entity = invalid.world.CreateEntity(scene);
      entity.transform.sx = 0;
      id = entity.id;
    }
    allocation_failure_after = 0;
    const auto f = m.TickWorld(invalid.world, id, actor, orientation, 4, .125, 0, physics,
                               controller, true, {}, layers);
    allocation_failure_after = -1;
    Require(!f && m.LastTick() == 3 && m.CurrentState() == 10 && m.StateSeconds() == 1.25 &&
                m.TriggerPending(11) == true,
            "destination/unit preflight before allocation");
    Require(destination.world.SaveScene(destination.scene) == snapshot,
            "preflight never publishes World");
  }
  bool done = false;
  unsigned failures = 0, late_failures = 0;
  for (long allowed = 0; allowed < 512 && !done; ++allowed) {
    auto trial = m.Clone();
    auto state = actor;
    auto orientation = q;
    auto target = destination;
    allocation_failure_after = allowed;
    try {
      const auto f = trial->TickWorld(target.world, target.root, state, orientation, 4, .125, 0,
                                      physics, controller, true, {}, layers);
      allocation_failure_after = -1;
      Require(f && SameFrame(*f, *expected) && SameActor(state, expected_actor) &&
                  Exact(orientation, expected_q) && SameWorld(target, expected_destination) &&
                  trial->TriggerPending(11) == false && trial->TriggerPending(12) == true,
              "full World success equals explicit control");
      done = true;
    } catch (const std::bad_alloc &) {
      allocation_failure_after = -1;
      ++failures;
      if (std::size_t(allowed) >= core_allocations)
        ++late_failures;
      Require(trial->LastTick() == 3 && trial->CurrentState() == 10 &&
                  trial->StateSeconds() == 1.25 && trial->GetInteger(14) == ExactInteger &&
                  trial->TriggerPending(11) == true && trial->TriggerPending(12) == true &&
                  SameActor(state, actor) && Exact(orientation, q) &&
                  target.world.SaveScene(target.scene) == snapshot,
              "whole graph/actor/quaternion/World rollback at every allocation");
      const auto f = trial->TickWorld(target.world, target.root, state, orientation, 4, .125, 0,
                                      physics, controller, true, {}, layers);
      Require(f && SameFrame(*f, *expected) && SameActor(state, expected_actor) &&
                  Exact(orientation, expected_q) && SameWorld(target, expected_destination) &&
                  trial->TriggerPending(11) == false && trial->TriggerPending(12) == true,
              "same tick retries history/events/marker/layer/World exactly");
    }
  }
  Require(done && failures >= core_allocations + 3 && late_failures >= 3,
          "complete final World gate allocations after full graph preparation");
  auto retired = destination;
  Require(retired.world.RequestUnload(retired.scene), "retire scene before publication");
  auto trial = m.Clone();
  auto state = actor;
  auto orientation = q;
  const auto old_root = retired.world.FindEntity(retired.root)->transform;
  allocations_seen = 0;
  count_allocations = true;
  const auto rejected = trial->TickWorld(retired.world, retired.root, state, orientation, 4, .125,
                                         0, physics, controller, true, {}, layers);
  count_allocations = false;
  Require(!rejected && allocations_seen >= core_allocations + 3 && trial->CurrentState() == 10 &&
              trial->StateSeconds() == 1.25 && trial->LastTick() == 3 &&
              trial->TriggerPending(11) == true && SameActor(state, actor) &&
              Exact(orientation, q) &&
              retired.world.FindEntity(retired.root)->transform == old_root &&
              retired.world.FindScene(retired.scene)->state == SceneState::Unloading,
          "late lifecycle refusal preserves prepared graph and host state");
  auto replacement = destination;
  const auto accepted = trial->TickWorld(replacement.world, replacement.root, state, orientation, 4,
                                         .125, 0, physics, controller, true, {}, layers);
  Require(accepted && SameFrame(*accepted, *expected) &&
              SameWorld(replacement, expected_destination) && Exact(orientation, expected_q),
          "explicit live destination same-tick retry after unload refusal");
  retired.world.EndFrame();
  allocation_failure_after = 0;
  const auto unloaded = m.TickWorld(retired.world, retired.root, actor, q, 4, .125, 0, physics,
                                    controller, true, {}, layers);
  allocation_failure_after = -1;
  Require(!unloaded && m.LastTick() == 3, "unloaded destination noalloc guard");
  auto quota_program = program;
  quota_program.states[0].start_seconds = 0;
  quota_program.transitions = {Edge(140, 10, 30, 11)};
  quota_program.transitions[0].blend_seconds = 0;
  AuthoredCharacterStateMachine quota;
  auto quota_world = Target();
  CharacterState s;
  math::Quaternion r;
  Require(Bind(quota, clips, quota_program, 1, {1, 1}) &&
              bool(quota.TickWorld(quota_world.world, quota_world.root, s, r, 1, 0, 0, physics,
                                   controller)) &&
              quota.FireTrigger(11),
          "quota World bootstrap");
  const auto quota_snapshot = quota_world.world.SaveScene(quota_world.scene);
  const auto quota_actor = s;
  Require(
      !quota.TickWorld(quota_world.world, quota_world.root, s, r, 2, .5, 0, physics, controller) &&
          quota.CurrentState() == 10 && quota.LastTick() == 1 && quota.TriggerPending(11) == true &&
          SameActor(s, quota_actor) && Exact(r, {}) &&
          quota_world.world.SaveScene(quota_world.scene) == quota_snapshot,
      "player quota failure precedes any World publication");
  Require(bool(quota.TickWorld(quota_world.world, quota_world.root, s, r, 2, .125, 0, physics,
                               controller)) &&
              quota.TriggerPending(11) == false,
          "quota same tick World retry");
  auto bad_actor = actor;
  bad_actor.position.x = std::numeric_limits<double>::max();
  const auto bad_before = bad_actor;
  trial = m.Clone();
  orientation = q;
  auto motor_world = destination;
  Require(!trial->TickWorld(motor_world.world, motor_world.root, bad_actor, orientation, 4, 1, 0,
                            physics, controller, true, {std::numeric_limits<double>::max(), 0, 0},
                            layers) &&
              trial->LastTick() == 3 && trial->CurrentState() == 10 &&
              trial->TriggerPending(11) == true && SameActor(bad_actor, bad_before) &&
              Exact(orientation, q) && motor_world.world.SaveScene(motor_world.scene) == snapshot,
          "motor refusal never writes World or graph");
  auto none = clips;
  for (auto &c : none) {
    c.root_rotation.reset();
    c.rotation_source = AuthoredRootRotationSource::None;
  }
  auto fixed = program;
  fixed.transitions.clear();
  AuthoredCharacterStateMachine styles;
  auto style_world = Target();
  CharacterState t;
  math::Quaternion world_q;
  Require(Bind(styles, none, fixed) && bool(styles.Tick(t, 1, 0, 0, physics, controller)),
          "legacy style bootstrap");
  const auto style_snapshot = style_world.world.SaveScene(style_world.scene);
  Require(!styles.TickWorld(style_world.world, style_world.root, t, world_q, 2, 0, 0, physics,
                            controller) &&
              styles.LastTick() == 1 &&
              style_world.world.SaveScene(style_world.scene) == style_snapshot,
          "style refusal keeps World");
  styles.Reset();
  Require(!styles.TickWorld(style_world.world, style_world.root, t, world_q, 1, 0, 0, physics,
                            controller) &&
              bool(styles.TickWorld(style_world.world, style_world.root, t, world_q, 2, 0, 0,
                                    physics, controller)),
          "reset opens oriented World epoch, preserves fence");
  Require(bool(styles.TickOriented(t, world_q, 3, .125, 0, physics, controller)) &&
              bool(styles.TickWorld(style_world.world, style_world.root, t, world_q, 4, .125, 0,
                                    physics, controller)),
          "oriented and World entries share the existing style");
  Require(Bind(styles, none, fixed, 2) && styles.LastTick() == 4 &&
              !styles.TickWorld(style_world.world, style_world.root, t, world_q, 5, .125, 0,
                                physics, controller) &&
              bool(styles.TickWorld(style_world.world, style_world.root, t, world_q, 5, 0, 0,
                                    physics, controller)),
          "rebind retains World tick fence and bootstrap");
  AuthoredCharacterStateMachine unbound;
  allocation_failure_after = 0;
  const auto no = unbound.TickWorld(destination.world, destination.root, actor, q, 1, 0, 0, physics,
                                    controller);
  allocation_failure_after = -1;
  Require(!no && !unbound.LastTick(), "unbound World guard");
  std::cout
      << "STATE_WORLD_LIMITS destination_preflight=1 unit_preflight=1 unbound=1 parent_guard=1 "
         "invalid_trs=1 full_allocation=1 late_world_allocation=1 whole_scene=1 whole_graph=1 "
         "trigger_rollback=1 same_tick_retry=1 unloading=1 unloaded=1 event_quota=1 "
         "motor_overflow=1 explicit_style=1 shared_oriented_style=1 reset_fence=1 rebind_fence=1\n";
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

void Pose(const Transform &t) {
  std::cout << '[' << t.x << ',' << t.y << ',' << t.z << ',' << t.qx << ',' << t.qy << ',' << t.qz
            << ',' << t.qw << ',' << t.sx << ',' << t.sy << ',' << t.sz << ']';
}
void Wire() {
  const auto clips = Clips();
  auto program = Program();
  for (auto &edge : program.transitions)
    edge.blend_seconds = 0;
  unsigned id{};
  math::Quaternion initial;
  double first{}, second{}, yaw{};
  while (std::cin >> id >> initial.x >> initial.y >> initial.z >> initial.w >> first >> second >>
         yaw) {
    AuthoredCharacterStateMachine m;
    Require(Bind(m, clips, program), "wire state graph");
    Arm(m);
    CharacterState actor;
    auto q = initial;
    PhysicsWorld physics;
    Ground(physics);
    CharacterController controller;
    auto destination = Target();
    auto &w = destination.world;
    const auto entity = destination.root;
    for (unsigned phase = 0; phase < 10; ++phase) {
      if (phase == 5)
        Require(m.ResetTrigger(12) && m.FireTrigger(13), "wire pending inputs");
      const double seconds = phase == 1                 ? first
                             : phase == 2               ? second
                             : phase == 3               ? .5
                             : phase == 5 || phase == 6 ? .125
                             : phase == 7               ? .5
                             : phase == 9               ? .25
                                                        : 0;
      const auto output = m.TickWorld(w, entity, actor, q, phase + 1, seconds, yaw, physics,
                                      controller, phase != 3);
      Require(bool(output), "wire typed oriented tick");
      const auto &f = output->playback;
      const auto world = w.WorldMatrix(entity);
      Require(bool(world), "actual graph World matrix");
      std::cout << std::setprecision(17) << "{\"id\":" << id << ",\"phase\":" << phase
                << ",\"tick\":" << *m.LastTick() << ",\"state\":" << output->state
                << ",\"state_seconds\":" << m.StateSeconds()
                << ",\"transition\":" << output->transition.value_or(0) << ",\"clip\":" << f.clip
                << ",\"clock\":" << f.clip_seconds << ",\"position\":[" << actor.position.x << ','
                << actor.position.y << ',' << actor.position.z << "],\"orientation\":";
      Quad(q);
      std::cout << ",\"root_delta\":";
      Quad(f.root_rotation);
      std::cout << ",\"root_motion\":[" << f.world_root_motion.x << ',' << f.world_root_motion.y
                << ',' << f.world_root_motion.z << "],\"root_joint\":";
      Quad(f.pose.joints[0].rotation);
      std::cout << ",\"root_palette\":";
      Matrix(f.pose.skinning_matrices[0]);
      std::cout << ",\"child_palette\":";
      Matrix(f.pose.skinning_matrices[1]);
      std::cout << ",\"world_matrix\":";
      Matrix(*world);
      const auto child_world = w.WorldMatrix(destination.child);
      Require(bool(child_world), "actual descendant affine matrix");
      std::cout << ",\"child_world\":";
      Matrix(*child_world);
      std::cout << ",\"child_local\":";
      Pose(w.FindEntity(destination.child)->transform);
      const auto *sentinel = w.FindEntity(destination.sentinel);
      std::cout << ",\"sentinel\":";
      Pose(sentinel->transform);
      std::cout << ",\"sentinel_components\":[" << sentinel->mesh_renderer << ','
                << sentinel->mesh_data.mesh << ',' << sentinel->mesh_data.material.shader
                << "],\"scene_active\":"
                << (w.FindScene(destination.scene)->state == SceneState::Active);
      std::cout << ",\"hold\":" << f.streaming_pending << ",\"completed\":" << f.completed
                << ",\"pending\":[" << *m.TriggerPending(11) << ',' << *m.TriggerPending(12) << ','
                << *m.TriggerPending(13) << "],\"events\":[";
      for (unsigned e = 0; e < f.events.size(); ++e) {
        if (e)
          std::cout << ',';
        const auto &v = f.events[e];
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
    count_allocations = false;
    std::cerr << e.what() << '\n';
    return 1;
  }
}
