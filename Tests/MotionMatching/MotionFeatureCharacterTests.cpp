#include "Nexora/MotionMatching/MotionFeatureBaker.h"
#include "Nexora/MotionMatchingIntegration/CharacterRuntime.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <iostream>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <string_view>
#include <utility>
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
  Require(std::isfinite(a) && std::abs(a - b) < 3e-4, "actual baked-feature motor mismatch");
}
double Channel(const AnimationPoseStorage &poses, unsigned f, unsigned joint, unsigned axis) {
  auto word = [&](std::size_t at, unsigned count) {
    std::uint32_t v = 0;
    for (unsigned i = 0; i < count; ++i)
      v |= std::uint32_t(poses.Bytes()[at + i]) << (8 * i);
    return v;
  };
  const auto b = 16 + joint * 48;
  const double low = std::bit_cast<float>(word(b + axis * 4, 4)),
               high = std::bit_cast<float>(word(b + (6 + axis) * 4, 4));
  const auto at =
      16 + poses.JointCount() * 48 + (std::size_t(f) * poses.JointCount() + joint) * 20 + axis * 2;
  return float(std::lerp(low, high, double(word(at, 2)) / 65535));
}
double At(const MotionMatchingClip &c, double time, unsigned joint, unsigned axis) {
  const double cycle = std::floor(time);
  const double f = (time - cycle) * 4;
  const auto left = unsigned(std::floor(f)), right = std::min(left + 1, 4U);
  return std::lerp(Channel(c.poses, left, joint, axis), Channel(c.poses, right, joint, axis),
                   f - left);
}
double Root(const MotionMatchingClip &c, double t) {
  return At(c, t, 0, 0) + std::floor(t) * (Channel(c.poses, 4, 0, 0) - Channel(c.poses, 0, 0, 0));
}
std::vector<MotionMatchingClip> Clips() {
  std::vector<MotionMatchingClip> out;
  for (unsigned id = 1; id <= 2; ++id) {
    MotionMatchingClip c;
    c.id = id;
    std::array<JointPose, 10> frames{};
    for (unsigned f = 0; f < 5; ++f) {
      const float t = float(f) / 4;
      frames[f * 2].translation = {100 + float(id) * t, 0, 0};
      frames[f * 2 + 1].translation = {0, 1 + float(id) + t, 0};
    }
    Require(c.poses.Build(2, frames) && c.root_translation.BuildFromPoseStorage(1, c.poses),
            "actual compressed feature assets");
    ClipEventTrack events;
    const std::array keys{ClipEventKey{.125, 1, 11}, ClipEventKey{.75, 2, 22}};
    Require(events.Build(1, true, keys), "actual incoming event data");
    c.events = events;
    out.push_back(std::move(c));
  }
  return out;
}
std::vector<PoseSample> Reference(std::span<const MotionMatchingClip> clips) {
  std::vector<PoseSample> out;
  for (const auto &c : clips)
    for (unsigned frame = 0; frame < 4; ++frame) {
      const float t = float(frame) / 4;
      const float y = float(At(c, t, 1, 1)), old = float(At(c, double(t) - .25, 1, 1));
      out.push_back({c.id,
                     t,
                     c.id,
                     {0, 0, 0, 0, y, 0, 0, 0, 0, 0, float((double(y) - old) / .25), 0,
                      float(Root(c, double(t) + .25) - Root(c, t)), 0, 0,
                      float(Root(c, double(t) + .5) - Root(c, t)), 0, 0}});
    }
  return out;
}
void Same(const MotionMatchingCharacterFrame &a, const MotionMatchingCharacterFrame &b,
          const CharacterState &x, const CharacterState &y) {
  Require(a.tick == b.tick && a.streaming_pending == b.streaming_pending &&
              a.animation.clip == b.animation.clip &&
              a.animation.clip_time == b.animation.clip_time &&
              a.animation.switched == b.animation.switched &&
              a.animation.searched == b.animation.searched &&
              a.animation.events == b.animation.events &&
              a.animation.pose.skinning_matrices == b.animation.pose.skinning_matrices &&
              a.world_root_motion == b.world_root_motion && x.position == y.position &&
              x.velocity == y.velocity,
          "generated table differs from independent byte-derived real matching/playback/motor "
          "reference");
  Require(a.animation.pose.root_motion.x == 0 && a.animation.pose.root_motion.y == 0 &&
              a.animation.pose.root_motion.z == 0,
          "baking adds no second root-motion authority");
}
void Run(bool packet, bool observed) {
  auto clips = Clips();
  const auto reference = Reference(clips);
  const std::array<std::int32_t, 2> parents{-1, 0};
  const std::array<math::Matrix4, 2> inverse{};
  MotionFeatureLayout layout{{0, 1}, {.25F, .5F}, .25F};
  PoseSearchSchema schema{19, std::vector<float>(18, 1)};
  auto baker = std::make_unique<MotionFeatureBaker>();
  const std::array<std::uint64_t, 2> tags{1, 2};
  Require(baker->Build(parents, clips, layout, schema, tags) &&
              std::ranges::equal(baker->Samples(), reference),
          "full generated table equals independent NPS1-channel analytic table");
  if (packet) {
    const auto bytes = baker->Encode();
    Require(bool(bytes), "character packet encode");
    auto loaded = std::make_unique<MotionFeatureBaker>();
    Require(loaded->Load(*bytes) && loaded->IsLoaded() && !loaded->JointEvaluations() &&
                std::ranges::equal(loaded->Samples(), reference),
            "character loaded table");
    baker = std::move(loaded);
  }
  std::vector<PoseSample> queries(baker->Samples().begin(), baker->Samples().end());
  MotionMatchingConfig config;
  config.search_interval_seconds = 0;
  config.minimum_hold_seconds = 0;
  config.minimum_cost_improvement = 0;
  config.continuation_window_seconds = 0;
  config.transition_seconds = .1;
  MotionMatchingCharacterRuntime baked, manual;
  Require((packet ? baked.BindBaked(1, 77, parents, inverse, clips, *baker, config)
                  : baked.Bind(1, 77, parents, inverse, clips, *baker->Schema(), baker->Samples(),
                               config)) &&
              manual.Bind(1, 77, parents, inverse, clips, schema, reference, config),
          "actual character consumes generated data");
  auto observer = std::make_unique<MotionFeatureObserver>();
  const auto seed = clips[0].poses.Sample(0);
  Require(bool(seed), "explicit initial observed pose");
  auto observed_poses = *seed, manual_observed_poses = *seed;
  double visible_interval = 0;
  float previous_y = seed->at(1).translation.y;
  if (observed)
    Require(observer->Bind(1, parents, clips, *baker),
            "actual character observer source admission");
  if (packet) {
    auto wrong = clips;
    wrong[0].looping = false;
    Require(!baked.BindBaked(2, 77, parents, inverse, wrong, *baker, config) &&
                baked.Generation() == 1 && !baked.LastTick(),
            "changed source packet preserves character admission");
  }
  clips.clear();
  baker.reset();
  PhysicsWorld world;
  Require(world.AddBody({1, {-10000, -1, -10000}, {10000, 0, 10000}, false, false, {}}),
          "supporting floor");
  CharacterController controller;
  CharacterState actor, expected;
  auto step = [&](std::uint64_t tick, double seconds, unsigned index, bool ready = true,
                  double yaw = 0, SimulationVector external = {}) {
    const auto &sample = queries[index % queries.size()];
    PoseQuery query = ready ? PoseQuery{19, sample.features, sample.tags} : PoseQuery{0, {}};
    auto manual_query = query;
    std::optional<MotionFeatureObservation> observation;
    std::unique_ptr<MotionFeatureObserver> staged;
    std::vector<float> manual_features;
    const float y = manual_observed_poses[1].translation.y;
    if (observed && ready) {
      const auto speed = float(sample.tags);
      const std::array trajectory{FeaturePoint{.25F * speed, 0, 0},
                                  FeaturePoint{.5F * speed, 0, 0}};
      staged = observer->Clone();
      observation = staged->Observe(observed_poses, trajectory, tick, visible_interval);
      Require(bool(observation), "actual corrected visible pose query capture");
      query = observation->Query(sample.tags);
      // Independent scalar packer from the separate reference character's visible local pose.
      // Identity rotations/scales and a single child make the global relative position exactly y.
      const float velocity =
          visible_interval == 0 ? 0 : float((double(y) - previous_y) / visible_interval);
      manual_features = {0, 0, 0,           0, y, 0, 0, 0, 0, 0, velocity, 0, .25F * speed,
                         0, 0, .5F * speed, 0, 0};
      Require(observation->features == manual_features,
              "live query differs from scalar feedback oracle");
      manual_query = {19, manual_features, sample.tags};
    }
    auto a = baked.Tick(actor, query, tick, seconds, yaw, world, controller, ready, external);
    auto b =
        manual.Tick(expected, manual_query, tick, seconds, yaw, world, controller, ready, external);
    Require(a && b, "actual baked and analytic character tick");
    Same(*a, *b, actor, expected);
    if (observed && ready) {
      observer = std::move(staged);
      previous_y = y;
      observed_poses = a->animation.pose.joints;
      manual_observed_poses = b->animation.pose.joints;
      visible_interval = seconds;
    }
    return std::move(*a);
  };
  step(1, 0, 0);
  for (unsigned i = 0; i < 2048; ++i) {
    const bool ready = i % 19 != 3;
    const auto old = actor.position;
    const auto time = baked.CurrentTime();
    const double seconds = i % 17 == 0 ? 0 : .0625;
    const double yaw = i % 3 == 0 ? std::numbers::pi / 2 : 0;
    const auto frame = step(i + 2, seconds, i * 5, ready, yaw, {.1, 0, .2});
    if (!ready)
      Require(actor.position == old && baked.CurrentTime() == time &&
                  frame.animation.events.empty(),
              "hold freezes baked matching without query or catch-up");
    else {
      Near(actor.position.x - old.x, frame.world_root_motion.x + .1 * seconds);
      Near(actor.position.z - old.z, frame.world_root_motion.z + .2 * seconds);
    }
  }
  const auto last = baked.LastTick();
  const auto time = baked.CurrentTime();
  const auto saved = actor;
  Require(!baked.Tick(actor, {0, {}}, 3000, .125, 0, world, controller) &&
              actor.position == saved.position && baked.LastTick() == last &&
              baked.CurrentTime() == time,
          "bad query preserves actor and generated playback");
  step(3000, .125, 0);
  const auto valid = actor;
  const auto accepted = baked.LastTick();
  actor.position.x = std::numeric_limits<double>::max();
  const auto invalid = actor;
  PoseQuery motor_query{19, queries[0].features, 1};
  std::optional<MotionFeatureObservation> staged_observation;
  std::unique_ptr<MotionFeatureObserver> failed_stage;
  const auto observed_tick = observer->LastTick();
  if (observed) {
    failed_stage = observer->Clone();
    const std::array trajectory{FeaturePoint{.25F, 0, 0}, FeaturePoint{.5F, 0, 0}};
    staged_observation = failed_stage->Observe(observed_poses, trajectory, 3001, visible_interval);
    Require(bool(staged_observation), "query capture precedes actual fallible motor work");
    motor_query = staged_observation->Query(1);
  }
  Require(!baked.Tick(actor, motor_query, 3001, .25, 0, world, controller, true,
                      {std::numeric_limits<double>::max(), 0, 0}) &&
              actor.position == invalid.position && baked.LastTick() == accepted &&
              observer->LastTick() == observed_tick,
          "real motor overflow refuses without publishing generated selection/clock");
  actor = valid;
  step(3001, .25, 0);
  baked.Reset();
  manual.Reset();
  if (observed) {
    observer->ResetHistory();
    observed_poses = manual_observed_poses = *seed;
    visible_interval = 0;
    previous_y = seed->at(1).translation.y;
  }
  actor = {};
  expected = {};
  step(4000, 0, 0);
  Require(world.AddBody({2, {.4, 0, -1}, {.6, 3, 1}, false, false, {}}), "real blocking wall");
  const auto hit = step(4001, .5, 0);
  Require(hit.world_root_motion.x > 0 && hit.movement.actual_motion.x < hit.world_root_motion.x,
          "real collision shortens generated root request");
  Require(world.RemoveBody(2), "remove blocker");
  const auto start = actor.position;
  const auto resumed = step(4002, .125, 0);
  Near(actor.position.x - start.x, resumed.world_root_motion.x);
  std::cout
      << (observed ? "MOTION_FEATURE_OBSERVER_CHARACTER "
          : packet ? "MOTION_FEATURE_PACKET_CHARACTER "
                   : "MOTION_FEATURE_CHARACTER ")
      << "analytic_table=1 matching=1 replay2048=1 actual_motor=1 "
         "root_once=1 "
         "events=1 history=1 streaming_hold=1 collision=1 no_error_replay=1 source_lifetime=1 "
         "query_rollback=1 motor_rollback=1 same_tick=1";
  if (observed)
    std::cout << " observed_feedback=1 staged_query_rollback=1";
  std::cout << '\n';
}
} // namespace
int main(int argc, char **argv) {
  try {
    const std::string_view mode = argc > 1 ? argv[1] : "bake";
    Run(mode == "packet" || mode == "observer", mode == "observer");
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
