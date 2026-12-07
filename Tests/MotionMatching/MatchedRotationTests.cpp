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
void BakedAndLegacy() {
  Fixture f;
  MotionFeatureBaker baker;
  MotionFeatureLayout layout;
  layout.joints = {0, 1};
  layout.trajectory_seconds = {.25F};
  layout.derivative_seconds = .125F;
  const std::array<std::uint64_t, 3> tags{1, 2, 4};
  PoseSearchSchema schema{1, std::vector<float>(15, 1)};
  Require(baker.Build(f.parents, f.clips, layout, schema, tags), "real baked data");
  const auto bytes = baker.Encode();
  Require(bool(bytes), "NXMF1 packet");
  MotionFeatureBaker loaded;
  Require(loaded.Load(*bytes) && loaded.MatchesSources(f.parents, f.clips),
          "source-matched loaded NXMF1");
  auto changed_source = f.clips;
  changed_source[0].poses = Poses(0);
  Require(!loaded.MatchesSources(f.parents, changed_source),
          "existing source stamp detects changed compressed root rotation");
  MotionMatchingCharacterRuntime owner;
  Require(owner.BindBaked(1, 77, f.parents, f.inverse, f.clips, loaded, f.config),
          "oriented baked bind");
  std::vector<float> values = loaded.Samples().front().features;
  CharacterState actor;
  auto q = Axis(2, .4);
  PhysicsWorld physics;
  CharacterController controller;
  Require(bool(owner.TickOriented(actor, q, {1, values, 1}, 1, 0, 0, physics, controller)),
          "baked bootstrap");
  const auto output = owner.TickOriented(actor, q, {1, values, 1}, 2, .25, 0, physics, controller);
  Require(bool(output), "actual baked oriented tick");
  Stripped(output->animation);
  // Release authoring buffers, both bakers and the original owner before using a clone.
  auto survivor = owner.Clone();
  const auto retained = *output;
  loaded = {};
  baker = {};
  f.clips.clear();
  owner = {};
  const auto survived =
      survivor->TickOriented(actor, q, {1, values, 1}, 3, .125, 0, physics, controller);
  Require(survived && retained.animation.pose.joints.size() == 2,
          "clone and retained frame survive authoring/source owner teardown");
  Stripped(survived->animation);
  Fixture observed_fixture;
  MotionFeatureBaker observed_baker;
  Require(
      observed_baker.Build(observed_fixture.parents, observed_fixture.clips, layout, schema, tags),
      "observed admission source");
  MotionMatchingObservedCharacterRuntime observed;
  const auto seed = observed_fixture.clips[0].poses.Sample(0);
  allocation_failure_after = 0;
  Require(!observed.Bind(1, 77, observed_fixture.parents, observed_fixture.inverse,
                         observed_fixture.clips, observed_baker, *seed, f.config),
          "observed consumer refuses orientation mode before allocation");
  allocation_failure_after = -1;
  Fixture legacy;
  legacy.config.extract_root_rotation = false;
  MotionMatchingRuntime core;
  MotionMatchingCharacterRuntime character;
  Require(legacy.Bind(core) && legacy.Bind(character), "default legacy data");
  Require(!core.UpdateOriented(Query(1), 1, 0), "legacy style guard");
  const auto old = core.Update(Query(1), 1, 0);
  Require(old && Exact(old->root_rotation, {}) && !Exact(old->pose.joints[0].rotation, {}),
          "default legacy still animates visual root orientation");
  Require(!Tick(character, actor, q, 1, 1, 0, physics), "oriented entry requires explicit config");
  Require(bool(character.Tick(actor, Query(1), 1, 0, 0, physics, controller)),
          "legacy signature works");
}
void Model() {
  Fixture f;
  PhysicsWorld physics;
  CharacterController controller;
  for (unsigned scenario = 0; scenario < 2048; ++scenario) {
    MotionMatchingRuntime core;
    MotionMatchingCharacterRuntime character;
    Require(f.Bind(core) && f.Bind(character), "independent pure and actual motor owners");
    CharacterState actual, expected;
    auto q = Product(Axis(scenario % 3, .3), Axis((scenario + 1) % 3, -.2));
    auto reference_q = q;
    StandardCharacterMotor motor;
    const double yaw = (int(scenario % 9) - 4) * .25;
    MotionMatchingFrame last;
    for (unsigned step = 0; step < 11; ++step) {
      const unsigned clip = step <= 2 || step == 10 ? 1 : step <= 5 ? 2 : 3;
      const double seconds = step == 1                                           ? .5
                             : step == 2                                         ? .75
                             : step == 3                                         ? .125
                             : step == 4 || step == 7 || step == 9 || step == 10 ? .25
                             : step == 5 || step == 8                            ? .5
                                                                                 : 0;
      const bool ready = step != 5;
      const auto previous_q = q;
      const auto output = Tick(character, actual, q, clip, step + 1, seconds, physics, ready, yaw);
      Require(bool(output), "actual oriented matching step");
      if (ready) {
        const auto control = core.UpdateOriented(Query(clip), step + 1, seconds);
        Require(control && Same(output->animation, *control),
                "matching/search/events/history preserved");
        const auto d = control->root_rotation;
        if (seconds > 0 && !Exact(d, {}))
          reference_q = math::NormalizeSafe(Product(reference_q, d));
        const auto delta = control->clip_displacement;
        const SimulationVector world{std::cos(yaw) * delta.x + std::sin(yaw) * delta.z, delta.y,
                                     -std::sin(yaw) * delta.x + std::cos(yaw) * delta.z};
        if (seconds > 0)
          Require(bool(motor.TickRootMotion(expected, world, {}, seconds, physics, controller)),
                  "explicit motor reference");
        last = *control;
      } else {
        Require(output->animation.clip == last.clip &&
                    output->animation.clip_time == last.clip_time &&
                    output->animation.events.empty() && !output->animation.searched &&
                    !output->animation.switched && Exact(output->animation.root_rotation, {}),
                "hold no matching/events/root backlog");
        expected.velocity = {};
        static_cast<void>(controller.Move(expected, {}, physics, false));
        motor = {};
      }
      Require(SameActor(actual, expected), "single actual motor authority");
      RotationNear(q, reference_q);
      Stripped(output->animation);
      if (!ready || seconds == 0 || step == 9)
        Require(Exact(q, previous_q) && Exact(output->animation.root_rotation, {}),
                "zero/hold/end preserve host bits");
      if (step == 4) {
        auto clone = character.Clone();
        auto actor = actual;
        auto orientation = q;
        const auto a = Tick(*clone, actor, orientation, 2, 6, .125, physics);
        auto pristine = character.Clone();
        auto state = actual;
        auto rotation = q;
        const auto b = Tick(*pristine, state, rotation, 2, 6, .125, physics);
        Require(a && b && Same(a->animation, b->animation) && SameActor(actor, state) &&
                    Exact(orientation, rotation),
                "independent clone snapshots own history");
      }
    }
    const auto retained = last;
    character.Reset();
    Require(!Tick(character, actual, q, 1, 12, .1, physics) && character.LastTick() == 11,
            "reset bootstrap and retained fence");
    Require(bool(Tick(character, actual, q, 1, 12, 0, physics)), "explicit zero reset bootstrap");
    Require(!Tick(character, actual, q, 1, 12, 0, physics), "duplicate tick cannot rotate again");
    Require(f.Bind(character, 2) && !Tick(character, actual, q, 1, 12, 0, physics) &&
                bool(Tick(character, actual, q, 1, 13, 0, physics)),
            "rebind preserves fence");
    Require(retained.pose.joints.size() == 2 && retained.events.size() < 8,
            "owning retained frame");
  }
  PhysicsWorld wall;
  Require(wall.AddBody({1, {.8, 0, -10}, {1, 3, 10}, false, false, {}}), "real wall");
  MotionMatchingCharacterRuntime blocked;
  Require(f.Bind(blocked), "wall binding");
  CharacterState actor;
  math::Quaternion q;
  Require(bool(Tick(blocked, actor, q, 1, 1, 0, wall, true, 0)), "wall bootstrap");
  const auto output = Tick(blocked, actor, q, 1, 2, 1, wall, true, 0);
  Require(output && actor.position.x < .5 && !Exact(q, {}) && output->animation.clip_time == .25,
          "collision shortens translation without stopping root rotation/clock");
  BakedAndLegacy();
  std::cout
      << "MATCHED_ROTATION_MODEL replay2048=1 selected_interval=1 pure_character=1 loop=1 clamp=1 "
         "endpoint_once=1 forced_switch=1 no_prefix=1 interruption=1 root_stripped=1 "
         "full_palette=1 "
         "actual_motor=1 explicit_yaw=1 collision=1 hold=1 zero=1 no_catchup=1 clone=1 owning=1 "
         "reset_fence=1 rebind_fence=1 baked=1 source_stamp=1 legacy=1 observed_guard=1\n";
}
void Limits() {
  Fixture f;
  PhysicsWorld physics;
  CharacterController controller;
  MotionMatchingRuntime core;
  Require(f.Bind(core) && core.UpdateOriented(Query(1), 1, 0) &&
              core.UpdateOriented(Query(1), 2, .125),
          "core limits baseline");
  auto control = core.Clone();
  const auto golden = control->UpdateOriented(Query(2), 3, .125);
  Require(bool(golden), "pristine pure retry");
  unsigned pure_failures = 0;
  bool pure_done = false;
  for (long allowance = 0; allowance < 512 && !pure_done; ++allowance) {
    auto trial = core.Clone();
    allocation_failure_after = allowance;
    try {
      const auto result = trial->UpdateOriented(Query(2), 3, .125);
      allocation_failure_after = -1;
      Require(result && Same(*result, *golden), "successful pure allocation sweep");
      pure_done = true;
    } catch (const std::bad_alloc &) {
      allocation_failure_after = -1;
      ++pure_failures;
      Require(trial->Generation() == 1 && trial->CurrentClip() == 1 &&
                  trial->CurrentTime() == .375 && trial->LastTick() == 2,
              "pure allocation preserves selection/history/clock/tick");
      const auto retry = trial->UpdateOriented(Query(2), 3, .125);
      Require(retry && Same(*retry, *golden), "same pure tick retries full owning frame");
    }
  }
  Require(pure_done && pure_failures >= 3, "actual pure allocation interception");
  unsigned bind_failures = 0;
  bool bind_done = false;
  for (long allowance = 0; allowance < 512 && !bind_done; ++allowance) {
    auto trial = core.Clone();
    allocation_failure_after = allowance;
    try {
      const bool bound = f.Bind(*trial, 2);
      allocation_failure_after = -1;
      Require(bound && trial->Generation() == 2 && trial->LastTick() == 2,
              "successful root catalog ownership sweep");
      bind_done = true;
    } catch (const std::bad_alloc &) {
      allocation_failure_after = -1;
      ++bind_failures;
      Require(trial->Generation() == 1 && trial->CurrentClip() == 1 &&
                  trial->CurrentTime() == .375 && trial->LastTick() == 2,
              "catalog failure preserves old immutable data and visible owner");
      const auto retry = trial->UpdateOriented(Query(2), 3, .125);
      Require(retry && Same(*retry, *golden), "old catalog remains usable after failed bind");
    }
  }
  Require(bind_done && bind_failures >= 3, "real root source/catalog bind faults");
  MotionMatchingCharacterRuntime owner;
  CharacterState actor;
  auto q = Axis(1, .4);
  Require(f.Bind(owner) && Tick(owner, actor, q, 1, 1, 0, physics) &&
              Tick(owner, actor, q, 1, 2, .125, physics),
          "actual motor allocation baseline");
  auto pristine = owner.Clone();
  auto expected_actor = actor;
  auto expected_q = q;
  allocations_seen = 0;
  count_allocations = true;
  const auto expected = Tick(*pristine, expected_actor, expected_q, 2, 3, .125, physics);
  count_allocations = false;
  const auto counted = allocations_seen;
  Require(expected && counted > 0, "count real character/clone/frame allocations");
  bool done = false;
  unsigned failures = 0;
  for (long allowance = 0; allowance < 512 && !done; ++allowance) {
    auto trial = owner.Clone();
    auto state = actor;
    auto rotation = q;
    allocation_failure_after = allowance;
    try {
      const auto result = Tick(*trial, state, rotation, 2, 3, .125, physics);
      allocation_failure_after = -1;
      Require(result && Same(result->animation, expected->animation) &&
                  SameActor(state, expected_actor) && Exact(rotation, expected_q),
              "successful whole owner allocation sweep");
      done = true;
    } catch (const std::bad_alloc &) {
      allocation_failure_after = -1;
      ++failures;
      Require(SameActor(state, actor) && Exact(rotation, q) && trial->LastTick() == 2 &&
                  trial->CurrentClip() == 1 && trial->CurrentTime() == .375 &&
                  trial->Generation() == 1,
              "all allocations preserve actor/q/selection/history/clock/tick");
      const auto retry = Tick(*trial, state, rotation, 2, 3, .125, physics);
      Require(retry && Same(retry->animation, expected->animation) &&
                  SameActor(state, expected_actor) && Exact(rotation, expected_q),
              "whole owner same-tick retry equals pristine");
    }
  }
  Require(done && failures >= counted && failures >= 3,
          "all counted character allocation stages intercepted");
  for (unsigned bad = 0; bad < 4; ++bad) {
    auto trial = owner.Clone();
    auto state = actor;
    auto rotation = q;
    if (bad == 0)
      rotation = {0, 0, 0, 2};
    if (bad == 1)
      rotation = {0, 0, 0, 0};
    if (bad == 2)
      rotation.x = std::numeric_limits<float>::infinity();
    const auto before_rotation = rotation;
    allocation_failure_after = 0;
    const auto result = bad == 3 ? trial->Tick(state, Query(1), 3, 0, 0, physics, controller)
                                 : Tick(*trial, state, rotation, 1, 3, 0, physics);
    allocation_failure_after = -1;
    Require(!result && SameActor(state, actor) && Exact(rotation, before_rotation) &&
                trial->LastTick() == 2 && core.LastTick() == 2,
            "unit/style guards before any allocation");
  }
  allocation_failure_after = 0;
  const auto wrong_style = core.Update(Query(1), 3, 0);
  allocation_failure_after = -1;
  Require(!wrong_style && core.LastTick() == 2 && core.CurrentTime() == .375,
          "pure style refusal precedes allocation and preserves playback");
  auto invalid_query = Query(1);
  invalid_query.schema_version = 0;
  auto state = actor;
  auto rotation = q;
  Require(!owner.TickOriented(state, rotation, invalid_query, 3, .125, .4, physics, controller) &&
              SameActor(state, actor) && Exact(rotation, q) && owner.LastTick() == 2,
          "query failure preserves both authorities");
  const auto hold =
      owner.TickOriented(state, rotation, invalid_query, 3, .5, .4, physics, controller, false);
  Require(hold && hold->streaming_pending && Exact(rotation, q) && owner.CurrentTime() == .375 &&
              Exact(hold->animation.root_rotation, {}) && hold->animation.events.empty(),
          "hold ignores invalid query without backlog");
  auto overflow_owner = pristine->Clone();
  auto overflow_actor = expected_actor;
  overflow_actor.position.x = std::numeric_limits<double>::max();
  auto overflow_q = expected_q;
  const auto old_overflow = overflow_actor;
  Require(!Tick(*overflow_owner, overflow_actor, overflow_q, 1, 4, 1, physics, true, 0,
                {std::numeric_limits<double>::max(), 0, 0}) &&
              SameActor(overflow_actor, old_overflow) && Exact(overflow_q, expected_q) &&
              overflow_owner->LastTick() == 3,
          "actual motor overflow refuses complete actor-q-playback transaction");
  Fixture quota;
  quota.config.maximum_events_per_update = 1;
  MotionMatchingCharacterRuntime bounded;
  CharacterState bounded_actor;
  math::Quaternion bounded_q;
  Require(quota.Bind(bounded) && Tick(bounded, bounded_actor, bounded_q, 1, 1, 0, physics),
          "quota bootstrap");
  Require(!Tick(bounded, bounded_actor, bounded_q, 1, 2, 1, physics) && bounded.LastTick() == 1 &&
              bounded.CurrentTime() == .25 && Exact(bounded_q, {}),
          "event quota cannot partially rotate");
  Require(bool(Tick(bounded, bounded_actor, bounded_q, 1, 2, .125, physics)),
          "quota same-tick shorter retry");
  Fixture maximum;
  maximum.clips[0].poses = Poses(1, 4096);
  MotionMatchingRuntime large;
  Require(maximum.Bind(large), "4096 actual root-rotation keys admitted");
  Require(large.UpdateOriented(Query(1), 1, 0) && large.UpdateOriented(Query(1), 2, .25),
          "4096-key playback");
  auto invalid = f;
  invalid.clips[0].root_translation = {};
  Require(!invalid.Bind(large, 2) && large.Generation() == 1 && large.LastTick() == 2,
          "invalid source strong bind");
  std::cout << "MATCHED_ROTATION_LIMITS unit_preflight=1 style_guard=1 source_guard=1 keys4096=1 "
               "bind_allocation=1 pure_allocation=1 character_allocation=1 counted_interception=1 "
               "whole_state=1 same_tick_retry=1 query_guard=1 motor_overflow=1 event_quota=1 "
               "hold_query=1 history=1 generation=1\n";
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
    World world(WorldKind::Play);
    const auto scene = world.LoadScene("Matched target");
    const auto root = world.CreateEntity(scene).id;
    auto transform = world.FindEntity(root)->transform;
    transform.sx = 2;
    transform.sy = 3;
    transform.sz = -4;
    Require(world.SetTransforms(std::array{TransformWrite{root, transform}}) &&
                world.Activate(scene),
            "wire actual scaled World");
    for (unsigned step = 0; step < 11; ++step) {
      const unsigned clip = step <= 2 || step == 10 ? 1 : step <= 5 ? 2 : 3;
      const double seconds = step == 1                                           ? first
                             : step == 2                                         ? 1.25 - first
                             : step == 3                                         ? .125
                             : step == 4 || step == 7 || step == 9 || step == 10 ? .25
                             : step == 5 || step == 8                            ? .5
                                                                                 : 0;
      const bool ready = step != 5;
      const auto output =
          Tick(owner, actor, q, clip, step + 1, seconds, physics, ready, yaw, {0, 0, .2});
      Require(bool(output), "wire accepted oriented matching");
      transform = WithPosition(transform, actor.position.x, actor.position.y, actor.position.z);
      transform.qx = q.x;
      transform.qy = q.y;
      transform.qz = q.z;
      transform.qw = q.w;
      Require(world.SetTransforms(std::array{TransformWrite{root, transform}}),
              "explicit host publication after accepted actor/q");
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
