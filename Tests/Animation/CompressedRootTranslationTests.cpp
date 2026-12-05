#include "Nexora/Animation/RootTranslationTrack.h"
#include "Nexora/Animation/RootTranslationWarp.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <iostream>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <utility>

using namespace nexora;
using namespace nexora::animation;
namespace {
void Require(bool ok, const char *message) {
  if (!ok)
    throw std::runtime_error(message);
}
void Near(math::Vector3 actual, const std::array<double, 3> &expected) {
  const std::array<double, 3> channels{actual.x, actual.y, actual.z};
  for (unsigned i = 0; i < 3; ++i)
    Require(std::isfinite(channels[i]) &&
                std::abs(channels[i] - expected[i]) <= 2e-5 * (1 + std::abs(expected[i])),
            "compressed root differs from independent NPS1 translation reference");
}
AnimationPoseStorage Poses(unsigned frames, unsigned joints = 3) {
  std::vector<JointPose> source(std::size_t(frames) * joints);
  for (unsigned f = 0; f < frames; ++f) {
    const float t = float(f) / float(std::max(1U, frames - 1));
    for (unsigned j = 0; j < joints; ++j)
      source[std::size_t(f) * joints + j].translation =
          j ? math::Vector3{1000 + float(j), -float(f), 500}
            : math::Vector3{100 + 7 * t * t, 5 - 3 * t, -4 + t * t * t};
  }
  AnimationPoseStorage poses;
  Require(poses.Build(joints, source), "real compressed root fixture");
  return poses;
}
// Decode only the three NPS1 root channels independently; do not call Sample or the new builder.
std::array<double, 3> Key(const AnimationPoseStorage &poses, unsigned frame) {
  const auto bytes = poses.Bytes();
  auto word = [&](std::size_t at, unsigned count) {
    std::uint32_t value = 0;
    for (unsigned i = 0; i < count; ++i)
      value |= std::uint32_t(bytes[at + i]) << (8 * i);
    return value;
  };
  Require(word(0, 4) == 0x3153504e && word(4, 4) == 1, "NPS1 reference format");
  std::array<double, 3> result{};
  for (unsigned c = 0; c < 3; ++c) {
    const double low = std::bit_cast<float>(word(16 + c * 4, 4));
    const double high = std::bit_cast<float>(word(16 + (6 + c) * 4, 4));
    const auto at =
        16 + poses.JointCount() * 48 + std::size_t(frame) * poses.JointCount() * 20 + c * 2;
    result[c] = float(std::lerp(low, high, double(word(at, 2)) / 65535));
  }
  return result;
}
std::array<double, 3> Position(const AnimationPoseStorage &poses, double time, double duration) {
  const double cycle = std::floor(time / duration);
  const double frame =
      std::clamp((time - cycle * duration) / duration, 0.0, 1.0) * (poses.FrameCount() - 1);
  const auto left = unsigned(std::floor(frame));
  const auto a = Key(poses, left), b = Key(poses, std::min(left + 1, poses.FrameCount() - 1));
  const auto first = Key(poses, 0), last = Key(poses, poses.FrameCount() - 1);
  std::array<double, 3> result{};
  for (unsigned c = 0; c < 3; ++c)
    result[c] = std::lerp(a[c], b[c], frame - left) + cycle * (last[c] - first[c]);
  return result;
}
void ReferenceAndOwnership() {
  auto poses = Poses(17);
  RootTranslationTrack track;
  Require(track.BuildFromPoseStorage(1.75, poses) && track.KeyCount() == 17,
          "all quantized frame endpoints extracted");
  for (unsigned step = 0; step < 2048; ++step) {
    const double begin = double((step * 37) % 10003) / 137;
    const double end = begin + double((step * 19) % 1001) / 233;
    const auto first = Position(poses, begin, 1.75), last = Position(poses, end, 1.75);
    std::array<double, 3> expected{};
    for (unsigned c = 0; c < 3; ++c)
      expected[c] = last[c] - first[c];
    Near(track.Displacement(begin, end, true).value(), expected);
    const double middle = std::midpoint(begin, end);
    const auto a = track.Displacement(begin, middle, true).value();
    const auto b = track.Displacement(middle, end, true).value();
    Near({a.x + b.x, a.y + b.y, a.z + b.z}, expected);
  }
  const auto saved = track.Displacement(.125, 1.5, false).value();
  auto copy = track;
  poses = Poses(1, 512);
  Near(track.Displacement(.125, 1.5, false).value(), {saved.x, saved.y, saved.z});
  Require(copy.Duration() == track.Duration(), "track owns data independent of compressed source");
  Require(track.BuildFromPoseStorage(1e-6, poses) && track.KeyCount() == 2,
          "single-frame maximum-joint clip becomes stationary endpoint pair");
  Near(track.Displacement(0, .5, true).value(), {});
  poses = Poses(4096, 1);
  Require(track.BuildFromPoseStorage(86400, poses) && track.KeyCount() == 4096,
          "exact frame and duration caps");
  Near(track.Displacement(0, 86400, false).value(), {7, -3, 1});
  Near(track.Displacement(86400 * 999999.0, 86400 * 1000000.0, true).value(), {7, -3, 1});
  poses = Poses(2048, 512);
  Require(std::size_t(poses.FrameCount()) * poses.JointCount() ==
                  AnimationPoseStorage::MaximumSamples &&
              track.BuildFromPoseStorage(1, poses) && track.KeyCount() == 2048,
          "complete admitted million-sample source extracts within existing key limits");
  Near(track.Displacement(0, 1, false).value(), {7, -3, 1});
  RootTranslationWarp warp;
  Require(warp.Bind(track, 0, 1, false, {10, 4, 0}, {12, 4, 0}, 0),
          "existing warp consumes the extracted curve without a new motion authority");
  Near(warp.Displacement(0, 1).value(), {2, 0, 0});
}
void TransactionAndOverflow() {
  auto poses = Poses(2);
  RootTranslationTrack track;
  Require(track.BuildFromPoseStorage(1, poses), "transaction baseline");
  const auto saved = track.Displacement(0, 1, false).value();
  for (double duration : {0.0, 1e-7, 86401.0, std::numeric_limits<double>::infinity(),
                          std::numeric_limits<double>::quiet_NaN()})
    Require(!track.BuildFromPoseStorage(duration, poses), "duration admission");
  AnimationPoseStorage empty;
  Require(!track.BuildFromPoseStorage(1, empty), "empty source refuses");
  auto retained = std::move(poses);
  Require(!track.BuildFromPoseStorage(1, poses), "moved-from source refuses");
  Near(track.Displacement(0, 1, false).value(), {saved.x, saved.y, saved.z});
  Require(track.Duration() == 1 && track.KeyCount() == 2 && retained.FrameCount() == 2,
          "failed extraction preserves both owners");
  std::array<JointPose, 2> huge{};
  huge[0].translation.x = -std::numeric_limits<float>::max();
  huge[1].translation.x = std::numeric_limits<float>::max();
  Require(retained.Build(1, huge) && track.BuildFromPoseStorage(1, retained),
          "finite compressed extreme endpoints");
  Require(!track.Displacement(0, 1, false) && !track.Displacement(0, 1000001, true),
          "output overflow and cycle budget refuse without publishing a displacement");
  Near(track.Displacement(0, 0, true).value(), {});
}
} // namespace
int main() {
  try {
    ReferenceAndOwnership();
    TransactionAndOverflow();
    std::cout << "ANIMATION_COMPRESSED_ROOT keys4096=1 max_samples=1 one_frame=1 joint_zero=1 "
                 "quantized=1 "
                 "loops=1 ownership=1 rollback=1 overflow=1 replay2048=1 warp_consumer=1\n";
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
