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

AnimationPoseStorage Poses(unsigned axis = 1, unsigned frames = 17) {
  std::vector<JointPose> poses(std::size_t(frames) * 3);
  for (unsigned frame = 0; frame < frames; ++frame) {
    const double t = double(frame) / std::max(1U, frames - 1);
    auto &root = poses[frame * 3], &child = poses[frame * 3 + 1], &tip = poses[frame * 3 + 2];
    root.translation = {float(10 + t), 0, 0};
    root.rotation = Product(Axis(axis, .8 * t + .2),
                            Axis((axis + 1) % 3, .15 * std::sin(3.141592653589793 * t)));
    child.translation = {0, float(1 + .2 * t), 0};
    child.rotation = Axis(0, .25 * t);
    child.scale = {float(1 + .1 * t), 1, 1};
    tip.translation = {float(.4 + .1 * t), .25F, -.2F};
    tip.rotation = Axis(2, .3 * t);
    tip.scale = {1, float(1 + .05 * t), 1};
  }
  AnimationPoseStorage result;
  Require(result.Build(3, poses), "real compressed three-joint root/child/tip hierarchy");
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
    Require(c.root_translation.BuildFromPoseStorage(duration, c.poses), "actual compressed root");
    ClipEventTrack events;
    const std::array keys{
        ClipEventKey{0, id * 10, 100 + id}, ClipEventKey{duration * .25, id * 10 + 1, 200 + id},
        ClipEventKey{c.looping ? duration * .75 : duration, id * 10 + 2, 300 + id}};
    Require(events.Build(duration, c.looping, keys), "selected authored events");
    c.events = std::move(events);
    clips.push_back(std::move(c));
  }
  return clips;
}
struct Fixture final {
  std::array<std::int32_t, 3> parents{-1, 0, 1};
  std::array<math::Matrix4, 3> inverse{};
  std::vector<MotionMatchingClip> clips{Clips()};
  MotionFeatureBaker features;
  std::vector<JointPose> seed;
  MotionMatchingConfig config;
  explicit Fixture(bool neutral = true) {
    inverse[1](1, 3) = -1;
    inverse[2](0, 3) = -.4F;
    inverse[2](1, 3) = -1.25F;
    inverse[2](2, 3) = .2F;
    MotionFeatureBaker baked;
    MotionFeatureLayout layout{{0, 1, 2}, {.25F}, .125F};
    layout.strip_root_rotation = neutral;
    const std::array<std::uint64_t, 3> tags{1, 2, 4};
    Require(baked.Build(parents, clips, layout, {19, std::vector<float>(21, 1)}, tags),
            "real feature bake in explicit root basis");
    const auto packet = baked.Encode();
    Require(packet && features.Load(*packet) && features.IsLoaded() &&
                features.JointEvaluations() == 0 &&
                features.Layout()->strip_root_rotation == neutral,
            "actual loaded mode-preserving packet, no rebake work");
    seed = *clips[0].poses.Sample(0);
    config.extract_root_rotation = neutral;
    config.search_interval_seconds = 0;
    config.minimum_hold_seconds = 60;
    config.minimum_cost_improvement = .01;
    config.continuation_window_seconds = .2;
    config.transition_seconds = .2;
  }
  bool Bind(MotionMatchingObservedCharacterRuntime &owner, std::uint64_t generation = 1) const {
    return owner.Bind(generation, 77, parents, inverse, clips, features, seed, config);
  }
  bool Bind(MotionMatchingCharacterRuntime &owner, std::uint64_t generation = 1) const {
    return owner.BindBaked(generation, 77, parents, inverse, clips, features, config);
  }
};
std::array<FeaturePoint, 1> Trajectory(unsigned scenario, unsigned phase) {
  return {FeaturePoint{float(.15 + .25 * std::sin(scenario * .013 + phase * .2)), 0,
                       float(.05 * std::cos(scenario * .017 + phase * .3))}};
}
unsigned Selected(unsigned phase) { return phase <= 2 || phase == 10 ? 1 : phase <= 5 ? 2 : 3; }
double Seconds(unsigned phase, double first = .5) {
  return phase == 1                                              ? first
         : phase == 2                                            ? 1.25 - first
         : phase == 3                                            ? .125
         : phase == 4 || phase == 7 || phase == 9 || phase == 10 ? .25
         : phase == 5 || phase == 8                              ? .5
                                                                 : 0;
}
MotionMatchingTrajectoryQuery Query(std::span<const FeaturePoint> trajectory, unsigned clip) {
  return {trajectory, std::uint64_t(1) << (clip - 1), 0};
}
std::optional<MotionMatchingObservedCharacterFrame>
Tick(MotionMatchingObservedCharacterRuntime &owner, Destination *world, CharacterState &actor,
     math::Quaternion &q, MotionMatchingTrajectoryQuery query, std::uint64_t tick, double seconds,
     const PhysicsWorld &physics, bool ready = true, double yaw = .4,
     SimulationVector external = {}) {
  CharacterController controller;
  if (world)
    return owner.TickWorld(world->world, world->root, actor, q, query, tick, seconds, yaw, physics,
                           controller, ready, external);
  return owner.TickOriented(actor, q, query, tick, seconds, yaw, physics, controller, ready,
                            external);
}
bool SameObserved(const MotionMatchingObservedCharacterFrame &a,
                  const MotionMatchingObservedCharacterFrame &b) {
  if (!Same(a.character.animation, b.character.animation) || a.character.tick != b.character.tick ||
      a.character.streaming_pending != b.character.streaming_pending ||
      a.character.world_root_motion != b.character.world_root_motion ||
      a.character.movement.actual_motion != b.character.movement.actual_motion ||
      bool(a.observation) != bool(b.observation))
    return false;
  return !a.observation || (a.observation->generation == b.observation->generation &&
                            a.observation->tick == b.observation->tick &&
                            a.observation->schema_version == b.observation->schema_version &&
                            a.observation->features == b.observation->features);
}
void Stripped(const MotionMatchingObservedCharacterFrame &frame) {
  const auto &pose = frame.character.animation.pose;
  Require(pose.joints.size() == 3 && pose.skinning_matrices.size() == 3 &&
              Exact(pose.joints[0].rotation, {}) && pose.root_motion.x == 0 &&
              pose.root_motion.y == 0 && pose.root_motion.z == 0 &&
              pose.skinning_matrices[0] == math::Matrix4{}.values,
          "one root authority, neutral root before complete CPU hierarchy palettes");
}
std::uint32_t Word(std::span<const std::uint8_t> bytes, std::size_t at) {
  std::uint32_t value = 0;
  for (unsigned i = 0; i < 4; ++i)
    value |= std::uint32_t(bytes[at + i]) << (i * 8);
  return value;
}
void Word(std::span<std::uint8_t> bytes, std::size_t at, std::uint32_t value) {
  for (unsigned i = 0; i < 4; ++i)
    bytes[at + i] = std::uint8_t(value >> (i * 8));
}
void Crc(std::vector<std::uint8_t> &bytes) {
  Word(bytes, 16, 0);
  std::uint32_t crc = 0xffffffffU;
  for (const auto byte : bytes) {
    crc ^= byte;
    for (unsigned bit = 0; bit < 8; ++bit)
      crc = (crc >> 1) ^ (0xedb88320U & (0U - (crc & 1U)));
  }
  Word(bytes, 16, ~crc);
}
void PacketAndOwnership() {
  Fixture neutral, legacy(false);
  const auto modern = neutral.features.Encode(), original = legacy.features.Encode();
  Require(modern && original && Word(*modern, 4) == 2 && Word(*modern, 20) == 1 &&
              Word(*original, 4) == 1 && Word(*original, 20) == 0 &&
              neutral.features.Samples().size() == 49 && legacy.features.Samples().size() == 49,
          "explicit version2 flags1 and exact legacy version1 flags0 variants");
  MotionFeatureBaker loaded;
  Require(loaded.Load(*modern) && loaded.Layout()->strip_root_rotation &&
              loaded.Encode() == modern && loaded.MatchesSources(neutral.parents, neutral.clips),
          "canonical source-matched neutral packet roundtrip");
  const auto old_fingerprint = loaded.Fingerprint();
  for (unsigned bad = 0; bad < 8; ++bad) {
    auto bytes = *modern;
    if (bad == 0)
      Word(bytes, 4, 3);
    if (bad == 1)
      Word(bytes, 20, 0);
    if (bad == 2)
      Word(bytes, 20, 3);
    if (bad == 3)
      Word(bytes, 4, 1);
    if (bad == 4) {
      bytes = *original;
      Word(bytes, 20, 1);
    }
    if (bad == 5) {
      bytes = *original;
      Word(bytes, 4, 2);
    }
    if (bad == 6)
      bytes.pop_back();
    if (bad == 7)
      Word(bytes, 24, 0);
    Crc(bytes);
    Require(!loaded.Load(bytes) && loaded.Fingerprint() == old_fingerprint &&
                loaded.Layout()->strip_root_rotation && loaded.Encode() == modern,
            "unknown mode/version/flags/size/rig preserve complete loaded packet");
  }
  auto corrupt = *modern;
  corrupt.back() ^= 1;
  Require(!loaded.Load(corrupt) && loaded.Encode() == modern, "whole-packet CRC still required");
  auto changed = neutral.clips;
  changed[0].poses = Poses(0);
  Require(!loaded.MatchesSources(neutral.parents, changed),
          "root bytes remain part of source stamp");
  MotionFeatureObserver observer;
  Require(observer.Bind(1, neutral.parents, neutral.clips, neutral.features), "neutral observer");
  const auto desired = Trajectory(0, 0);
  const auto first = observer.Observe(neutral.seed, desired, 1, 0);
  auto turned = neutral.seed;
  turned[0].rotation = Product(Axis(0, 1.3), Axis(2, -.6));
  const auto second = observer.Observe(turned, desired, 2, 0);
  Require(first && second && first->features == second->features,
          "feature points neutralize only valid root rotation, including deep scaled hierarchy");
  const auto retained = *second;
  observer.ResetHistory();
  Require(retained.features == first->features && !observer.HasObservation() &&
              observer.LastTick() == 2,
          "owning feature packet retains its values beyond reset");
  MotionMatchingObservedCharacterRuntime survivor;
  {
    Fixture temporary;
    Require(temporary.Bind(survivor), "owned layout/table/rig/root/seed before source teardown");
  }
  auto world = Target();
  CharacterState actor;
  auto q = Axis(1, .4);
  PhysicsWorld physics;
  const auto output = Tick(survivor, &world, actor, q, Query(desired, 1), 1, 0, physics);
  Require(bool(output), "aggregate outlives authoring clips/baker/seed buffers");
  Stripped(*output);
  CharacterController controller;
  MotionMatchingObservedCharacterRuntime old;
  Require(legacy.Bind(old), "default legacy observed owner still admitted");
  const auto old_frame = old.Tick(actor, Query(desired, 1), 1, 0, .4, physics, controller);
  Require(old_frame && !Exact(old_frame->character.animation.pose.joints[0].rotation, {}),
          "legacy entry retains authored visual root rotation and original feature space");
}
void Model() {
  Fixture fixture;
  PhysicsWorld physics;
  CharacterController controller;
  for (unsigned scenario = 0; scenario < 2048; ++scenario) {
    MotionMatchingObservedCharacterRuntime owner;
    MotionMatchingCharacterRuntime raw;
    MotionFeatureObserver observer;
    Require(fixture.Bind(owner) && fixture.Bind(raw) &&
                observer.Bind(1, fixture.parents, fixture.clips, fixture.features),
            "independent explicit observer + oriented character control");
    auto destination = Target(), expected = Target();
    CharacterState actor, reference;
    auto q = Product(Axis(scenario % 3, .3), Axis((scenario + 1) % 3, -.2)), reference_q = q;
    auto visible = fixture.seed;
    double interval = 0;
    MotionMatchingObservedCharacterFrame retained;
    const double yaw = .1 * (int(scenario % 13) - 6);
    for (unsigned phase = 0; phase < 11; ++phase) {
      const bool ready = phase != 5;
      const auto desired = Trajectory(scenario, phase);
      auto query = Query(desired, Selected(phase));
      if (!ready)
        query = {{}, 1, 1};
      const auto before = q;
      const auto result = Tick(owner, &destination, actor, q, query, phase + 1, Seconds(phase),
                               physics, ready, yaw, {0, 0, .2});
      Require(bool(result), "actual observed/oriented/World aggregate tick");
      std::optional<MotionFeatureObservation> captured;
      PoseQuery features{0, {}};
      if (ready) {
        captured = observer.Observe(visible, desired, phase + 1, interval);
        Require(bool(captured), "explicit measured previous visible pose interval");
        features = captured->Query(query.required_tags, query.forbidden_tags);
      }
      const auto frame =
          raw.TickOriented(reference, reference_q, features, phase + 1, Seconds(phase), yaw,
                           physics, controller, ready, {0, 0, .2});
      Require(bool(frame), "explicit raw actual character tick");
      const MotionMatchingObservedCharacterFrame golden{*frame, captured};
      Require(SameObserved(*result, golden) && SameActor(actor, reference) && Exact(q, reference_q),
              "composition equals explicit observation/query/pose/motor control");
      Publish(expected.world, expected.root, reference, reference_q);
      Require(SameWorld(destination, expected) && destination.world.SaveScene(destination.scene) ==
                                                      expected.world.SaveScene(expected.scene),
              "full scene and root/child affine equal explicit publication");
      RotationNear(q, reference_q);
      Stripped(*result);
      if (ready) {
        visible = frame->animation.pose.joints;
        interval = Seconds(phase);
        Require(owner.ObservationTick() == phase + 1 && result->observation->features.size() == 21,
                "owned measured feature packet and accepted observation fence");
      } else {
        Require(!result->observation && owner.ObservationTick() == 5 &&
                    result->character.animation.events.empty(),
                "hold freezes observer and query interval");
      }
      if (!ready || Seconds(phase) == 0 || phase == 9)
        Require(Exact(q, before) && Exact(result->character.animation.root_rotation, {}),
                "zero/hold/repeated endpoint keep exact host bits");
      retained = *result;
      if (phase == 4) {
        auto clone = owner.Clone(), pristine = owner.Clone();
        auto a = actor, b = actor;
        auto qa = q, qb = q;
        auto wa = destination, wb = destination;
        const auto x = Tick(*clone, &wa, a, qa, query, 6, .125, physics);
        const auto y = Tick(*pristine, &wb, b, qb, query, 6, .125, physics);
        Require(x && y && SameObserved(*x, *y) && SameActor(a, b) && Exact(qa, qb) &&
                    SameWorld(wa, wb) && owner.LastTick() == 5 && owner.ObservationTick() == 5,
                "independent cloned observer/character/visible/history/World snapshots");
      }
    }
    Require(owner.Reset(fixture.seed) && owner.LastTick() == 11 && owner.ObservationTick() == 11 &&
                !owner.HasObservation(),
            "reset retains both fences and replaces explicit seed");
    const auto desired = Trajectory(scenario, 0);
    const auto query = Query(desired, 1);
    Require(!Tick(owner, &destination, actor, q, query, 12, .1, physics) &&
                Tick(owner, &destination, actor, q, query, 12, 0, physics) &&
                !Tick(owner, &destination, actor, q, query, 12, 0, physics),
            "reset zero bootstrap and duplicate identity");
    Require(fixture.Bind(owner, 2) && !Tick(owner, &destination, actor, q, query, 12, 0, physics) &&
                Tick(owner, &destination, actor, q, query, 13, 0, physics) &&
                retained.character.animation.pose.joints.size() == 3,
            "newer bind preserves owner fence and owning retained result");
  }
  PacketAndOwnership();
  std::cout
      << "ORIENTED_OBSERVATION_MODEL replay2048=1 actual_observer=1 raw_character=1 "
         "loaded_v2=1 neutral_features=1 previous_visible=1 interval=1 forced_switch=1 "
         "interruption=1 root_stripped=1 full_palette=1 actual_motor=1 explicit_yaw=1 "
         "external_velocity=1 world_transaction=1 scale_preserved=1 child_affine=1 sentinel=1 "
         "hold_query=1 zero=1 endpoint_once=1 no_catchup=1 clone=1 owning=1 "
         "reset_fences=1 rebind_fence=1 packet_modes=1 legacy=1 source_stamp=1 teardown=1\n";
}

std::size_t Sweep(const MotionMatchingObservedCharacterRuntime &owner,
                  const Destination &destination, const CharacterState &actor, math::Quaternion q,
                  MotionMatchingTrajectoryQuery query, double seconds, bool ready,
                  const PhysicsWorld &physics) {
  const auto snapshot = destination.world.SaveScene(destination.scene);
  auto pristine = owner.Clone();
  auto expected_actor = actor;
  auto expected_q = q;
  auto expected_world = destination;
  allocations_seen = 0;
  count_allocations = true;
  const auto golden =
      Tick(*pristine, nullptr, expected_actor, expected_q, query, 3, seconds, physics, ready);
  count_allocations = false;
  const auto core_allocations = allocations_seen;
  Require(golden && core_allocations > 0, "count actual two-level aggregate preparation");
  Publish(expected_world.world, expected_world.root, expected_actor, expected_q);
  bool done = false;
  unsigned failures = 0, late_failures = 0;
  for (long allowance = 0; allowance < 512 && !done; ++allowance) {
    auto trial = owner.Clone();
    auto target = destination;
    auto state = actor;
    auto rotation = q;
    allocation_failure_after = allowance;
    try {
      const auto result = Tick(*trial, &target, state, rotation, query, 3, seconds, physics, ready);
      allocation_failure_after = -1;
      Require(result && SameObserved(*result, *golden) && SameActor(state, expected_actor) &&
                  Exact(rotation, expected_q) && SameWorld(target, expected_world),
              "successful complete observer/character/World allocation sweep");
      done = true;
    } catch (const std::bad_alloc &) {
      allocation_failure_after = -1;
      ++failures;
      late_failures += std::size_t(allowance) >= core_allocations;
      Require(trial->Generation() == owner.Generation() && trial->LastTick() == owner.LastTick() &&
                  trial->ObservationTick() == owner.ObservationTick() && trial->HasObservation() &&
                  trial->CurrentClip() == owner.CurrentClip() &&
                  trial->CurrentTime() == owner.CurrentTime() && SameActor(state, actor) &&
                  Exact(rotation, q) && target.world.SaveScene(target.scene) == snapshot,
              "all faults preserve scene/observer baseline/character history/actor/q/both ticks");
      const auto retry = Tick(*trial, &target, state, rotation, query, 3, seconds, physics, ready);
      Require(retry && SameObserved(*retry, *golden) && SameActor(state, expected_actor) &&
                  Exact(rotation, expected_q) && SameWorld(target, expected_world),
              "same tick retries complete observation/features/history/World frame");
    }
  }
  Require(done && failures >= core_allocations + 3 && late_failures >= 3,
          "three late World faults after counted complete aggregate preparation on each path");
  return core_allocations;
}
void Limits() {
  Fixture fixture, legacy_fixture(false);
  PhysicsWorld physics;
  CharacterController controller;
  const auto desired = Trajectory(0, 0);
  const auto query = Query(desired, 1), incoming = Query(desired, 2);
  const MotionMatchingTrajectoryQuery invalid_query{{}, 1, 1};
  MotionMatchingObservedCharacterRuntime owner;
  auto destination = Target();
  CharacterState actor;
  auto q = Axis(1, .4);
  Require(fixture.Bind(owner) && Tick(owner, &destination, actor, q, query, 1, 0, physics) &&
              Tick(owner, &destination, actor, q, query, 2, .125, physics),
          "eligible fully observed World baseline");
  const auto old_time = owner.CurrentTime();
  const auto snapshot = destination.world.SaveScene(destination.scene);
  for (unsigned kind = 0; kind < 5; ++kind) {
    auto invalid = destination;
    auto state = actor;
    auto rotation = q;
    Id id = kind == 0   ? 0
            : kind == 1 ? std::numeric_limits<Id>::max()
            : kind == 2 ? invalid.child
                        : invalid.root;
    if (kind == 3)
      rotation = {0, 0, 0, 2};
    if (kind == 4) {
      const auto scene = invalid.world.LoadScene("invalid raw transform");
      auto &entity = invalid.world.CreateEntity(scene);
      entity.transform.sx = 0;
      id = entity.id;
    }
    const auto before = rotation;
    allocation_failure_after = 0;
    const auto no = owner.TickWorld(invalid.world, id, state, rotation, incoming, 3, .125, .4,
                                    physics, controller);
    allocation_failure_after = -1;
    Require(!no && owner.LastTick() == 2 && owner.ObservationTick() == 2 &&
                owner.CurrentTime() == old_time && SameActor(state, actor) &&
                Exact(rotation, before),
            "unit/destination guards before any aggregate allocation");
  }
  const auto core_allocations = Sweep(owner, destination, actor, q, incoming, .125, true, physics);
  static_cast<void>(Sweep(owner, destination, actor, q, invalid_query, .5, false, physics));
  auto pristine = owner.Clone();
  auto expected_actor = actor;
  auto expected_q = q;
  auto expected_world = destination;
  const auto golden =
      Tick(*pristine, nullptr, expected_actor, expected_q, incoming, 3, .125, physics);
  Require(bool(golden), "pristine lifecycle and motor control");
  Publish(expected_world.world, expected_world.root, expected_actor, expected_q);
  auto retired = destination;
  Require(retired.world.RequestUnload(retired.scene), "late unloading target");
  auto trial = owner.Clone();
  auto state = actor;
  auto rotation = q;
  const auto before_root = retired.world.FindEntity(retired.root)->transform;
  allocations_seen = 0;
  count_allocations = true;
  const auto no_world = Tick(*trial, &retired, state, rotation, incoming, 3, .125, physics);
  count_allocations = false;
  Require(!no_world && allocations_seen >= core_allocations + 3 && trial->LastTick() == 2 &&
              trial->ObservationTick() == 2 && trial->CurrentTime() == old_time &&
              SameActor(state, actor) && Exact(rotation, q) &&
              retired.world.FindEntity(retired.root)->transform == before_root,
          "late lifecycle refusal preserves prepared observer and actor state");
  auto replacement = destination;
  const auto recovered = Tick(*trial, &replacement, state, rotation, incoming, 3, .125, physics);
  Require(recovered && SameObserved(*recovered, *golden) && SameWorld(replacement, expected_world),
          "live destination retries same observation tick after lifecycle refusal");
  retired.world.EndFrame();
  allocation_failure_after = 0;
  const auto unloaded = Tick(owner, &retired, actor, q, incoming, 3, .125, physics);
  allocation_failure_after = -1;
  Require(!unloaded && owner.LastTick() == 2, "unloaded destination guard before allocation");
  Require(!Tick(owner, &destination, actor, q, invalid_query, 3, .125, physics) &&
              owner.LastTick() == 2 && owner.ObservationTick() == 2 &&
              destination.world.SaveScene(destination.scene) == snapshot,
          "invalid query never advances observer baseline or scene");
  MotionFeatureObserver observer;
  Require(observer.Bind(1, fixture.parents, fixture.clips, fixture.features) &&
              observer.Observe(fixture.seed, desired, 1, 0),
          "raw neutral observer baseline");
  for (unsigned bad = 0; bad < 3; ++bad) {
    auto invalid_pose = fixture.seed;
    if (bad == 0)
      invalid_pose[0].rotation = {0, 0, 0, 0};
    if (bad == 1)
      invalid_pose[0].rotation.x = std::numeric_limits<float>::quiet_NaN();
    if (bad == 2)
      invalid_pose.pop_back();
    allocation_failure_after = 0;
    const auto rejected = observer.Observe(invalid_pose, desired, 2, .125);
    allocation_failure_after = -1;
    Require(!rejected && observer.LastTick() == 1 && observer.HasObservation(),
            "invalid raw root/rig rejected before stripping or allocation");
  }
  allocation_failure_after = 0;
  auto mismatch = fixture.config;
  mismatch.extract_root_rotation = false;
  const bool wrong_neutral = owner.Bind(2, 77, fixture.parents, fixture.inverse, fixture.clips,
                                        fixture.features, fixture.seed, mismatch);
  const bool wrong_authored = owner.Bind(2, 77, fixture.parents, fixture.inverse, fixture.clips,
                                         legacy_fixture.features, fixture.seed, fixture.config);
  const auto wrong_style = owner.Tick(actor, query, 3, 0, .4, physics, controller);
  allocation_failure_after = -1;
  Require(!wrong_neutral && !wrong_authored && !wrong_style && owner.Generation() == 1 &&
              owner.LastTick() == 2 && owner.ObservationTick() == 2,
          "both mode mismatches and legacy entry refuse before allocation");
  auto overflow_owner = pristine->Clone();
  auto overflow_world = expected_world;
  auto overflow_actor = expected_actor;
  overflow_actor.position.x = std::numeric_limits<double>::max();
  const auto overflow_before = overflow_actor;
  auto overflow_q = expected_q;
  Require(!Tick(*overflow_owner, &overflow_world, overflow_actor, overflow_q, incoming, 4, 1,
                physics, true, 0, {std::numeric_limits<double>::max(), 0, 0}) &&
              overflow_owner->LastTick() == 3 && overflow_owner->ObservationTick() == 3 &&
              SameActor(overflow_actor, overflow_before) && Exact(overflow_q, expected_q) &&
              SameWorld(overflow_world, expected_world),
          "motor overflow preserves entire aggregate");
  Fixture quota;
  quota.config.maximum_events_per_update = 1;
  MotionMatchingObservedCharacterRuntime bounded;
  auto bounded_world = Target();
  CharacterState bounded_actor;
  math::Quaternion bounded_q;
  Require(quota.Bind(bounded) &&
              Tick(bounded, &bounded_world, bounded_actor, bounded_q, query, 1, 0, physics),
          "bounded observed bootstrap");
  const auto bounded_snapshot = bounded_world.world.SaveScene(bounded_world.scene);
  const auto bounded_clock = bounded.CurrentTime();
  Require(!Tick(bounded, &bounded_world, bounded_actor, bounded_q, query, 2, 1, physics) &&
              bounded.LastTick() == 1 && bounded.ObservationTick() == 1 &&
              bounded.CurrentTime() == bounded_clock && Exact(bounded_q, {}) &&
              bounded_world.world.SaveScene(bounded_world.scene) == bounded_snapshot,
          "event quota rolls back new observation and World together");
  Require(bool(Tick(bounded, &bounded_world, bounded_actor, bounded_q, query, 2, .0625, physics)),
          "quota retries same observation tick over smaller supplied interval");
  const auto modern = fixture.features.Encode(), original = legacy_fixture.features.Encode();
  bool decoded = false;
  unsigned decode_failures = 0;
  for (long allowance = 0; allowance < 512 && !decoded; ++allowance) {
    MotionFeatureBaker loaded;
    Require(original && modern && loaded.Load(*original), "legacy decode transaction baseline");
    allocation_failure_after = allowance;
    try {
      const bool accepted = loaded.Load(*modern);
      allocation_failure_after = -1;
      Require(accepted && loaded.Layout()->strip_root_rotation && loaded.Encode() == modern,
              "successful root-neutral packet allocation sweep");
      decoded = true;
    } catch (const std::bad_alloc &) {
      allocation_failure_after = -1;
      ++decode_failures;
      Require(!loaded.Layout()->strip_root_rotation && loaded.Encode() == original,
              "decode failure preserves prior mode/layout/table/source identities");
      Require(loaded.Load(*modern) && loaded.Encode() == modern,
              "complete root-neutral packet retry after allocation failure");
    }
  }
  Require(decoded && decode_failures >= 3, "actual version2 decode allocation failures");
  PacketAndOwnership();
  std::cout << "ORIENTED_OBSERVATION_LIMITS raw_root_guard=1 rig_guard=1 unit_preflight=1 "
               "mode_preflight=1 destination_preflight=1 ready_allocation=1 held_allocation=1 "
               "counted_core=1 late_world_allocation=1 whole_scene=1 whole_observer=1 "
               "whole_character=1 actor_q=1 both_fences=1 same_tick_retry=1 unloading=1 unloaded=1 "
               "query_guard=1 held_query=1 motor_overflow=1 event_quota=1 packet_version=1 "
               "packet_flags=1 packet_crc=1 packet_allocation=1 source_stamp=1 legacy=1\n";
}

void Quad(math::Quaternion q) {
  std::cout << '[' << q.x << ',' << q.y << ',' << q.z << ',' << q.w << ']';
}
template <class T> void Matrix(const T &values) {
  std::cout << '[';
  for (unsigned i = 0; i < 16; ++i) {
    if (i)
      std::cout << ',';
    std::cout << values[i];
  }
  std::cout << ']';
}
void Hex(std::span<const std::uint8_t> bytes) {
  std::cout << '"';
  for (auto byte : bytes)
    std::cout << std::hex << std::setw(2) << std::setfill('0') << unsigned(byte) << std::dec;
  std::cout << '"';
}
void TransformValue(const Transform &t) {
  std::cout << '[' << t.x << ',' << t.y << ',' << t.z << ',' << t.qx << ',' << t.qy << ',' << t.qz
            << ',' << t.qw << ',' << t.sx << ',' << t.sy << ',' << t.sz << ']';
}
void Wire() {
  Fixture fixture, legacy(false);
  fixture.config.transition_seconds = 0;
  std::cout << "{\"setup\":1,\"packet\":";
  Hex(*fixture.features.Encode());
  std::cout << ",\"legacy\":";
  Hex(*legacy.features.Encode());
  std::cout << ",\"raw\":[";
  for (unsigned c = 0; c < 3; ++c) {
    if (c)
      std::cout << ',';
    Hex(fixture.clips[c].poses.Bytes());
  }
  std::cout << "]}\n";
  unsigned id{};
  math::Quaternion initial;
  double first{}, yaw{};
  PhysicsWorld physics;
  CharacterController controller;
  while (std::cin >> id >> initial.x >> initial.y >> initial.z >> initial.w >> first >> yaw) {
    MotionMatchingObservedCharacterRuntime owner;
    Require(fixture.Bind(owner), "wire actual observed/oriented aggregate");
    auto destination = Target();
    auto &world = destination.world;
    CharacterState actor;
    auto q = initial;
    for (unsigned phase = 0; phase < 11; ++phase) {
      const bool ready = phase != 5;
      const auto desired = Trajectory(id, phase);
      auto query = Query(desired, Selected(phase));
      if (!ready)
        query = {{}, 1, 1};
      const auto output =
          owner.TickWorld(world, destination.root, actor, q, query, phase + 1,
                          Seconds(phase, first), yaw, physics, controller, ready, {0, 0, .2});
      Require(bool(output), "wire actual observed TickWorld only, no explicit host publication");
      const auto &a = output->character.animation;
      std::cout << std::setprecision(17) << "{\"id\":" << id << ",\"phase\":" << phase
                << ",\"tick\":" << *owner.LastTick()
                << ",\"observation_tick\":" << owner.ObservationTick().value_or(0)
                << ",\"animation_tick\":" << a.tick << ",\"clip\":" << a.clip
                << ",\"clock\":" << a.clip_time << ",\"feature_time\":" << a.feature_sample_time
                << ",\"cost\":" << a.squared_distance
                << ",\"fingerprint\":" << a.database_fingerprint << ",\"searched\":" << a.searched
                << ",\"switched\":" << a.switched
                << ",\"hold\":" << output->character.streaming_pending << ",\"position\":["
                << actor.position.x << ',' << actor.position.y << ',' << actor.position.z
                << "],\"orientation\":";
      Quad(q);
      std::cout << ",\"root_delta\":";
      Quad(a.root_rotation);
      std::cout << ",\"root_joint\":";
      Quad(a.pose.joints[0].rotation);
      std::cout << ",\"clip_delta\":[" << a.clip_displacement.x << ',' << a.clip_displacement.y
                << ',' << a.clip_displacement.z << "],\"observation\":";
      if (!output->observation)
        std::cout << "null";
      else {
        std::cout << '[';
        for (unsigned i = 0; i < output->observation->features.size(); ++i) {
          if (i)
            std::cout << ',';
          std::cout << output->observation->features[i];
        }
        std::cout << ']';
      }
      std::cout << ",\"palettes\":[";
      for (unsigned j = 0; j < 3; ++j) {
        if (j)
          std::cout << ',';
        Matrix(a.pose.skinning_matrices[j]);
      }
      std::cout << "],\"world_matrix\":";
      Matrix(*world.WorldMatrix(destination.root));
      std::cout << ",\"child_world\":";
      Matrix(*world.WorldMatrix(destination.child));
      std::cout << ",\"child_local\":";
      TransformValue(world.FindEntity(destination.child)->transform);
      std::cout << ",\"sentinel\":";
      TransformValue(world.FindEntity(destination.sentinel)->transform);
      std::cout << ",\"hierarchy\":[" << (world.FindEntity(destination.root)->parent == 0) << ','
                << (world.FindEntity(destination.child)->parent == destination.root) << ','
                << (world.FindEntity(destination.sentinel)->parent == 0) << ']';
      std::cout << ",\"sentinel_components\":["
                << world.FindEntity(destination.sentinel)->mesh_renderer << ','
                << world.FindEntity(destination.sentinel)->mesh_data.mesh << ','
                << world.FindEntity(destination.sentinel)->mesh_data.material.shader << ']';
      std::cout << ",\"child_light\":" << world.FindEntity(destination.child)->light_data.intensity
                << ",\"scene_active\":"
                << (world.FindScene(destination.scene)->state == SceneState::Active);
      std::cout << ",\"events\":[";
      for (unsigned e = 0; e < a.events.size(); ++e) {
        if (e)
          std::cout << ',';
        const auto &v = a.events[e];
        std::cout << '[' << v.id << ',' << v.payload << ',' << v.clip_seconds << ','
                  << v.elapsed_seconds << ',' << v.cycle << ']';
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
