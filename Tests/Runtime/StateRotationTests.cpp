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
void Model() {
  const auto clips = Clips();
  const auto program = Program();
  const auto layer = Layer();
  const std::array layers{AuthoredLayerCommand{9, 0, .5}};
  PhysicsWorld physics;
  Ground(physics);
  CharacterController controller;
  for (unsigned n = 0; n < 2048; ++n) {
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
      const auto f = m.TickOriented(actor, q, phase + 1, seconds[phase], yaw, physics, controller,
                                    phase != 3, {}, layers);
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
        clone_actor = actor;
        clone_q = q;
      }
      if (phase == 6) {
        const auto copy = clone->TickOriented(clone_actor, clone_q, phase + 1, seconds[phase], yaw,
                                              physics, controller, true, {}, layers);
        Require(copy && SameFrame(*f, *copy) && SameActor(actor, clone_actor) &&
                    Exact(q, clone_q) && m.TriggerPending(13) == false,
                "independent graph clone interruption/trigger replay");
      }
      if (phase == 7)
        Require(f->playback.completed, "nonloop completion reaches graph next boundary");
      Require(f->playback.layers.size() == 1, "graph forwards authored additive clocks");
    }
    World world;
    const auto scene = world.LoadScene("Oriented typed graph");
    const auto entity = world.CreateEntity(scene).id;
    Transform value;
    value.sx = 2;
    value.sy = 3;
    value.sz = -4;
    Require(world.SetTransforms(std::array{TransformWrite{entity, value}}),
            "graph world scale seed");
    Publish(world, entity, actor, q);
    m.Reset();
    Require(m.LastTick() == 10 && m.CurrentState() == 10 && m.TriggerPending(11) == false &&
                !m.TickOriented(actor, q, 10, 0, yaw, physics, controller) &&
                !m.TickOriented(actor, q, 11, .125, yaw, physics, controller),
            "reset preserves tick fence and bootstrap");
    Require(bool(m.TickOriented(actor, q, 11, 0, yaw, physics, controller)),
            "fresh graph zero bootstrap");
  }
  auto self = program;
  self.transitions = {Edge(130, 0, 10, 11)};
  self.transitions[0].scope = CharacterAnimationTransitionScope::AnyState;
  self.transitions[0].allow_any_state_reentry = true;
  AuthoredCharacterStateMachine reentry;
  Require(Bind(reentry, clips, self), "AnyState reentry program");
  Arm(reentry);
  CharacterState a;
  math::Quaternion q;
  Require(bool(reentry.TickOriented(a, q, 1, 0, 0, physics, controller)),
          "AnyState bootstrap never evaluates edges");
  auto f = reentry.TickOriented(a, q, 2, .125, 0, physics, controller);
  Require(f && f->transition == 130 && reentry.TriggerPending(11) == false,
          "explicit AnyState self restart");
  RotationNear(q, *Track(clips[0]).Delta(0, .125, true));
  const auto before = q;
  Require(reentry.FireTrigger(11), "refire self trigger");
  f = reentry.TickOriented(a, q, 3, 0, 0, physics, controller);
  Require(f && f->transition == 130 && Exact(q, before) && Exact(f->playback.root_rotation, {}),
          "zero self edge never replays orientation");
  auto fixed = program;
  fixed.transitions.clear();
  AuthoredCharacterStateMachine wall_owner;
  Require(Bind(wall_owner, clips, fixed), "fixed graph for wall");
  PhysicsWorld wall;
  Ground(wall);
  Require(wall.AddBody({2, {.8, 0, -10}, {1, 3, 10}, false, false, {}}), "real graph wall");
  CharacterState blocked;
  math::Quaternion rotation;
  Require(bool(wall_owner.TickOriented(blocked, rotation, 1, 0, 0, wall, controller)),
          "wall graph bootstrap");
  auto collision = wall_owner.TickOriented(blocked, rotation, 2, 1, 0, wall, controller);
  Require(collision && collision->playback.movement.actual_motion.x <
                           collision->playback.movement.requested_motion.x,
          "graph keeps real translation collision authority");
  RotationNear(rotation, *Track(clips[0]).Delta(0, 1, true));
  std::cout << "STATE_ROTATION_MODEL replay2048=1 explicit_player=1 typed_int64=1 priority=1 "
               "minimum_residency=1 normalized_exit=1 marker_entry=1 trigger_commit=1 "
               "losing_trigger=1 any_reentry=1 zero_transition=1 completion=1 interruption=1 "
               "owning=1 hold=1 no_catchup=1 additive=1 actual_motor=1 collision=1 root_stripped=1 "
               "world_publication=1 scale_preserved=1 reset_fence=1\n";
}
void Limits() {
  const auto clips = Clips();
  const auto program = Program();
  const auto layer = Layer();
  const std::array layers{AuthoredLayerCommand{9, 0, .5}};
  PhysicsWorld physics;
  Ground(physics);
  CharacterController controller;
  AuthoredCharacterStateMachine m;
  Require(Bind(m, clips, program, 1, {}, std::span(&layer, 1)), "transaction limits graph");
  Arm(m);
  CharacterState actor;
  math::Quaternion q;
  Require(bool(m.TickOriented(actor, q, 1, 0, 0, physics, controller, true, {}, layers)) &&
              bool(m.TickOriented(actor, q, 2, .75, 0, physics, controller, true, {}, layers)) &&
              bool(m.TickOriented(actor, q, 3, .5, 0, physics, controller, true, {}, layers)),
          "eligible marker transition baseline");
  auto expected_owner = m.Clone();
  auto expected_actor = actor;
  auto expected_q = q;
  const auto expected = expected_owner->TickOriented(expected_actor, expected_q, 4, .125, 0,
                                                     physics, controller, true, {}, layers);
  Require(expected && expected->transition == 100, "pristine full transition reference");
  for (auto invalid : {math::Quaternion{0, 0, 0, 0}, math::Quaternion{0, 0, 0, 2},
                       math::Quaternion{NAN, 0, 0, 1}}) {
    allocation_failure_after = 0;
    const auto f =
        m.TickOriented(actor, invalid, 4, .125, 0, physics, controller, true, {}, layers);
    allocation_failure_after = -1;
    Require(!f && m.CurrentState() == 10 && m.StateSeconds() == 1.25 && m.LastTick() == 3 &&
                m.TriggerPending(11) == true && m.TriggerPending(12) == true,
            "unit preflight does not allocate or consume edge");
  }
  bool done = false;
  unsigned failures = 0;
  for (long allowed = 0; allowed < 384 && !done; ++allowed) {
    auto trial = m.Clone();
    auto state = actor;
    auto orientation = q;
    allocation_failure_after = allowed;
    try {
      const auto f = trial->TickOriented(state, orientation, 4, .125, 0, physics, controller, true,
                                         {}, layers);
      allocation_failure_after = -1;
      Require(f && SameFrame(*f, *expected) && SameActor(state, expected_actor) &&
                  Exact(orientation, expected_q) && trial->TriggerPending(11) == false &&
                  trial->TriggerPending(12) == true,
              "graph allocation success equals pristine");
      done = true;
    } catch (const std::bad_alloc &) {
      allocation_failure_after = -1;
      ++failures;
      Require(trial->CurrentState() == 10 && trial->StateSeconds() == 1.25 &&
                  trial->LastTick() == 3 && trial->GetInteger(14) == ExactInteger &&
                  trial->TriggerPending(11) == true && trial->TriggerPending(12) == true &&
                  SameActor(state, actor) && Exact(orientation, q),
              "complete graph and quaternion allocation rollback");
      const auto f = trial->TickOriented(state, orientation, 4, .125, 0, physics, controller, true,
                                         {}, layers);
      Require(f && SameFrame(*f, *expected) && SameActor(state, expected_actor) &&
                  Exact(orientation, expected_q) && trial->TriggerPending(11) == false &&
                  trial->TriggerPending(12) == true,
              "same tick retains history/marker/layer/trigger decisions");
    }
  }
  Require(done && failures >= 16, "complete graph plus player transition allocation sweep");
  auto quota_program = program;
  quota_program.states[0].start_seconds = 0;
  quota_program.transitions = {Edge(140, 10, 30, 11)};
  quota_program.transitions[0].blend_seconds = 0;
  AuthoredCharacterStateMachine quota;
  Require(Bind(quota, clips, quota_program, 1, {1, 1}), "quota graph binding");
  CharacterState s;
  math::Quaternion r;
  Require(bool(quota.TickOriented(s, r, 1, 0, 0, physics, controller)) && quota.FireTrigger(11),
          "quota graph bootstrap and trigger");
  const auto before_actor = s;
  Require(!quota.TickOriented(s, r, 2, .5, 0, physics, controller) && quota.CurrentState() == 10 &&
              quota.StateSeconds() == 0 && quota.LastTick() == 1 &&
              quota.TriggerPending(11) == true && SameActor(s, before_actor) && Exact(r, {}),
          "late player quota refusal rolls back entire graph");
  auto retry = quota.TickOriented(s, r, 2, .125, 0, physics, controller);
  Require(retry && retry->state == 30 && retry->transition == 140 &&
              quota.TriggerPending(11) == false && retry->playback.events.size() == 1,
          "quota same tick commits selected trigger once");
  auto bad_actor = actor;
  bad_actor.position.x = std::numeric_limits<double>::max();
  auto trial = m.Clone();
  auto orientation = q;
  Require(!trial->TickOriented(bad_actor, orientation, 4, 1, 0, physics, controller, true,
                               {std::numeric_limits<double>::max(), 0, 0}, layers) &&
              trial->CurrentState() == 10 && trial->StateSeconds() == 1.25 &&
              trial->LastTick() == 3 && trial->TriggerPending(11) == true && Exact(orientation, q),
          "late motor refusal never publishes graph or orientation");
  auto none = clips;
  for (auto &c : none) {
    c.root_rotation.reset();
    c.rotation_source = AuthoredRootRotationSource::None;
  }
  auto fixed = program;
  fixed.transitions.clear();
  AuthoredCharacterStateMachine styles;
  Require(Bind(styles, none, fixed), "default no-rotation graph");
  CharacterState t;
  math::Quaternion world;
  Require(bool(styles.Tick(t, 1, 0, 0, physics, controller)) &&
              !styles.TickOriented(t, world, 2, 0, 0, physics, controller) &&
              styles.LastTick() == 1,
          "legacy to oriented style refusal");
  styles.Reset();
  Require(!styles.TickOriented(t, world, 1, 0, 0, physics, controller) &&
              bool(styles.TickOriented(t, world, 2, 0, 0, physics, controller)) &&
              !styles.Tick(t, 3, 0, 0, physics, controller),
          "reset opens style epoch but retains fence");
  Require(Bind(styles, none, fixed, 2) && styles.LastTick() == 2 &&
              bool(styles.Tick(t, 3, 0, 0, physics, controller)),
          "rebind changes style only with new bootstrap");
  AuthoredCharacterStateMachine unbound;
  allocation_failure_after = 0;
  const auto no = unbound.TickOriented(t, world, 1, 0, 0, physics, controller);
  allocation_failure_after = -1;
  Require(!no && !unbound.LastTick(), "unbound noalloc guard");
  auto moved = std::move(styles);
  Require(styles.Generation() == 0 && !styles.LastTick() && moved.Generation() == 2,
          "owning graph move");
  std::cout << "STATE_ROTATION_LIMITS unit_preflight=1 unbound=1 full_allocation=1 whole_graph=1 "
               "typed_inputs=1 trigger_rollback=1 same_tick_retry=1 marker_history=1 event_quota=1 "
               "motor_overflow=1 explicit_style=1 reset_fence=1 rebind_fence=1 owning_move=1\n";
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
    World w;
    const auto scene = w.LoadScene("Oriented state producer");
    const auto entity = w.CreateEntity(scene).id;
    Transform t;
    t.sx = 2;
    t.sy = 3;
    t.sz = -4;
    Require(w.SetTransforms(std::array{TransformWrite{entity, t}}), "wire graph scale seed");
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
      const auto output =
          m.TickOriented(actor, q, phase + 1, seconds, yaw, physics, controller, phase != 3);
      Require(bool(output), "wire typed oriented tick");
      const auto &f = output->playback;
      Publish(w, entity, actor, q);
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
    std::cerr << e.what() << '\n';
    return 1;
  }
}
