#include "Nexora/Animation/CharacterPoseRuntime.h"
#include "Nexora/Animation/RootTranslationTrack.h"
#include "Nexora/Animation/RootTranslationWarp.h"

#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>

using namespace nexora::animation;
namespace {
void Require(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}
void Near(nexora::math::Vector3 value, nexora::math::Vector3 expected) {
  Require(std::abs(value.x - expected.x) < 1e-5F && std::abs(value.y - expected.y) < 1e-5F &&
              std::abs(value.z - expected.z) < 1e-5F,
          "authored displacement mismatch");
}
void CurvesAndSeams() {
  RootTranslationTrack track;
  std::vector<RootTranslationKey> keys{{0, {10, 0, 0}}, {1, {12, 3, 0}}, {2, {14, 0, -2}}};
  Require(track.Build(2, keys), "build");
  keys[1].translation = {100, 100, 100};
  Near(track.Displacement(.25, .75, false).value(), {1, 1.5F, 0});
  Near(track.Displacement(0, 2, false).value(), {4, 0, -2});
  Near(track.Displacement(0, 2, true).value(), {4, 0, -2});
  Near(track.Displacement(2, 4, true).value(), {4, 0, -2});
  Near(track.Displacement(1.5, 2.5, true).value(), {2, 0, -1});
  Near(track.Displacement(.5, 6.5, true).value(), {12, 0, -6});
  Near(track.Displacement(1999998, 2000000, true).value(), {4, 0, -2});
  Near(track.Displacement(2, 2, true).value(), {});
  const auto a = track.Displacement(.5, 1.5, true).value();
  const auto b = track.Displacement(1.5, 2.5, true).value();
  const auto whole = track.Displacement(.5, 2.5, true).value();
  Near({a.x + b.x, a.y + b.y, a.z + b.z}, whole);
  RootTranslationTrack stationary;
  Require(stationary.Build(1, std::vector<RootTranslationKey>{{0, {5, 9, 2}}, {1, {5, 9, 2}}}),
          "stationary nonzero origin");
  Near(stationary.Displacement(0, 100, true).value(), {});
  RootTranslationTrack reverse;
  Require(reverse.Build(1, std::vector<RootTranslationKey>{{0, {2, 0, 0}}, {1, {-1, 0, 0}}}),
          "reverse curve");
  Near(reverse.Displacement(.5, 2.5, true).value(), {-6, 0, 0});
}
void AdmissionAndOverflow() {
  RootTranslationTrack track;
  Require(!track.Displacement(0, 0, true), "unbound");
  std::vector<RootTranslationKey> valid{{0, {}}, {1, {1, 0, 0}}};
  Require(track.Build(1, valid), "valid baseline");
  Require(!track.Build(0, valid) && !track.Build(std::numeric_limits<double>::infinity(), valid),
          "duration admission");
  auto bad = valid;
  bad[0].seconds = .1;
  Require(!track.Build(1, bad), "start endpoint");
  bad = valid;
  bad[1].seconds = .9;
  Require(!track.Build(1, bad), "end endpoint");
  bad = {{0, {}}, {.5, {}}, {.5, {}}, {1, {}}};
  Require(!track.Build(1, bad), "duplicate timestamps");
  bad = {{0, {}}, {.75, {}}, {.25, {}}, {1, {}}};
  Require(!track.Build(1, bad), "unordered timestamps");
  bad = valid;
  bad[1].translation.z = std::numeric_limits<float>::quiet_NaN();
  Require(!track.Build(1, bad), "finite keys");
  Require(!track.Build(1, std::vector<RootTranslationKey>(RootTranslationTrack::MaximumKeys + 1)),
          "key capacity");
  Near(track.Displacement(0, 1, false).value(), {1, 0, 0});
  Require(track.Duration() == 1 && track.KeyCount() == 2, "failed builds preserve ownership");
  for (const auto times :
       std::vector<std::array<double, 2>>{{-1, 0},
                                          {1, .5},
                                          {0, 1000001},
                                          {0, std::numeric_limits<double>::infinity()},
                                          {std::numeric_limits<double>::quiet_NaN(), 1}})
    Require(!track.Displacement(times[0], times[1], true), "invalid time range");
  Require(!track.Displacement(.5, 1.5, false), "nonlooping cannot cross end");
  const float maximum = std::numeric_limits<float>::max();
  Require(
      track.Build(1, std::vector<RootTranslationKey>{{0, {-maximum, 0, 0}}, {1, {maximum, 0, 0}}}),
      "finite extreme curve");
  Require(!track.Displacement(0, 1, false), "displacement overflow");
  Near(track.Displacement(1, 1, true).value(), {});
}
void CharacterConsumer() {
  RootTranslationTrack track;
  Require(track.Build(1, std::vector<RootTranslationKey>{{0, {}}, {1, {.5F, 0, 0}}}), "track");
  CharacterPoseRuntime character;
  Require(character.Bind(77, std::vector<std::int32_t>{-1}, std::vector<nexora::math::Matrix4>(1)),
          "bind character");
  std::vector<JointPose> pose(1);
  pose[0].translation = {100, 0, 0};
  Require(character.Update(77, pose, 0).has_value(), "zero-time bootstrap");
  const auto delta = track.Displacement(.75, 1.25, true).value();
  const auto frame = character.Update(77, pose, .5, delta);
  Require(frame.has_value(), "consume extracted world-aligned delta");
  Near(frame->root_motion, {.25F, 0, 0});
  Near(frame->joints[0].translation, {});
  character.ResetHistory();
  const auto reset = character.Update(77, pose, .5, delta);
  Require(reset.has_value(), "reset sample");
  Near(reset->root_motion, {});
}
void TargetWindow() {
  RootTranslationTrack track;
  Require(track.Build(2, std::vector<RootTranslationKey>{{0, {}}, {2, {2, 0, 0}}}), "curve");
  RootTranslationWarp warp;
  Require(!warp.Displacement(0, 1), "unbound warp");
  Require(warp.Bind(track, .5, 1.5, false, {10, 0, 0}, {13, 0, 0}, 0), "target window");
  Near(warp.Displacement(.5, 1.5).value(), {3, 0, 0});
  Near(warp.Displacement(.5, .75).value(), {.5625F, 0, 0});
  Near(warp.Displacement(0, .5).value(), {.5F, 0, 0});
  Near(warp.Displacement(1.5, 2).value(), {.5F, 0, 0});
  Near(warp.Displacement(0, 2).value(), {4, 0, 0});
  Near(warp.Displacement(1, 1).value(), {});
  const auto a = warp.Displacement(.5, 1).value(), b = warp.Displacement(1, 1.5).value();
  Near({a.x + b.x, a.y + b.y, a.z + b.z}, {3, 0, 0});
  Require(!warp.Bind(track, 1, 1, false, {}, {}, 0), "zero window");
  Require(!warp.Bind(track, -1, 1, false, {}, {}, 0), "negative window");
  Require(!warp.Bind(track, 0, 3, false, {}, {}, 0), "outside clip");
  Require(!warp.Bind(track, 0, 1, false, {}, {}, std::numeric_limits<double>::quiet_NaN()),
          "finite yaw");
  Require(!warp.Bind(track, 0, 1, false, {}, {0, std::numeric_limits<float>::infinity(), 0}, 0),
          "finite target");
  Require(!warp.Bind(RootTranslationTrack{}, 0, 1, false, {}, {}, 0), "empty curve");
  Near(warp.Displacement(.5, 1.5).value(), {3, 0, 0});
  Require(!warp.Displacement(1, 0) && !warp.Displacement(0, 3), "sample admission");
  // A later source-curve rebind must not change an already frozen target window.
  Require(track.Build(2, std::vector<RootTranslationKey>{{0, {}}, {2, {}}}), "replace source");
  Near(warp.Displacement(.5, 1.5).value(), {3, 0, 0});
  Require(track.Build(1, std::vector<RootTranslationKey>{{0, {}}, {1, {1, 0, 0}}}), "loop curve");
  Require(warp.Bind(track, .75, 1.25, true, {}, {2, 0, 0}, 0), "looping target window");
  Near(warp.Displacement(.75, 1.25).value(), {2, 0, 0});
  Near(warp.Displacement(1.25, 1.5).value(), {.25F, 0, 0});
  Require(warp.Bind(track, 0, 1, false, {}, {0, 0, -2}, std::numbers::pi / 2), "world yaw");
  Near(warp.Displacement(0, 1).value(), {0, 0, -2});
  Require(warp.Bind(track, 0, 1, false, {}, {-1, 0, 0}, 0), "target behind");
  Near(warp.Displacement(0, 1).value(), {-1, 0, 0});
  const float maximum = std::numeric_limits<float>::max();
  Require(warp.Bind(track, 0, 1, false, {-maximum, 0, 0}, {maximum, 0, 0}, 0), "finite positions");
  Require(!warp.Displacement(0, 1), "warped output overflow");

  Require(warp.Bind(track, 0, 1, false, {}, {2, 0, 0}, 0), "consumer window");
  CharacterPoseRuntime character;
  Require(character.Bind(88, std::vector<std::int32_t>{-1}, std::vector<nexora::math::Matrix4>(1)),
          "bind warped consumer");
  const std::vector<JointPose> pose(1);
  Require(character.Update(88, pose, 0).has_value(), "bootstrap warped consumer");
  const auto frame = character.Update(88, pose, 1, warp.Displacement(0, 1).value());
  Require(frame.has_value(), "consume target-aligned displacement");
  Near(frame->root_motion, {2, 0, 0});
  Near(frame->joints[0].translation, {});
}
} // namespace
int main() {
  CurvesAndSeams();
  AdmissionAndOverflow();
  CharacterConsumer();
  TargetWindow();
}
