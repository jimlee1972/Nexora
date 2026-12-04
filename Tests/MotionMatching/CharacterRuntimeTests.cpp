#include "Nexora/MotionMatchingIntegration/CharacterRuntime.h"
#include "Nexora/Runtime/Presentation.h"

#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <string_view>

using namespace nexora;
using namespace nexora::animation;
using namespace nexora::animation::integration;
using namespace nexora::runtime;
namespace {
void Require(bool ok, const char *message) {
  if (!ok)
    throw std::runtime_error(message);
}
void Near(double actual, double expected, const char *message, double tolerance = 3e-4) {
  Require(std::isfinite(actual) && std::abs(actual - expected) <= tolerance, message);
}
bool Same(const CharacterState &a, const CharacterState &b) {
  return a.position == b.position && a.velocity == b.velocity && a.ground == b.ground &&
         a.ground_body == b.ground_body && a.crouched == b.crouched;
}
struct Fixture final {
  std::array<std::int32_t, 2> parents{-1, 0};
  std::array<math::Matrix4, 2> inverse{};
  std::vector<MotionMatchingClip> clips;
  PoseSearchSchema schema{1, {1}};
  std::vector<PoseSample> samples;
  MotionMatchingConfig config;
  Fixture() {
    inverse[1](1, 3) = -1;
    config.search_interval_seconds = 0;
    config.minimum_hold_seconds = 0;
    config.minimum_cost_improvement = 0;
    config.continuation_window_seconds = 1;
    for (std::uint64_t id = 1; id <= 2; ++id) {
      std::array<JointPose, 4> values{};
      values[0].translation = {5, 0, 0};
      values[2].translation = {99, 0, 0};
      values[1].translation = {0, id == 1 ? 1.F : 10.F, 0};
      values[3].translation = {0, id == 1 ? 3.F : 12.F, 0};
      MotionMatchingClip clip;
      clip.id = id;
      Require(clip.poses.Build(2, values), "real compressed poses");
      const std::array keys{
          RootTranslationKey{0, {5, 0, 0}},
          RootTranslationKey{1, id == 1 ? math::Vector3{7, 0, 0} : math::Vector3{5, 0, 3}}};
      Require(clip.root_translation.Build(1, keys), "real nonzero-origin authored roots");
      clips.push_back(std::move(clip));
      samples.push_back({id, 0, id, {id == 1 ? 0.F : 10.F}});
      samples.push_back({id, .5F, id, {id == 1 ? 0.F : 10.F}});
    }
  }
  bool Bind(MotionMatchingCharacterRuntime &r, std::uint64_t generation = 1) const {
    return r.Bind(generation, 7, parents, inverse, clips, schema, samples, config);
  }
  bool Bind(MotionMatchingRuntime &r, std::uint64_t generation = 1) const {
    return r.Bind(generation, 7, parents, inverse, clips, schema, samples, config);
  }
};
MotionMatchingCharacterFrame Step(MotionMatchingCharacterRuntime &r, CharacterState &actor,
                                  const PhysicsWorld &world, const CharacterController &controller,
                                  std::uint64_t tick, double seconds, std::uint64_t clip = 1,
                                  double yaw = 0, bool ready = true,
                                  SimulationVector external = {}) {
  const std::array values{clip == 1 ? 0.F : 10.F};
  auto f = r.Tick(actor, {1, values, clip}, tick, seconds, yaw, world, controller, ready, external);
  Require(f.has_value(), "accepted character tick");
  Require(f->tick == tick && f->animation.pose.root_motion.x == 0 &&
              f->animation.pose.root_motion.y == 0 && f->animation.pose.root_motion.z == 0,
          "one tick and in-place visual root");
  return std::move(*f);
}
void Ground(PhysicsWorld &world) {
  Require(world.AddBody({1, {-100, -1, -100}, {100, 0, 100}, false, false, {}}), "actual ground");
}
void Clone() {
  auto source = std::make_unique<MotionMatchingRuntime>();
  auto unbound = source->Clone();
  Require(!unbound->Generation() && !unbound->LastTick(), "unbound owning clone");
  Fixture f;
  Require(f.Bind(*source), "bound source");
  const std::array a{0.F}, b{10.F};
  Require(source->Update({1, a, 1}, 1, 0).has_value(), "source bootstrap");
  Require(source->Update({1, a, 1}, 2, .1).has_value(), "positive history");
  Require(source->Update({1, b, 2}, 3, .05).has_value(), "active inertial correction");
  auto clone = source->Clone();
  auto left = source->Update({1, a, 1}, 4, .04);
  auto right = clone->Update({1, a, 1}, 4, .04);
  Require(left && right && left->clip == right->clip && left->clip_time == right->clip_time &&
              left->pose.skinning_matrices == right->pose.skinning_matrices,
          "snapshot retains visible interruption/velocity history exactly");
  clone->Reset();
  Require(source->CurrentClip() && !clone->CurrentClip() && clone->LastTick() == 4,
          "reset independently owns playback and accepted tick");
  Require(!clone->Update({1, a, 1}, 4, 0) && clone->Update({1, b, 2}, 5, 0),
          "clone strict tick and own selection");
  Require(source->CurrentClip() == 1 && clone->CurrentClip() == 2,
          "diverged playback does not mutate source");
  Require(f.Bind(*source, 2) && clone->Generation() == 1, "rebind cannot replace clone assets");
  source.reset();
  f.clips.clear();
  f.samples.clear();
  Require(clone->Update({1, b, 2}, 6, .25).has_value(),
          "clone owns data beyond source destruction");
}
void OwnershipAndHolds() {
  Fixture f;
  MotionMatchingCharacterRuntime r;
  PhysicsWorld world;
  Ground(world);
  CharacterController controller;
  CharacterState actor;
  const std::array values{0.F};
  Require(!r.Tick(actor, {1, values}, 0, 0, 0, world, controller), "unbound refuses");
  Require(f.Bind(r), "bound owner");
  Require(!r.Tick(actor, {1, values}, 1, .1, 0, world, controller) && !r.LastTick(),
          "first positive tick cannot discard movement");
  Require(!r.Tick(actor, {}, 1, 0, 0, world, controller, false),
          "hold cannot fabricate an uninitialized pose");
  Step(r, actor, world, controller, 1, 0);
  auto first = Step(r, actor, world, controller, 2, .25);
  Near(actor.position.x, .5, "authored delta moves actual grounded actor");
  Near(first.animation.pose.joints[1].translation.y, 1.5, "actual fractional compressed pose");
  Require(actor.ground == CharacterGroundState::OnGround, "actual supporting floor");
  const auto held_position = actor.position;
  for (std::uint64_t tick = 3; tick <= 5; ++tick) {
    const auto hold = r.Tick(actor, {}, tick, .75, std::numbers::pi / 2, world, controller, false,
                             {1000, 1000, 1000});
    Require(hold && hold->streaming_pending && hold->animation.tick == 2 &&
                !hold->animation.searched && !hold->animation.switched &&
                hold->animation.pose.skinning_matrices == first.animation.pose.skinning_matrices &&
                hold->world_root_motion == SimulationVector{} &&
                hold->animation.clip_displacement.x == 0 &&
                hold->animation.clip_displacement.z == 0 &&
                hold->movement.actual_motion == SimulationVector{} &&
                actor.position == held_position && actor.velocity == SimulationVector{} &&
                actor.ground == CharacterGroundState::StreamingPending && r.CurrentTime() == .25 &&
                r.CurrentClip() == 1 && r.LastTick() == tick,
            "hold ignores unavailable query and freezes every playback/history/movement clock");
  }
  auto resumed = Step(r, actor, world, controller, 6, .25, 1, std::numbers::pi / 2);
  Near(actor.position.x, .5, "resume uses current world yaw");
  Near(actor.position.z, -.5, "no held-time root catch-up");
  Require(resumed.animation.tick == 6 && !resumed.streaming_pending, "resume sample provenance");
  auto switched = Step(r, actor, world, controller, 7, .1, 2);
  Require(switched.animation.switched && switched.animation.clip == 2, "actual selection change");
  Near(switched.movement.requested_motion.z, .3, "switch ignores source/target root origin jump");
  Require(std::abs(switched.animation.pose.joints[1].translation.y - 10.2) > .1,
          "visible history actually smooths switch");
#if defined(NEXORA_MATCHING_CHARACTER_PALETTE)
  presentation::SkinningPalette palette;
  Require(palette.Upload(switched.animation.pose.skinning_matrices),
          "actual Runtime CPU palette consumer");
#endif
  const auto saved = first.animation.pose.skinning_matrices;
  f.clips.clear();
  f.samples.clear();
  Step(r, actor, world, controller, 8, .1, 1);
  Require(first.animation.pose.skinning_matrices == saved, "owning old outputs after interruption");
  const auto before_reset = actor;
  r.Reset();
  Require(Same(actor, before_reset) && !r.CurrentClip() && r.LastTick() == 8,
          "reset does not mutate host actor or reopen accepted identity");
  Require(!r.Tick(actor, {1, values, 1}, 8, 0, 0, world, controller) &&
              !r.Tick(actor, {1, values, 1}, 9, .1, 0, world, controller),
          "reset needs fresh zero bootstrap");
  controller.Teleport(actor, {9, 0, 4});
  Step(r, actor, world, controller, 9, 0, 2);
  Require(actor.position == SimulationVector{9, 0, 4},
          "new selection does not emit seek/teleport delta");
  Fixture replacement;
  Require(!replacement.Bind(r, 1) && replacement.Bind(r, 2) && r.LastTick() == 9,
          "strict rebind generation keeps tick fence");
  Require(!r.Tick(actor, {1, values, 1}, 9, 0, 0, world, controller),
          "rebind cannot reopen old tick");
  Step(r, actor, world, controller, 10, 0);
  Require(actor.position == SimulationVector{9, 0, 4}, "rebind preserves host placement");
  std::optional<MotionMatchingCharacterFrame> detached;
  {
    MotionMatchingCharacterRuntime scoped;
    Require(replacement.Bind(scoped), "temporary owning playback");
    detached = Step(scoped, actor, world, controller, 11, 0);
  }
  Require(detached->animation.pose.skinning_matrices.size() == 2,
          "returned palette remains owning after complete owner teardown");
#if defined(NEXORA_MATCHING_CHARACTER_PALETTE)
  Require(palette.Upload(detached->animation.pose.skinning_matrices),
          "detached palette uploads through Runtime");
#endif
}
void RefusalsAndCollision() {
  Fixture f;
  MotionMatchingCharacterRuntime r, control;
  Require(f.Bind(r) && f.Bind(control), "bound transaction and untouched control owners");
  PhysicsWorld world;
  Ground(world);
  Require(world.AddBody({2, {1, 0, -10}, {2, 3, 10}, false, false, {}}), "actual wall");
  CharacterController controller;
  CharacterState actor, control_actor;
  Step(r, actor, world, controller, 1, 0);
  Step(control, control_actor, world, controller, 1, 0);
  auto hit = Step(r, actor, world, controller, 2, .5);
  Step(control, control_actor, world, controller, 2, .5);
  Require(hit.movement.actual_motion.x < hit.movement.requested_motion.x &&
              hit.movement.motion_error.x > 0 && r.CurrentTime() == .5,
          "actual collision shortens movement while accepted clock advances");
  auto stopped = Step(r, actor, world, controller, 3, 0);
  Step(control, control_actor, world, controller, 3, 0);
  Require(stopped.movement.requested_motion == SimulationVector{},
          "collision error never replayed");
  const std::array good{0.F}, nan{std::numeric_limits<float>::quiet_NaN()};
  auto before = actor;
  auto Refused = [&](const PoseQuery &query, double seconds, double yaw,
                     SimulationVector external = {}) {
    const auto tick = r.LastTick();
    const auto time = r.CurrentTime();
    const auto clip = r.CurrentClip();
    Require(!r.Tick(actor, query, 4, seconds, yaw, world, controller, true, external) &&
                Same(actor, before) && r.LastTick() == tick && r.CurrentTime() == time &&
                r.CurrentClip() == clip,
            "refusal preserves actor, selection, clock, history and tick");
  };
  Refused({1, nan}, .1, 0);
  Refused({99, good}, .1, 0);
  Refused({1, good, 4}, .1, 0);
  Refused({1, good, 1}, -1, 0);
  Refused({1, good, 1}, 2, 0);
  Refused({1, good, 1}, .1, std::numeric_limits<double>::infinity());
  Refused({1, good, 1}, .1, 0, {std::numeric_limits<double>::infinity(), 0, 0});
  // Playback would advance, but actual motor desired-displacement addition overflows.
  actor.position = {std::numeric_limits<double>::max(), 0, 0};
  before = actor;
  Refused({1, good, 1}, 1, 0, {std::numeric_limits<double>::max(), 0, 0});
  actor = {};
  control_actor = {};
  auto retried = Step(r, actor, world, controller, 4, .1, 2);
  const auto uninterrupted = Step(control, control_actor, world, controller, 4, .1, 2);
  Require(retried.animation.switched && retried.animation.clip_time < .2,
          "same-tick retry after motor rejection selects from unchanged prior state");
  Require(
      Same(actor, control_actor) && retried.animation.pose.skinning_matrices ==
                                        uninterrupted.animation.pose.skinning_matrices,
      "failed query and actual motor attempt preserve exact visible history vs untouched control");
  const auto accepted = actor;
  Require(!r.Tick(actor, {1, good}, 4, .1, 0, world, controller) && Same(actor, accepted),
          "duplicate cannot double-apply movement");
  const auto time = r.CurrentTime();
  auto invalid_clips = f.clips;
  invalid_clips[0].id = 0;
  Require(!r.Bind(2, 7, f.parents, f.inverse, invalid_clips, f.schema, f.samples, f.config) &&
              r.Generation() == 1 && r.CurrentTime() == time && r.LastTick() == 4,
          "failed asset replacement preserves live owner");
}
void Replay() {
  Fixture fixture;
  MotionMatchingCharacterRuntime a, b;
  Require(fixture.Bind(a) && fixture.Bind(b), "two independent actual owners");
  PhysicsWorld world;
  CharacterController controller;
  CharacterState left, right;
  Step(a, left, world, controller, 0, 0);
  Step(b, right, world, controller, 0, 0);
  SimulationVector expected{};
  unsigned wraps = 0, switches = 0;
  for (std::uint64_t tick = 1; tick <= 1000; ++tick) {
    const bool ready = tick % 9 != 0;
    const auto clip = (tick / 73) % 2 + 1;
    const double seconds = .016 + double(tick % 3) * .007;
    const double yaw = double(static_cast<int>(tick % 3) - 1) * std::numbers::pi / 2;
    const SimulationVector external{.125, 0, -.25};
    const auto previous_clip = a.CurrentClip();
    const auto previous_time = a.CurrentTime();
    auto x = Step(a, left, world, controller, tick, seconds, clip, yaw, ready, external);
    auto y = Step(b, right, world, controller, tick, seconds, clip, yaw, ready, external);
    Require(Same(left, right) &&
                x.animation.pose.skinning_matrices == y.animation.pose.skinning_matrices &&
                x.animation.clip_time == y.animation.clip_time,
            "deterministic pose/motor/hold replay");
    if (ready) {
      Require(x.animation.clip == clip, "forced tag selects expected authored clip");
      if (previous_clip == clip && x.animation.clip_time < previous_time)
        ++wraps;
      if (x.animation.switched)
        ++switches;
      const double dx = clip == 1 ? 2 * seconds : 0;
      const double dz = clip == 2 ? 3 * seconds : 0;
      expected.x += std::cos(yaw) * dx + std::sin(yaw) * dz + external.x * seconds;
      expected.z += -std::sin(yaw) * dx + std::cos(yaw) * dz + external.z * seconds;
    }
    Near(left.position.x, expected.x, "independent analytic root/yaw/external reference", 2e-4);
    Near(left.position.z, expected.z, "independent analytic root/yaw/external reference", 2e-4);
  }
  Require(wraps >= 10 && switches >= 10, "actual loop seams and selection changes exercised");
  std::cout << "MOTION_MATCHING_CHARACTER_REPLAY ticks=1000 analytic_root=1 yaw=1 external=1 "
               "holds=1 actual_motor=1 palette=1\n";
}
} // namespace
int main(int argc, char **argv) {
  try {
    if (argc == 2 && std::string_view(argv[1]) == "--replay") {
      Replay();
    } else {
      Clone();
      OwnershipAndHolds();
      RefusalsAndCollision();
      std::cout << "MOTION_MATCHING_CHARACTER clone=1 owned=1 actual_selection=1 inertial=1 yaw=1 "
                   "holds=1 actual_collision=1 transactional=1 reset=1 tick_fence=1\n";
    }
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
  return 0;
}
