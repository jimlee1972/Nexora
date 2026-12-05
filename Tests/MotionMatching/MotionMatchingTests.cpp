#include "Nexora/MotionMatching/MotionMatching.h"
#if defined(NEXORA_MOTION_MATCHING_TEST_MOTOR)
#include "Nexora/Runtime/GameplaySimulation.h"
#include "Nexora/Runtime/Presentation.h"
#endif
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

using namespace nexora;
using namespace nexora::animation;
namespace {
void Require(bool condition, const char *message) {
  if (!condition)
    throw std::runtime_error(message);
}
void Near(double actual, double expected, const char *message, double tolerance = 3e-4) {
  Require(std::abs(actual - expected) <= tolerance, message);
}
bool Zero(math::Vector3 v) { return v.x == 0 && v.y == 0 && v.z == 0; }
struct Fixture {
  std::vector<std::int32_t> parents{-1, 0};
  std::vector<math::Matrix4> inverse{2};
  std::vector<MotionMatchingClip> clips;
  PoseSearchSchema schema{1, {1, .25F}};
  std::vector<PoseSample> samples;
  Fixture(bool constant = false) {
    inverse[1](1, 3) = -1;
    for (std::uint64_t id = 1; id <= 3; ++id) {
      const float base = id == 1 ? 1.F : id == 2 ? 10.F : 20.F;
      std::vector<JointPose> poses(4);
      poses[0].translation = {5, 0, 0};
      poses[2].translation = {99, 0, 0};
      poses[1].translation = {0, base, 0};
      poses[3].translation = {0, constant ? base : base + 2, 0};
      MotionMatchingClip clip;
      clip.id = id;
      clip.looping = id != 3;
      Require(clip.poses.Build(2, poses), "real compressed clip");
      const math::Vector3 delta = id == 1   ? math::Vector3{2, 0, 0}
                                  : id == 2 ? math::Vector3{0, 0, 3}
                                            : math::Vector3{4, 0, 0};
      const std::vector<RootTranslationKey> keys{{0, {5, 0, 0}},
                                                 {1, {5 + delta.x, delta.y, delta.z}}};
      Require(clip.root_translation.Build(1, keys), "authored nonzero-origin root track");
      clips.push_back(std::move(clip));
      const float feature = id == 1 ? 0.F : id == 2 ? 10.F : 20.F;
      samples.push_back({id, 0, 1ULL << (id - 1), {feature, 0}});
      samples.push_back({id, .5F, 1ULL << (id - 1), {feature + 1, 0}});
      if (id == 3)
        samples.push_back({id, 1, 4, {feature + 2, 0}});
    }
  }
  bool Bind(MotionMatchingRuntime &r, MotionMatchingConfig config = {},
            std::uint64_t generation = 1) const {
    return r.Bind(generation, 7, parents, inverse, clips, schema, samples, config);
  }
};
MotionMatchingConfig Immediate(double transition = 0) {
  MotionMatchingConfig c;
  c.search_interval_seconds = 0;
  c.minimum_hold_seconds = 0;
  c.minimum_cost_improvement = 0;
  c.transition_seconds = transition;
  return c;
}
std::array<float, 2> Q(float x) { return {x, 0}; }
MotionMatchingFrame Step(MotionMatchingRuntime &r, float feature, std::uint64_t tick,
                         double seconds, std::uint64_t required = 0, std::uint64_t forbidden = 0) {
  auto values = Q(feature);
  auto result = r.Update({1, values, required, forbidden}, tick, seconds);
  Require(result.has_value(), "accepted motion matching sample");
  return std::move(*result);
}
void PlaybackAndRoot() {
  Fixture fixture;
  MotionMatchingRuntime runtime;
  Require(fixture.Bind(runtime, Immediate()), "bind owned assets");
  const auto q = Q(0);
  Require(!runtime.Update({1, q}, 0, .1) && !runtime.LastTick(),
          "bootstrap cannot discard displacement");
  auto frame = Step(runtime, 0, 0, 0);
  Require(frame.clip == 1 && frame.searched && frame.switched && frame.generation == 1,
          "first exact pose selected");
  Near(frame.pose.joints[1].translation.y, 1, "first real compressed child");
  Near(frame.pose.skinning_matrices[1][7], 0, "bind palette identity");
  const auto identity = frame.database_fingerprint;
  fixture.clips.clear();
  fixture.samples.clear();
  fixture.schema.weights[0] = 0;
  auto saved = frame;
  frame = Step(runtime, 0, 1, .25);
  Near(frame.clip_time, .25, "authoritative phase");
  Near(frame.clip_displacement.x, .5, "root interval");
  Near(frame.pose.joints[1].translation.y, 1.5, "fractional compressed sample");
  Require(frame.database_fingerprint == identity && saved.pose.joints[1].translation.y == 1,
          "assets and returned frames own storage");
  auto b = Step(runtime, 0, 2, .5), c = Step(runtime, 0, 3, .5);
  Near(b.clip_displacement.x + c.clip_displacement.x + frame.clip_displacement.x, 2.5,
       "loop delta independent of nonzero origin");
  Near(c.clip_time, .25, "loop seam phase");
  Near(c.pose.joints[1].translation.y, 1.5, "loop pose");
  frame = Step(runtime, 10, 4, .1);
  Require(frame.clip == 2 && frame.switched, "query changes actual playback");
  Near(frame.clip_displacement.x, 0, "switch adds no absolute old/new origin jump");
  Near(frame.clip_displacement.z, .3, "new clip-only interval");
  Near(frame.pose.joints[1].translation.y, 10.2, "new real compressed pose");
  Require(Zero(frame.pose.root_motion) && Zero(frame.pose.joints[0].translation),
          "in-place palette and separate root authority");
  frame = Step(runtime, 22, 5, 0, 4);
  Require(frame.clip == 3, "tag forces nonloop clip");
  Near(frame.clip_time, 1, "last nonloop key admitted");
  frame = Step(runtime, 22, 6, 1, 4);
  Near(frame.clip_time, 1, "nonloop endpoint held");
  Near(frame.clip_displacement.x, 0, "no repeated end root displacement");
}
void PolicyCadenceAndConstraints() {
  Fixture fixture;
  MotionMatchingConfig config = Immediate();
  config.search_interval_seconds = .5;
  config.minimum_hold_seconds = 1;
  config.minimum_cost_improvement = 1;
  MotionMatchingRuntime r;
  Require(fixture.Bind(r, config), "cadence bind");
  Step(r, 0, 0, 0);
  auto a = Step(r, 10, 1, .2), b = Step(r, 10, 2, .3), c = Step(r, 10, 3, .4);
  Require(!a.searched && !b.searched && c.searched && c.clip == 1 && !c.switched,
          "search cadence and minimum hold are independent");
  a = Step(r, 10, 4, .2);
  b = Step(r, 10, 5, 0);
  Require(!a.searched && b.searched && b.switched && b.clip == 2,
          "hold expires without clock rewind");
  r.Reset();
  Step(r, 0, 6, 0);
  a = Step(r, 10, 7, 0, 2);
  Require(a.clip == 2 && a.searched && a.switched, "tag change bypasses cadence and hold");
  auto q = Q(10);
  Require(!r.Update({1, q, 8, 0}, 8, .1) && r.LastTick() == 7 && r.CurrentTime() == 0,
          "no eligible match preserves state and tick");
  a = Step(r, 10, 8, .1, 2);
  Require(a.clip == 2, "same tick corrected demand can retry");
  MotionMatchingRuntime high, low;
  auto h = Immediate();
  h.minimum_cost_improvement = 10;
  auto l = h;
  l.minimum_cost_improvement = 8;
  Require(fixture.Bind(high, h) && fixture.Bind(low, l), "improvement thresholds");
  Step(high, 10, 0, 0);
  Step(low, 10, 0, 0);
  Require(Step(high, 5, 1, 0).clip == 2 && Step(low, 5, 1, 0).clip == 1,
          "independent squared costs25 versus16 obey strict improvement gate");
  MotionMatchingRuntime tie;
  std::reverse(fixture.clips.begin(), fixture.clips.end());
  std::reverse(fixture.samples.begin(), fixture.samples.end());
  Require(fixture.Bind(tie, Immediate()), "unordered asset admission");
  auto equal = Step(tie, 5.5F, 0, 0);
  Require(equal.clip == 1 && equal.feature_sample_time == .5 && equal.squared_distance == 20.25,
          "canonical clip/time tie independent of input order");
}
void InertiaAndInterruption() {
  Fixture f(true);
  MotionMatchingRuntime r;
  Require(f.Bind(r, Immediate(.25)), "inertial matcher");
  Step(r, 0, 0, 0);
  Step(r, 0, 1, .1);
  auto start = Step(r, 10, 2, 0);
  Near(start.pose.joints[1].translation.y, 1, "switch starts at visible outgoing pose");
  auto middle = Step(r, 10, 3, .125);
  // Independent quintic A(.5)=.5 with zero residual velocity for constant poses.
  Near(middle.pose.joints[1].translation.y, 5.5, "independent midpoint inertial polynomial");
  Near(middle.pose.skinning_matrices[1][7], 4.5, "corrected pose drives actual palette");
  Near(middle.clip_displacement.z, .375, "visual correction does not blend root authority");
  auto interrupted = Step(r, 0, 4, 0);
  Near(interrupted.pose.joints[1].translation.y, 5.5,
       "interrupted transition uses current visible pose");
  auto end = Step(r, 0, 5, .25);
  Near(end.pose.joints[1].translation.y, 1,
       "history-aware interrupted correction reaches target deadline");
  Near(end.clip_displacement.x, .5, "interrupted clip advances its own root interval");
  r.Reset();
  auto reset = Step(r, 10, 6, 0);
  Near(reset.pose.joints[1].translation.y, 10, "reset drops correction/history");
  Near(reset.clip_displacement.z, 0, "reset bootstrap cannot teleport actor");
}
void FailureAndGenerations() {
  Fixture f;
  MotionMatchingRuntime r;
  Require(f.Bind(r, Immediate()), "transaction owner");
  Step(r, 0, 10, 0);
  Step(r, 0, 11, .1);
  auto q = Q(0);
  const double time = r.CurrentTime();
  Require(!r.Update({1, q}, 11, .1) && !r.Update({1, q}, 10, .1) && !r.Update({2, q}, 12, .1) &&
              !r.Update({1, q, 1, 1}, 12, .1) && !r.Update({1, q}, 12, -1) &&
              !r.Update({1, q}, 12, std::numeric_limits<double>::infinity()) &&
              !r.Update({1, q}, 12, 1.1),
          "tick/schema/constraint/time rejection");
  auto invalid = q;
  invalid[0] = std::numeric_limits<float>::quiet_NaN();
  Require(!r.Update({1, invalid}, 12, .1) && r.LastTick() == 11 && r.CurrentTime() == time,
          "invalid query preserves playback");
  Require(!f.Bind(r, Immediate(), 1), "strict model generation");
  auto bad = f.samples;
  bad[0].clip = 99;
  Require(!r.Bind(2, 7, f.parents, f.inverse, f.clips, f.schema, bad, Immediate()) &&
              r.Generation() == 1,
          "missing clip reference preserves live model");
  bad = f.samples;
  bad[0].time = 1;
  Require(!r.Bind(2, 7, f.parents, f.inverse, f.clips, f.schema, bad, Immediate()),
          "loop endpoint cannot alias zero sample");
  auto duplicate = f.clips;
  duplicate.push_back(duplicate[0]);
  Require(!r.Bind(2, 7, f.parents, f.inverse, duplicate, f.schema, f.samples, Immediate()),
          "duplicate clip ID rejected");
  auto wrong = f.clips;
  wrong[0].poses = {};
  Require(!r.Bind(2, 7, f.parents, f.inverse, wrong, f.schema, f.samples, Immediate()),
          "unbound pose rejected");
  auto config = Immediate();
  config.transition_seconds = 1e-8;
  Require(!f.Bind(r, config, 2), "invalid inertial duration refused transactionally");
  Require(Step(r, 0, 12, .1).clip == 1, "live binding remains usable after failed replacements");
  r.Reset();
  Require(!r.Update({1, q}, 12, 0) && !r.Update({1, q}, 13, .1),
          "reset preserves accepted tick and requires bootstrap");
  Require(f.Bind(r, Immediate(), 2) && !r.Update({1, q}, 12, 0),
          "rebind also preserves tick guard");
  Require(Step(r, 10, 13, 0).generation == 2, "new binding bootstraps independently");
  MotionMatchingRuntime independent;
  Require(f.Bind(independent, Immediate()), "independent owner");
  Require(Step(independent, 0, 0, 0).clip == 1 && r.CurrentClip() == 2,
          "owner clocks/selections do not leak");
  // Real matrix overflow after an admitted clip switch must preserve prior playback/history.
  Fixture extreme;
  extreme.inverse[1](1, 1) = std::numeric_limits<float>::max();
  for (auto &clip : extreme.clips) {
    std::vector<JointPose> poses(4);
    poses[1].scale.y = poses[3].scale.y = clip.id == 1 ? 1.F : 2.F;
    Require(clip.poses.Build(2, poses), "overflow fixture compressed pose");
  }
  MotionMatchingRuntime overflow;
  Require(extreme.Bind(overflow, Immediate()), "finite affine inverse admitted");
  Step(overflow, 0, 0, 0);
  auto other = Q(10);
  Require(!overflow.Update({1, other}, 1, .1) && overflow.CurrentClip() == 1 &&
              overflow.LastTick() == 0,
          "matrix overflow cannot publish candidate selection/time");
  Require(Step(overflow, 0, 1, .1).clip == 1, "same tick recovers without corrupting visual state");
}
#if defined(NEXORA_MOTION_MATCHING_TEST_MOTOR)
void MotorReference() {
  using namespace nexora::runtime;
  Fixture f;
  MotionMatchingRuntime r;
  Require(f.Bind(r, Immediate(.15)), "motor matcher binding");
  PhysicsWorld world;
  Require(world.AddBody({1, {-100, -1, -100}, {100, 0, 100}, false, false, {}}), "actual floor");
  Require(world.AddBody({2, {.8, 0, -10}, {1, 3, 10}, false, false, {}}), "actual blocking wall");
  StandardCharacterMotor motor;
  CharacterController controller;
  CharacterState actor;
  presentation::SkinningPalette palette;
  Step(r, 0, 0, 0);
  double requested = 0;
  for (std::uint64_t tick = 1; tick <= 12; ++tick) {
    const auto frame = Step(r, 0, tick, .1);
    Require(actor.position.x < .8 && Zero(frame.pose.root_motion),
            "pose alone has no transform authority");
    Require(palette.Upload(frame.pose.skinning_matrices) && palette.MatrixCount() == 2,
            "actual Runtime palette consumer");
    auto delta = frame.clip_displacement;
    requested += delta.x;
    const auto result =
        motor.TickRootMotion(actor, {delta.x, delta.y, delta.z}, {}, .1, world, controller);
    Require(result.has_value(), "real motor consumes explicit clip delta");
    Require(actor.position.y == 0 && actor.position.x < .8 &&
                actor.ground == CharacterGroundState::OnGround,
            "collision/floor remain authoritative");
  }
  Near(requested, 2.4, "one interval per accepted tick across loops");
  Require(actor.position.x > 0 && actor.position.x < requested,
          "wall shortens actual motion without warp catch-up");
  const auto blocked = actor.position;
  Require(!r.Update({1, Q(0)}, 12, .1) && actor.position == blocked,
          "duplicate owner tick yields no second motor packet");
  auto turn = Step(r, 10, 13, .1);
  auto delta = turn.clip_displacement;
  Require(motor.TickRootMotion(actor, {delta.x, delta.y, delta.z}, {}, .1, world, controller)
              .has_value(),
          "new selected clip motor interval");
  Near(actor.position.x, blocked.x, "clip switch cannot replay rejected old root distance");
  Near(actor.position.z, .3, "new selected clip follows new motion axis");
}
#endif
} // namespace
int main(int argc, char **argv) {
  try {
#if defined(NEXORA_MOTION_MATCHING_TEST_MOTOR)
    if (argc == 2 && std::string(argv[1]) == "--motor") {
      MotorReference();
      return 0;
    }
#else
    (void)argv;
#endif
    Require(argc == 1, "unknown test arguments");
    PlaybackAndRoot();
    PolicyCadenceAndConstraints();
    InertiaAndInterruption();
    FailureAndGenerations();
    return 0;
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
