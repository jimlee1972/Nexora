#include "Nexora/MotionMatchingIntegration/CharacterRuntime.h"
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
void Near(double a, double b) {
  Require(std::isfinite(a) && std::abs(a - b) < 3e-4, "owned observed character motion mismatch");
}
bool Same(const CharacterState &a, const CharacterState &b) {
  return a.position == b.position && a.velocity == b.velocity && a.ground == b.ground &&
         a.ground_body == b.ground_body && a.crouched == b.crouched;
}
void Frames(const MotionMatchingCharacterFrame &a, const MotionMatchingCharacterFrame &b,
            const CharacterState &x, const CharacterState &y) {
  Require(Same(x, y) && a.tick == b.tick && a.streaming_pending == b.streaming_pending &&
              a.animation.generation == b.animation.generation &&
              a.animation.database_fingerprint == b.animation.database_fingerprint &&
              a.animation.clip == b.animation.clip &&
              a.animation.clip_time == b.animation.clip_time &&
              a.animation.searched == b.animation.searched &&
              a.animation.switched == b.animation.switched &&
              a.animation.events == b.animation.events &&
              a.animation.pose.skinning_matrices == b.animation.pose.skinning_matrices &&
              a.world_root_motion == b.world_root_motion &&
              a.movement.actual_motion == b.movement.actual_motion,
          "owned observed runtime differs from independent query/raw character reference");
  Require(a.animation.pose.root_motion.x == 0 && a.animation.pose.root_motion.y == 0 &&
              a.animation.pose.root_motion.z == 0,
          "one root movement authority");
}
struct Fixture final {
  std::array<std::int32_t, 2> parents{-1, 0};
  std::array<math::Matrix4, 2> inverse{};
  std::vector<MotionMatchingClip> clips;
  MotionFeatureBaker features;
  std::vector<JointPose> seed;
  MotionMatchingConfig config;
  const math::Vector3 reference{3, 2, 1};
  Fixture() {
    for (unsigned id = 1; id <= 2; ++id) {
      MotionMatchingClip clip;
      clip.id = id;
      std::array<JointPose, 10> poses{};
      for (unsigned i = 0; i < 5; ++i) {
        const float t = float(i) / 4;
        poses[i * 2].translation = {100 + float(id) * t, 0, 0};
        poses[i * 2 + 1].translation = {0, 1 + float(id) + t, 0};
      }
      Require(clip.poses.Build(2, poses) &&
                  clip.root_translation.BuildFromPoseStorage(1, clip.poses),
              "owned observed compressed assets");
      std::vector<ClipEventKey> keys;
      for (unsigned key = 0; key < 8; ++key)
        keys.push_back({.0625 + double(key) / 8, key + 1, key + 11});
      ClipEventTrack events;
      Require(events.Build(1, true, keys), "owned authored events");
      clip.events = events;
      clips.push_back(std::move(clip));
    }
    const std::array<std::uint64_t, 2> tags{1, 2};
    MotionFeatureBaker baked;
    Require(baked.Build(parents, clips, {{0, 1}, {.25F, .5F}, .25F},
                        {19, std::vector<float>(18, 1)}, tags),
            "owned feature bake");
    const auto packet = baked.Encode();
    Require(packet && features.Load(*packet) && features.IsLoaded(), "actual loaded source table");
    const auto sampled = clips[0].poses.Sample(0);
    Require(bool(sampled), "explicit query seed");
    seed = *sampled;
    config.search_interval_seconds = 0;
    config.minimum_hold_seconds = 0;
    config.minimum_cost_improvement = 0;
    config.continuation_window_seconds = 0;
    config.transition_seconds = .1;
  }
  bool Bind(MotionMatchingObservedCharacterRuntime &owner, std::uint64_t generation = 1) const {
    return owner.Bind(generation, 7, parents, inverse, clips, features, seed, config, reference);
  }
};
void Ground(PhysicsWorld &world) {
  Require(world.AddBody({1, {-10000, -1, -10000}, {10000, 0, 10000}, false, false, {}}),
          "real supporting floor");
}
void Replay() {
  auto fixture = std::make_unique<Fixture>();
  auto owner = std::make_unique<MotionMatchingObservedCharacterRuntime>();
  auto raw = std::make_unique<MotionMatchingCharacterRuntime>();
  Require(fixture->Bind(*owner) &&
              raw->BindBaked(1, 7, fixture->parents, fixture->inverse, fixture->clips,
                             fixture->features, fixture->config, fixture->reference),
          "actual owned and manually queried reference bindings");
  const auto seed = fixture->seed;
  fixture.reset(); // Neither runtime may borrow packet/clip/seed/rig/config storage.
  PhysicsWorld world;
  Ground(world);
  CharacterController controller;
  CharacterState actor, reference;
  float visible_y = seed[1].translation.y, previous_y = visible_y;
  double visible_seconds = 0;
  auto step = [&](std::uint64_t tick, double seconds, unsigned tag, bool ready = true,
                  double yaw = 0, SimulationVector external = {}) {
    const float speed = float(tag);
    const std::array trajectory{FeaturePoint{.25F * speed, 0, 0}, FeaturePoint{.5F * speed, 0, 0}};
    const float velocity =
        visible_seconds == 0 ? 0 : float((double(visible_y) - previous_y) / visible_seconds);
    // Independent scalar query from the reference character, no observer/extractor call.
    const std::vector<float> query{
        0, 0, 0, 0, visible_y, 0, 0, 0, 0, 0, velocity, 0, .25F * speed, 0, 0, .5F * speed, 0, 0};
    const auto old_observation = owner->ObservationTick();
    const auto old_time = owner->CurrentTime();
    const auto old_position = actor.position;
    const MotionMatchingTrajectoryQuery request =
        ready ? MotionMatchingTrajectoryQuery{trajectory, tag}
              : MotionMatchingTrajectoryQuery{{}, 0, ~0ULL};
    auto a = owner->Tick(actor, request, tick, seconds, yaw, world, controller, ready, external);
    auto b = raw->Tick(reference, ready ? PoseQuery{19, query, tag} : PoseQuery{0, {}}, tick,
                       seconds, yaw, world, controller, ready, external);
    Require(a && b, "actual owned/raw character step");
    Frames(a->character, *b, actor, reference);
    Require(owner->LastTick() == tick && owner->CurrentTime() == raw->CurrentTime() &&
                owner->CurrentClip() == raw->CurrentClip(),
            "owner clock/selection parity");
    if (ready) {
      Require(a->observation && a->observation->features == query &&
                  a->observation->generation == 1 && a->observation->tick == tick &&
                  owner->ObservationTick() == tick,
              "automatic query equals independent scalar feedback");
      previous_y = visible_y;
      visible_y = b->animation.pose.joints[1].translation.y;
      visible_seconds = seconds;
      if (seconds > 0) {
        Near(actor.position.x - old_position.x,
             a->character.world_root_motion.x + external.x * seconds);
        Near(actor.position.z - old_position.z,
             a->character.world_root_motion.z + external.z * seconds);
      }
    } else
      Require(!a->observation && owner->ObservationTick() == old_observation &&
                  owner->CurrentTime() == old_time && actor.position == old_position &&
                  a->character.animation.events.empty(),
              "hold skips capture, time and movement");
    return std::move(*a);
  };
  auto saved = step(1, 0, 1);
  for (unsigned i = 0; i < 2048; ++i)
    step(i + 2, i % 17 == 0 ? 0 : .0625, 1 + i % 2, i % 19 != 3,
         i % 3 == 0 ? std::numbers::pi / 2 : 0, {.1, 0, .2});
  Require(owner->Reset(seed), "owned explicit reset seed");
  raw->Reset();
  visible_y = previous_y = seed[1].translation.y;
  visible_seconds = 0;
  actor = reference = {};
  step(4000, 0, 1);
  Require(world.AddBody({2, {.4, 0, -1}, {.6, 3, 1}, false, false, {}}), "real blocking wall");
  // Verify collision directly; ordinary replay steps above deliberately have no obstacles.
  const std::array trajectory{FeaturePoint{.25F, 0, 0}, FeaturePoint{.5F, 0, 0}};
  const float velocity = 0;
  const std::vector<float> query{0, 0,        0, 0,    visible_y, 0, 0,   0, 0,
                                 0, velocity, 0, .25F, 0,         0, .5F, 0, 0};
  const auto hit = owner->Tick(actor, {trajectory, 1}, 4001, .5, 0, world, controller);
  const auto expected_hit = raw->Tick(reference, {19, query, 1}, 4001, .5, 0, world, controller);
  Require(hit && expected_hit, "actual owned blocking tick");
  Frames(hit->character, *expected_hit, actor, reference);
  Require(hit->character.world_root_motion.x > hit->character.movement.actual_motion.x,
          "wall shortens root request");
  previous_y = visible_y;
  visible_y = expected_hit->animation.pose.joints[1].translation.y;
  visible_seconds = .5;
  Require(world.RemoveBody(2), "remove wall");
  step(4002, .125, 1); // Exact next interval, no accumulated collision error.
  auto clone = owner->Clone();
  auto raw_clone = raw->Clone();
  auto cloned_actor = actor, raw_actor = reference;
  const auto a = owner->Tick(actor, {trajectory, 1}, 5000, .125, 0, world, controller);
  const auto b = clone->Tick(cloned_actor, {trajectory, 1}, 5000, .125, 0, world, controller);
  Require(a && b && a->observation && b->observation &&
              a->observation->features == b->observation->features,
          "independent owned clone");
  Frames(a->character, b->character, actor, cloned_actor);
  owner.reset();
  raw.reset();
  const auto c =
      raw_clone->Tick(raw_actor, a->observation->Query(1), 5000, .125, 0, world, controller);
  Require(bool(c), "raw character clone retains immutable assets and full history");
  Frames(b->character, *c, cloned_actor, raw_actor);
  Require(clone->Reset(seed) && clone->LastTick() == 5000 && !clone->HasObservation(),
          "reset owns copied seed and preserves tick fence");
  Require(clone->Tick(cloned_actor, {trajectory, 1}, 5001, 0, 0, world, controller).has_value(),
          "clone survives source owners and bootstraps reset");
  Require(saved.observation && saved.observation->features.size() == 18 &&
              saved.character.animation.pose.skinning_matrices.size() == 2,
          "owning frame survives owner reset/destruction");
  std::cout << "MOTION_OBSERVED_CHARACTER replay2048=1 independent_queries=1 single_owner=1 "
               "loaded_sources=1 root_once=1 events_history=1 holds=1 zero_time=1 collision=1 "
               "no_error_replay=1 clone=1 raw_clone=1 ownership=1\n";
}
void Limits() {
  Fixture fixture;
  auto owner = std::make_unique<MotionMatchingObservedCharacterRuntime>();
  PhysicsWorld world;
  Ground(world);
  CharacterController controller;
  CharacterState actor;
  const std::array trajectory{FeaturePoint{.25F, 0, 0}, FeaturePoint{.5F, 0, 0}};
  Require(!owner->Generation() && !owner->LastTick() && !owner->ObservationTick() &&
              !owner->HasObservation() && !owner->CurrentClip() && owner->CurrentTime() == 0 &&
              !owner->Clone()->Generation() && !owner->Reset(fixture.seed) &&
              !owner->Tick(actor, {trajectory, 1}, 1, 0, 0, world, controller),
          "unbound lifecycle");
  fixture.config.maximum_step_seconds = .25;
  Require(fixture.Bind(*owner) &&
              !owner->Tick(actor, {trajectory, 1}, 1, .125, 0, world, controller) &&
              !owner->Tick(actor, {}, 1, 0, 0, world, controller, false) && !owner->LastTick(),
          "first tick requires ready zero bootstrap without consuming capture");
  Require(owner->Tick(actor, {trajectory, 1}, 1, 0, 0, world, controller).has_value(),
          "initial valid tick");
  auto untouched = owner->Clone();
  auto expected = actor;
  const auto time = owner->CurrentTime();
  auto refused = [&] {
    Require(Same(actor, expected) && owner->LastTick() == 1 && owner->ObservationTick() == 1 &&
                owner->Generation() == 1 && owner->HasObservation() && owner->CurrentTime() == time,
            "refusal published partial observation/playback/motor/actor state");
  };
  auto bad_seed = fixture.seed;
  bad_seed[0].translation.x = std::numeric_limits<float>::quiet_NaN();
  Require(!owner->Reset(bad_seed) &&
              !owner->Bind(2, 7, fixture.parents, fixture.inverse, fixture.clips, fixture.features,
                           bad_seed, fixture.config),
          "finite seed validation");
  bad_seed = fixture.seed;
  bad_seed[0].scale.x = std::numeric_limits<float>::max();
  bad_seed[1].translation.x = std::numeric_limits<float>::max();
  Require(!owner->Reset(bad_seed) && !owner->Reset({}), "seed palette overflow/count");
  auto wrong = fixture.clips;
  wrong[0].looping = false;
  Require(!fixture.Bind(*owner, 0) && !fixture.Bind(*owner, 1) &&
              !owner->Bind(2, 7, fixture.parents, fixture.inverse, wrong, fixture.features,
                           fixture.seed, fixture.config),
          "source/generation refusal");
  auto config = fixture.config;
  config.maximum_step_seconds = 2;
  Require(!owner->Bind(2, 7, fixture.parents, fixture.inverse, fixture.clips, fixture.features,
                       fixture.seed, config),
          "observation cadence configuration bound");
  for (double seconds : {-1., 1e-7, .5, 1.01, std::numeric_limits<double>::quiet_NaN()})
    Require(!owner->Tick(actor, {trajectory, 1}, 2, seconds, 0, world, controller),
            "invalid interval/config limit");
  const std::array bad_trajectory{FeaturePoint{std::numeric_limits<float>::infinity(), 0, 0},
                                  FeaturePoint{}};
  Require(!owner->Tick(actor, {}, 2, .125, 0, world, controller) &&
              !owner->Tick(actor, {bad_trajectory, 1}, 2, .125, 0, world, controller) &&
              !owner->Tick(actor, {trajectory, 4}, 2, .125, 0, world, controller) &&
              !owner->Tick(actor, {trajectory, 0, 3}, 2, .125, 0, world, controller) &&
              !owner->Tick(actor, {trajectory, 1}, 1, 0, 0, world, controller),
          "malformed/no candidate/tick guards");
  Require(!owner->Tick(actor, {trajectory, 1}, 2, .125, std::numeric_limits<double>::infinity(),
                       world, controller),
          "finite yaw");
  refused();
  actor.position.x = std::numeric_limits<double>::max();
  const auto invalid = actor;
  Require(!owner->Tick(actor, {trajectory, 1}, 2, .25, 0, world, controller, true,
                       {std::numeric_limits<double>::max(), 0, 0}) &&
              Same(actor, invalid),
          "actual motor overflow rollback");
  actor = expected;
  refused();
  const auto a = owner->Tick(actor, {trajectory, 1}, 2, .125, 0, world, controller),
             b = untouched->Tick(expected, {trajectory, 1}, 2, .125, 0, world, controller);
  Require(a && b && a->observation && b->observation &&
              a->observation->features == b->observation->features,
          "hidden capture baseline same-tick recovery");
  Frames(a->character, b->character, actor, expected);
  auto positive = owner->Clone();
  auto positive_actor = actor;
  Require(!owner->Tick(actor, {trajectory, 4}, 3, .125, 0, world, controller) &&
              owner->LastTick() == 2 && owner->ObservationTick() == 2,
          "positive-interval observed query refusal retains both histories");
  const auto x = owner->Tick(actor, {trajectory, 1}, 3, .125, 0, world, controller),
             y = positive->Tick(positive_actor, {trajectory, 1}, 3, .125, 0, world, controller);
  Require(x && y && x->observation && y->observation &&
              x->observation->features == y->observation->features,
          "nonzero measured velocity baseline survives query failure");
  Frames(x->character, y->character, actor, positive_actor);
  Require(owner->Reset(fixture.seed) && owner->LastTick() == 3 && owner->ObservationTick() == 3 &&
              !owner->HasObservation() &&
              !owner->Tick(actor, {trajectory, 1}, 3, 0, 0, world, controller) &&
              !owner->Tick(actor, {trajectory, 1}, 4, .125, 0, world, controller),
          "reset fence/bootstrap");
  Require(fixture.Bind(*owner, 2) && owner->LastTick() == 3 && !owner->ObservationTick(),
          "replacement keeps global fence and resets observation binding");
  const auto replacement = owner->Tick(actor, {trajectory, 1}, 4, 0, 0, world, controller);
  Require(replacement && replacement->observation && replacement->observation->generation == 2,
          "replacement zero bootstrap capture identity");
  Fixture quota;
  quota.config.maximum_events_per_update = 1;
  Require(quota.Bind(*owner, 3) &&
              owner->Tick(actor, {trajectory, 1}, 5, 0, 0, world, controller).has_value(),
          "quota fixture bootstrap");
  auto before_quota = owner->Clone();
  auto quota_actor = actor;
  const auto quota_time = owner->CurrentTime();
  Require(!owner->Tick(actor, {trajectory, 1}, 6, .5, 0, world, controller) &&
              Same(actor, quota_actor) && owner->LastTick() == 5 && owner->ObservationTick() == 5 &&
              owner->CurrentTime() == quota_time,
          "actual event quota rollback includes automatic observation");
  const auto q = owner->Tick(actor, {trajectory, 1}, 6, .0625, 0, world, controller),
             r = before_quota->Tick(quota_actor, {trajectory, 1}, 6, .0625, 0, world, controller);
  Require(q && r && q->observation && r->observation &&
              q->observation->features == r->observation->features,
          "quota same-tick retry");
  Frames(q->character, r->character, actor, quota_actor);
  Require(!before_quota->Tick(quota_actor, {trajectory, 1}, 6, 0, 0, world, controller),
          "cloned tick fence");
  std::vector<std::int32_t> parents(512, 0);
  parents[0] = -1;
  const std::vector<math::Matrix4> inverse(512);
  std::array<MotionMatchingClip, 1> clips;
  clips[0].id = 1;
  clips[0].looping = false;
  std::vector<JointPose> poses(1024), seed(512);
  poses[512].translation.x = 1;
  Require(clips[0].poses.Build(512, poses) &&
              clips[0].root_translation.BuildFromPoseStorage(1, clips[0].poses),
          "maximum actual character assets");
  MotionFeatureBaker features;
  Require(features.Build(parents, clips, {{0}, {.25F}, .125F}, {9, std::vector<float>(9, 1)}) &&
              owner->Bind(4, 7, parents, inverse, clips, features, seed),
          "512-joint owned character admission");
  const std::array offset{FeaturePoint{.25F, 0, 0}};
  const auto first = owner->Tick(actor, {offset}, 7, 0, 0, world, controller),
             last = owner->Tick(actor, {offset}, 8, 1, 0, world, controller);
  Require(first && last && last->character.animation.pose.skinning_matrices.size() == 512 &&
              last->observation && last->observation->features.size() == 9 &&
              owner->Tick(actor, {offset}, 9, 1e-6, 0, world, controller).has_value(),
          "512-joint actual path and exact interval endpoints");
  std::cout << "MOTION_OBSERVED_CHARACTER_LIMITS seed=1 source_generation=1 config_intervals=1 "
               "malformed=1 no_candidate=1 motor_rollback=1 quota_rollback=1 same_tick=1 "
               "reset_fence=1 clone_fence=1 joints512=1\n";
}
} // namespace
int main(int argc, char **argv) {
  try {
    if (argc > 1 && std::string_view(argv[1]) == "limits")
      Limits();
    else
      Replay();
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
