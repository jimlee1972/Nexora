#include "Nexora/MotionMatching/MotionFeatureBaker.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string_view>
using namespace nexora;
using namespace nexora::animation;
namespace {
void Require(bool ok, const char *message) {
  if (!ok)
    throw std::runtime_error(message);
}
void Near(double actual, double expected) {
  Require(std::isfinite(actual) && std::abs(actual - expected) < 4e-4 * (1 + std::abs(expected)),
          "observed query differs from independent hierarchy/velocity oracle");
}
std::vector<JointPose> Pose(float t) {
  std::vector<JointPose> p(3);
  p[0].translation = {100 + 19 * t, 37, -2};
  p[0].rotation = {0, 0, .707106781F, .707106781F};
  p[0].scale = {2, 3, 4};
  p[1].translation = {t, 1, 0};
  p[1].scale = {2, 1, 1};
  p[2].translation = {1, t, .5F};
  return p;
}
const std::array<std::int32_t, 3> Parents{-1, 0, 1};
MotionMatchingClip Clip() {
  MotionMatchingClip clip;
  clip.id = 9;
  clip.looping = false;
  auto poses = Pose(0), last = Pose(1);
  poses.insert(poses.end(), last.begin(), last.end());
  Require(clip.poses.Build(3, poses) && clip.root_translation.BuildFromPoseStorage(1, clip.poses),
          "observer compressed source");
  return clip;
}
MotionFeatureBaker Bake(std::span<const MotionMatchingClip> clips) {
  MotionFeatureBaker baker;
  Require(baker.Build(Parents, clips, {{0, 2, 1}, {.25F}, .125F}, {7, std::vector<float>(21, 1)}),
          "observer feature source");
  return baker;
}
// Scalar hierarchy: root Rz90*S(2,3,4); parent T(t,1,0)*S(2,1,1); leaf T(1,t,.5).
// Selected order0,2,1. Root translation is independently removed before temporal differences.
std::array<double, 9> Positions(float t) {
  return {0, 0, 0, -3 * (1 + double(t)), 2 * (2 + double(t)), 2, -3, 2 * double(t), 0};
}
void Check(const MotionFeatureObservation &frame, float now, float old, double seconds,
           FeaturePoint trajectory) {
  Require(frame.schema_version == 7 && frame.features.size() == 21, "observation schema/layout");
  const auto current = Positions(now), previous = Positions(old);
  for (unsigned i = 0; i < 9; ++i) {
    Near(frame.features[i], current[i]);
    Near(frame.features[9 + i], seconds == 0 ? 0 : (current[i] - previous[i]) / seconds);
  }
  Near(frame.features[18], trajectory.x);
  Near(frame.features[19], trajectory.y);
  Near(frame.features[20], trajectory.z);
}
void Model() {
  std::array clips{Clip()};
  auto baker = Bake(clips);
  const auto packet = baker.Encode();
  MotionFeatureBaker loaded;
  Require(packet && loaded.Load(*packet), "loaded feature source");
  auto observer = std::make_unique<MotionFeatureObserver>();
  Require(!observer->Generation() && !observer->Layout() && !observer->LastTick() &&
              !observer->HasObservation() && observer->Clone()->Generation() == 0,
          "unbound observer snapshot");
  Require(observer->Bind(1, Parents, clips, loaded) &&
              observer->Layout()->joints == std::vector<std::uint32_t>{0, 2, 1},
          "loaded source-matched observer metadata");
  clips = {};
  baker = {};
  loaded = {};
  const std::array trajectory{FeaturePoint{.25F, -.125F, .5F}};
  auto first = observer->Observe(Pose(0), trajectory, 1, 0);
  Require(first && first->generation == 1 && first->tick == 1 && observer->HasObservation(),
          "zero-time observation bootstrap after source teardown");
  Check(*first, 0, 0, 0, trajectory[0]);
  const auto query = first->Query(8, 2);
  Require(query.features.data() == first->features.data() && query.schema_version == 7 &&
              query.required_tags == 8 && query.forbidden_tags == 2,
          "explicit output query view");
  float old = 0;
  for (unsigned i = 0; i < 1024; ++i) {
    const float t = float(i % 31) / 16;
    const double dt = i % 17 == 0 ? 0 : i % 3 == 0 ? 1 : i % 2 == 0 ? .125 : .25;
    auto observation = observer->Observe(Pose(t), trajectory, i + 2, dt);
    Require(bool(observation), "varied-cadence live observation");
    Check(*observation, t, old, dt, trajectory[0]);
    old = t;
  }
  auto clone = observer->Clone();
  const auto a = clone->Observe(Pose(.75F), trajectory, 2000, .25);
  const auto b = observer->Observe(Pose(.75F), trajectory, 2000, .25);
  Require(a && b && a->features == b->features && clone->LastTick() == observer->LastTick(),
          "independent cloned temporal baseline");
  clone->ResetHistory();
  Require(!clone->HasObservation() && observer->HasObservation() && clone->LastTick() == 2000,
          "clone reset never rewinds tick or mutates original");
  Require(!clone->Observe(Pose(0), trajectory, 2001, .125) &&
              !clone->Observe(Pose(0), trajectory, 2000, 0),
          "reset needs fresh zero bootstrap");
  const auto rebound = clone->Observe(Pose(1), trajectory, 2001, 0);
  Require(bool(rebound), "reset bootstrap");
  Check(*rebound, 1, 1, 0, trajectory[0]);
  observer.reset();
  clone.reset();
  Check(*first, 0, 0, 0, trajectory[0]);
  Require(query.features.data() == first->features.data(), "frame/view survives observer teardown");
  std::cout << "MOTION_FEATURE_OBSERVER hierarchy=1 scale_rotation=1 root_origin=1 cadence1024=1 "
               "bootstrap=1 zero_time=1 query_view=1 ownership=1 clone=1 reset_tick=1\n";
}
void Limits() {
  std::array clips{Clip()};
  auto baker = Bake(clips);
  MotionFeatureObserver observer;
  const std::array trajectory{FeaturePoint{.25F, 0, 0}};
  Require(!observer.Observe(Pose(0), trajectory, 1, 0) &&
              !observer.Bind(0, Parents, clips, baker) && observer.Bind(1, Parents, clips, baker),
          "unbound/generation admission");
  const auto layout = observer.Layout();
  Require(!observer.Observe(Pose(0), trajectory, 1, .125) && !observer.LastTick() &&
              !observer.HasObservation(),
          "first observation cannot invent elapsed pose history");
  Require(bool(observer.Observe(Pose(0), trajectory, 1, 0)), "limit initial capture");
  auto wrong = clips;
  wrong[0].looping = true;
  MotionFeatureBaker empty;
  Require(!observer.Bind(1, Parents, clips, baker) && !observer.Bind(2, Parents, wrong, baker) &&
              !observer.Bind(2, Parents, clips, empty) && observer.Layout() == layout &&
              observer.Generation() == 1 && observer.HasObservation(),
          "failed bind retains layout pointer/history/generation");
  auto reference = observer.Clone();
  for (const double seconds : {-1., 1e-7, 1.001, std::numeric_limits<double>::infinity(),
                               std::numeric_limits<double>::quiet_NaN()})
    Require(!observer.Observe(Pose(1), trajectory, 2, seconds), "invalid observation interval");
  Require(!observer.Observe(Pose(1), trajectory, 1, 0) &&
              !observer.Observe(std::span<const JointPose>{}, trajectory, 2, .125) &&
              !observer.Observe(Pose(1), {}, 2, .125),
          "tick/pose/trajectory dimensions");
  auto bad_pose = Pose(1);
  bad_pose[0].translation.x = std::numeric_limits<float>::quiet_NaN();
  Require(!observer.Observe(bad_pose, trajectory, 2, .125), "root validation before in-place lock");
  bad_pose = Pose(1);
  bad_pose[1].scale.x = 0;
  Require(!observer.Observe(bad_pose, trajectory, 2, .125), "invalid local TRS");
  bad_pose = Pose(1);
  bad_pose[1].scale.x = std::numeric_limits<float>::max();
  bad_pose[2].translation.x = std::numeric_limits<float>::max();
  Require(!observer.Observe(bad_pose, trajectory, 2, .125), "actual palette overflow");
  const std::array bad_trajectory{FeaturePoint{std::numeric_limits<float>::infinity(), 0, 0}};
  Require(!observer.Observe(Pose(1), bad_trajectory, 2, .125), "finite desired offsets");
  const auto a = observer.Observe(Pose(1), trajectory, 2, .125),
             b = reference->Observe(Pose(1), trajectory, 2, .125);
  Require(a && b && a->features == b->features && observer.LastTick() == 2,
          "all refusals preserve baseline and same-tick retry");
  Require(observer.Bind(2, Parents, clips, baker) && !observer.HasObservation() &&
              observer.LastTick() == 2 && !observer.Observe(Pose(1), trajectory, 2, 0) &&
              !observer.Observe(Pose(1), trajectory, 3, .125),
          "new generation replaces metadata/history but keeps accepted capture fence");
  const auto rebound = observer.Observe(Pose(1), trajectory, 3, 0);
  Require(rebound && rebound->generation == 2, "new generation zero-time bootstrap");
  std::vector<std::int32_t> parents(512, 0);
  parents[0] = -1;
  std::array<MotionMatchingClip, 1> maximum;
  maximum[0].id = 1;
  std::vector<JointPose> poses(512);
  Require(maximum[0].poses.Build(512, poses) &&
              maximum[0].root_translation.BuildFromPoseStorage(1, maximum[0].poses),
          "maximum observed rig source");
  MotionFeatureLayout full;
  full.joints.clear();
  full.trajectory_seconds.clear();
  for (unsigned i = 0; i < 32; ++i)
    full.joints.push_back(i);
  for (unsigned i = 0; i < 16; ++i)
    full.trajectory_seconds.push_back(float(i + 1) / 4);
  Require(baker.Build(parents, maximum, full, {8, std::vector<float>(240, 1)}) &&
              observer.Bind(3, parents, maximum, baker),
          "512rig/32selected/16horizons metadata");
  const std::vector<FeaturePoint> offsets(16, {.5F, 0, 0});
  const auto sample = observer.Observe(poses, offsets, 4, 0);
  Require(sample && sample->features.size() == 240 && sample->schema_version == 8 &&
              bool(observer.Observe(poses, offsets, 5, 1e-6)) &&
              bool(observer.Observe(poses, offsets, 6, 1)),
          "maximum and exact interval endpoints");
  std::cout << "MOTION_FEATURE_OBSERVER_LIMITS rig512=1 joints32=1 horizons16=1 features240=1 "
               "source_generation=1 intervals=1 malformed=1 overflow=1 rollback=1 same_tick=1\n";
}
} // namespace
int main(int argc, char **argv) {
  try {
    if (argc > 1 && std::string_view(argv[1]) == "limits")
      Limits();
    else
      Model();
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
