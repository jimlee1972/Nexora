#include "Nexora/MotionMatching/MotionFeatureBaker.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <utility>
using namespace nexora;
using namespace nexora::animation;
namespace {
void Require(bool ok, const char *message) {
  if (!ok)
    throw std::runtime_error(message);
}
void Near(float actual, double expected) {
  Require(std::isfinite(actual) && std::abs(actual - expected) <= 2e-4 * (1 + std::abs(expected)),
          "baked feature differs from independent hierarchical/trajectory reference");
}
MotionMatchingClip Clip(std::uint64_t id, bool looping, unsigned frames = 5, unsigned joints = 4,
                        double duration = 1) {
  MotionMatchingClip clip;
  clip.id = id;
  clip.looping = looping;
  std::vector<JointPose> poses(std::size_t(frames) * joints);
  for (unsigned f = 0; f < frames; ++f) {
    const float t = float(f) / float(std::max(1U, frames - 1));
    auto &root = poses[std::size_t(f) * joints];
    root.translation = {100 + float(id) * t, 0, 2};
    if (joints == 4) {
      root.rotation = {0, 0, .707106781F, .707106781F};
      root.scale = {2, 3, 4};
      poses[f * joints + 1].translation = {t, 2 * t, 1};
      poses[f * joints + 1].scale = {2, 1, 1};
      poses[f * joints + 2].translation = {1, t, 0};
      poses[f * joints + 3].translation = {0, 1, 2 * t};
    }
  }
  Require(clip.poses.Build(joints, poses) &&
              clip.root_translation.BuildFromPoseStorage(duration, clip.poses),
          "real compressed clip and extracted root curve");
  return clip;
}
const std::array<std::int32_t, 4> Parents{-1, 0, 1, 0};
MotionFeatureLayout Layout() { return {{0, 2, 3}, {.125F, .375F}, .125F}; }
PoseSearchSchema Schema(const MotionFeatureLayout &l) {
  return {9, std::vector<float>(l.joints.size() * 6 + l.trajectory_seconds.size() * 3, 1)};
}
// Independent NPS1 translation channel decode, without using the sampler/baker to derive expected
// data.
double Channel(const AnimationPoseStorage &poses, unsigned frame, unsigned joint, unsigned axis) {
  auto word = [&](std::size_t offset, unsigned count) {
    std::uint32_t v = 0;
    for (unsigned i = 0; i < count; ++i)
      v |= std::uint32_t(poses.Bytes()[offset + i]) << (8 * i);
    return v;
  };
  const auto bounds = 16 + joint * 48;
  const double a = std::bit_cast<float>(word(bounds + axis * 4, 4));
  const double b = std::bit_cast<float>(word(bounds + (6 + axis) * 4, 4));
  const auto offset = 16 + poses.JointCount() * 48 +
                      (std::size_t(frame) * poses.JointCount() + joint) * 20 + axis * 2;
  return float(std::lerp(a, b, double(word(offset, 2)) / 65535));
}
double At(const MotionMatchingClip &clip, double time, unsigned joint, unsigned axis) {
  const double duration = clip.root_translation.Duration();
  const double cycle = clip.looping ? std::floor(time / duration) : 0;
  const double phase = clip.looping ? time - cycle * duration : std::clamp(time, 0.0, duration);
  const double f = phase / duration * (clip.poses.FrameCount() - 1);
  const auto left = unsigned(std::floor(f)),
             right = std::min(left + 1, clip.poses.FrameCount() - 1);
  return std::lerp(Channel(clip.poses, left, joint, axis), Channel(clip.poses, right, joint, axis),
                   f - left);
}
double Root(const MotionMatchingClip &clip, double time) {
  const double cycle = clip.looping ? std::floor(time / clip.root_translation.Duration()) : 0;
  return At(clip, time, 0, 0) + cycle * (Channel(clip.poses, clip.poses.FrameCount() - 1, 0, 0) -
                                         Channel(clip.poses, 0, 0, 0));
}
std::array<double, 9> Positions(double t) {
  // Root Rz(90)*S(2,3,4), parent translation(t,2t,1), parent scale(2,1,1), child(1,t,0).
  return {0, 0, 0, -9 * t, 2 * t + 4, 4, -3, 0, 8 * t};
}
void Model() {
  std::vector<MotionMatchingClip> clips{Clip(7, true), Clip(3, false)};
  const std::array<std::uint64_t, 2> tags{4, 8};
  auto layout = Layout();
  auto schema = Schema(layout);
  MotionFeatureBaker baker;
  Require(baker.Build(Parents, clips, layout, schema, tags) && baker.Samples().size() == 9 &&
              baker.JointEvaluations() == 72,
          "loop endpoint excluded and nonloop endpoint retained");
  for (const auto &sample : baker.Samples()) {
    const auto &clip = sample.clip == 7 ? clips[0] : clips[1];
    const auto now = Positions(At(clip, sample.time, 1, 0));
    const auto old = Positions(At(clip, double(sample.time) - .125, 1, 0));
    for (unsigned i = 0; i < 9; ++i) {
      Near(sample.features[i], now[i]);
      Near(sample.features[9 + i], (now[i] - old[i]) / .125);
    }
    for (unsigned h = 0; h < 2; ++h) {
      const double end = clip.looping
                             ? double(sample.time) + layout.trajectory_seconds[h]
                             : std::min(double(sample.time) + layout.trajectory_seconds[h], 1.0);
      Near(sample.features[18 + h * 3], Root(clip, end) - Root(clip, sample.time));
      Near(sample.features[19 + h * 3], 0);
      Near(sample.features[20 + h * 3], 0);
    }
    Require(sample.tags == (sample.clip == 7 ? 4U : 8U), "clip tags preserve their input identity");
  }
  MotionFeatureBaker ordered;
  std::reverse(clips.begin(), clips.end());
  const std::array<std::uint64_t, 2> reversed{8, 4};
  Require(ordered.Build(Parents, clips, layout, schema, reversed) &&
              ordered.Fingerprint() == baker.Fingerprint() &&
              std::ranges::equal(ordered.Samples(), baker.Samples()),
          "canonical input-order independence");
  PoseDatabase database;
  Require(database.Build(*baker.Schema(), baker.Samples()),
          "baked data feeds existing real database");
  const auto &sample = baker.Samples()[6];
  const auto found = database.Search({9, sample.features, sample.tags});
  Require(found && found->clip == sample.clip && found->time == sample.time &&
              found->squared_distance == 0,
          "actual weighted matching with generated features and tags");
  const std::array<FeaturePoint, 3> now{{{100, 200, 300}, {103, 204, 305}, {99, 202, 303}}};
  const std::array<FeaturePoint, 3> old{
      {{1000, 2000, 3000}, {1002, 2003, 3004}, {998, 2001, 3002}}};
  const std::array<FeaturePoint, 2> trajectory{{{.25F, 0, .5F}, {.75F, 0, 1.5F}}};
  const auto query = baker.ExtractQueryFeatures(now, old, .125F, trajectory);
  Require(query && query->size() == 24, "owned query features in the same layout");
  const std::array<float, 24> expected{0, 0, 0, 3, 4, 5, -1,   2, 3,   0,    0, 0,
                                       8, 8, 8, 8, 8, 8, .25F, 0, .5F, .75F, 0, 1.5F};
  Require(std::ranges::equal(*query, expected),
          "each observation root origin removed before velocity");
  auto badTrajectory = trajectory;
  badTrajectory[0].x = std::numeric_limits<float>::infinity();
  Require(!baker.ExtractQueryFeatures(now, old, .125F, badTrajectory) &&
              !baker.ExtractQueryFeatures(now, old, 0, trajectory),
          "invalid observations refuse");
  const auto fingerprint = baker.Fingerprint();
  clips.clear();
  layout.joints.clear();
  schema.weights.clear();
  Require(baker.Fingerprint() == fingerprint && baker.Layout()->joints.size() == 3 &&
              baker.Schema()->weights.size() == 24 && baker.Samples().size() == 9,
          "owns all output metadata/data");
  std::array<std::int32_t, 1> root{-1};
  auto single = Clip(1, false, 1, 1);
  MotionFeatureLayout simple{{0}, {.25F}, .125F};
  Require(ordered.Build(root, std::span(&single, 1), simple, Schema(simple)) &&
              ordered.Samples().size() == 1,
          "single-frame stationary clip has one real record");
  for (float value : ordered.Samples()[0].features)
    Near(value, 0);
  auto endpoint = Clip(2, false, 5, 1, 1.00000006);
  Require(ordered.Build(root, std::span(&endpoint, 1), simple, Schema(simple)),
          "non-f32 exact duration");
  const auto time = ordered.Samples().back().time;
  Require(time <= endpoint.root_translation.Duration() && time == 1.F,
          "endpoint rounds toward admissible time");
  MotionMatchingRuntime runtime;
  const std::array<math::Matrix4, 1> inverse{};
  Require(runtime.Bind(1, 1, root, inverse, std::span(&endpoint, 1), *ordered.Schema(),
                       ordered.Samples()),
          "all generated float-time records admitted by actual playback");
  std::cout << "MOTION_FEATURE_BAKE analytic=1 hierarchy=1 query_origin=1 float_time=1 canonical=1 "
               "ownership=1 tags=1 loops=1 nonloops=1 one_frame=1\n";
}
void Limits() {
  const auto layout = Layout();
  const auto schema = Schema(layout);
  const std::array clips{Clip(7, true)};
  MotionFeatureBaker baker;
  Require(baker.Build(Parents, clips, layout, schema), "live data before refusals");
  const auto fingerprint = baker.Fingerprint();
  const auto pointer = baker.Samples().data();
  auto unchanged = [&] {
    Require(baker.Fingerprint() == fingerprint && baker.Samples().data() == pointer,
            "refusal preserves exact old data/views");
  };
  for (unsigned test = 0; test < 12; ++test) {
    auto l = layout;
    auto s = schema;
    if (test == 0)
      l.joints = {1};
    if (test == 1)
      l.joints = {0, 2, 2};
    if (test == 2)
      l.joints = {0, 99, 3};
    if (test == 3)
      l.derivative_seconds = 0;
    if (test == 4)
      l.derivative_seconds = std::numeric_limits<float>::quiet_NaN();
    if (test == 5)
      l.trajectory_seconds = {.25F, .125F};
    if (test == 6)
      l.trajectory_seconds = {0, .5F};
    if (test == 7)
      l.trajectory_seconds = {.25F, 61};
    if (test == 8)
      s.version = 0;
    if (test == 9)
      s.weights.assign(s.weights.size(), 0);
    if (test == 10)
      s.weights[0] = -1;
    if (test == 11)
      s.weights.pop_back();
    Require(!baker.Build(Parents, clips, l, s), "invalid layout/schema refuses");
    unchanged();
  }
  Require(!baker.Build(Parents, clips, layout, schema, {}, {4, 31}),
          "work budget refuses before pose evaluation");
  unchanged();
  MotionFeatureBaker exact;
  Require(exact.Build(Parents, clips, layout, schema, {}, {4, 32}) &&
              exact.JointEvaluations() == 32,
          "exact joint evaluation quota");
  auto duplicate = std::vector<MotionMatchingClip>{clips[0], clips[0]};
  Require(!baker.Build(Parents, duplicate, layout, schema), "duplicate assets refuse");
  unchanged();
  auto invalid = clips;
  invalid[0].root_translation = {};
  Require(!baker.Build(Parents, invalid, layout, schema), "unbuilt root refuses");
  unchanged();
  const std::array<std::int32_t, 4> wrong{-1, -1, 0, 0};
  Require(!baker.Build(wrong, clips, layout, schema), "invalid hierarchy refuses");
  unchanged();
  const std::array<std::uint64_t, 2> tags{1, 2};
  Require(!baker.Build(Parents, clips, layout, schema, tags), "tag cardinality refuses");
  unchanged();
  const std::array<std::int32_t, 1> root{-1};
  std::vector<MotionMatchingClip> many;
  for (unsigned id = 1; id <= 16; ++id)
    many.push_back(Clip(id, false, 4096, 1));
  MotionFeatureLayout simple{{0}, {}, .125F};
  Require(exact.Build(root, many, simple, Schema(simple)) && exact.Samples().size() == 65536 &&
              exact.JointEvaluations() == 131072,
          "actual complete sample capacity");
  Require(!exact.Build(root, many, simple, Schema(simple), {}, {65535, 2097152}) &&
              exact.Samples().size() == 65536,
          "sample budget overflow preserves maximum table");
  const std::vector<std::int32_t> parents32(32, 0);
  auto rig = parents32;
  rig[0] = -1;
  auto wide = Clip(1, false, 1, 32);
  MotionFeatureLayout maximum;
  maximum.joints.clear();
  maximum.trajectory_seconds.clear();
  for (unsigned j = 0; j < 32; ++j)
    maximum.joints.push_back(j);
  for (unsigned h = 1; h <= 16; ++h)
    maximum.trajectory_seconds.push_back(float(h) / 16);
  Require(exact.Build(rig, std::span(&wide, 1), maximum, Schema(maximum)) &&
              exact.Samples()[0].features.size() == 240,
          "all selected-joint and horizon slots");
  auto overflow = Clip(1, false, 2, 4, 1e-6);
  std::array<JointPose, 8> dangerous{};
  dangerous[1].translation.x = -std::numeric_limits<float>::max() / 4;
  dangerous[5].translation.x = std::numeric_limits<float>::max() / 4;
  Require(overflow.poses.Build(4, dangerous), "finite dangerous velocity source");
  auto fast = layout;
  fast.derivative_seconds = 1e-6F;
  Require(!baker.Build(Parents, std::span(&overflow, 1), fast, Schema(fast)),
          "derived velocity overflow refuses");
  unchanged();
  std::vector<MotionMatchingClip> full;
  for (unsigned id = 1; id <= 32; ++id)
    full.push_back(Clip(id, false, 1));
  MotionFeatureBaker clip_cap;
  Require(clip_cap.Build(Parents, full, layout, schema) && clip_cap.Samples().size() == 32,
          "complete clip admission capacity");
  full.push_back(Clip(33, false, 1));
  Require(!clip_cap.Build(Parents, full, layout, schema) && clip_cap.Samples().size() == 32,
          "clip33 refuses without replacing data");
  auto matrix_overflow = clips;
  std::array<JointPose, 4> huge{};
  huge[0].scale.x = std::numeric_limits<float>::max() / 2;
  huge[1].scale.x = 4;
  Require(matrix_overflow[0].poses.Build(4, huge), "finite hierarchy overflow input");
  Require(!baker.Build(Parents, matrix_overflow, layout, schema),
          "global hierarchy overflow refuses");
  unchanged();
  auto short_loop = Clip(1, true, 5, 4, 1e-6);
  auto distant = layout;
  distant.trajectory_seconds = {60};
  Require(!baker.Build(Parents, std::span(&short_loop, 1), distant, Schema(distant)),
          "existing root-track cycle budget rejects invalid future requests");
  unchanged();
  MotionFeatureBaker moved = std::move(exact);
  Require(moved.Fingerprint() && !exact.Fingerprint() && exact.Samples().empty() &&
              !exact.Layout() && !exact.Schema(),
          "move transfers complete owned data");
  std::cout
      << "MOTION_FEATURE_BAKE_LIMITS clips32=1 samples65536=1 joints32=1 horizons16=1 work_quota=1 "
         "invalid_schema=1 invalid_assets=1 rollback=1 overflow=1 move=1\n";
}
} // namespace
int main(int argc, char **argv) {
  try {
    if (argc == 2 && std::string_view(argv[1]) == "limits")
      Limits();
    else
      Model();
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
