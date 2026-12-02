#include "Nexora/Animation/CharacterPoseRuntime.h"

#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>

using namespace nexora::animation;
namespace {
void Require(bool condition, const char *message) {
  if (!condition)
    throw std::runtime_error(message);
}
void Near(double a, double b, const char *message, double tolerance = 2e-5) {
  Require(std::abs(a - b) <= tolerance, message);
}
CharacterPoseRuntime Runtime() {
  CharacterPoseRuntime runtime;
  Require(runtime.Bind(42, std::vector<std::int32_t>{-1, 0}, std::vector<nexora::math::Matrix4>(2)),
          "bind");
  return runtime;
}
void SamePose(const std::vector<JointPose> &a, const std::vector<JointPose> &b) {
  Require(a.size() == b.size(), "joint count");
  for (std::size_t i = 0; i < a.size(); ++i) {
    Near(a[i].translation.x, b[i].translation.x, "translation x");
    Near(a[i].translation.y, b[i].translation.y, "translation y");
    Near(a[i].translation.z, b[i].translation.z, "translation z");
    Near(a[i].rotation.x, b[i].rotation.x, "rotation x");
    Near(a[i].rotation.y, b[i].rotation.y, "rotation y");
    Near(a[i].rotation.z, b[i].rotation.z, "rotation z");
    Near(a[i].rotation.w, b[i].rotation.w, "rotation w");
    Near(a[i].scale.x, b[i].scale.x, "scale x");
    Near(a[i].scale.y, b[i].scale.y, "scale y");
    Near(a[i].scale.z, b[i].scale.z, "scale z");
  }
}
void HistoryAndInterruption() {
  auto runtime = Runtime();
  std::vector<JointPose> a(2), b(2), previous_b(2);
  Require(runtime.Update(42, a, 0).has_value(), "initial sample");
  a[1].translation.x = 1;
  a[1].rotation = nexora::math::Quaternion::FromAxisAngleRadians({0, 0, 1}, .2F);
  a[1].scale.x = std::exp(.1F);
  const auto visible = runtime.Update(42, a, .1);
  Require(visible && runtime.HasVelocityHistory(), "visible history");
  b[1].translation.x = 5;
  b[1].rotation = nexora::math::Quaternion::FromAxisAngleRadians({0, 0, 1}, .8F);
  b[1].scale.x = std::exp(.4F);
  previous_b[1].translation.x = 4.8F;
  previous_b[1].rotation = nexora::math::Quaternion::FromAxisAngleRadians({0, 0, 1}, .7F);
  previous_b[1].scale.x = std::exp(.35F);
  Require(runtime.BeginTransition(42, b, previous_b, .5), "history transition");
  std::vector<JointInertialVelocity> velocities(2);
  velocities[1] = {{8, 0, 0}, {0, 0, 1}, {.5F, 0, 0}};
  InertialPoseBlend reference;
  Require(reference.Begin(visible->joints, b, .5, velocities), "independent residual velocities");
  const auto first = runtime.Update(42, b, .02);
  const auto expected = reference.Update(b, .02);
  Require(first && expected, "transition sample");
  SamePose(first->joints, *expected);
  auto c = b;
  c[1].translation.x = -3;
  Require(runtime.BeginTransition(42, c, c, .4), "interrupt active correction");
  auto start = runtime.Update(42, c, 0);
  Require(start.has_value(), "interruption start");
  SamePose(start->joints, first->joints);
  Require(runtime.BeginTransition(42, b, {}, .3), "second immediate interruption");
  start = runtime.Update(42, b, 0);
  Require(start.has_value(), "second interruption start");
  SamePose(start->joints, first->joints);
  const auto end = runtime.Update(42, b, .3);
  Require(end && !runtime.Active(), "finite deadline");
  SamePose(end->joints, b);
}
void PiBranch() {
  auto runtime = Runtime();
  std::vector<JointPose> a(2), target(2);
  a[1].rotation =
      nexora::math::Quaternion::FromAxisAngleRadians({0, 0, 1}, std::numbers::pi_v<float> - .01F);
  Require(runtime.Update(42, a, 0).has_value(), "pi previous");
  a[1].rotation =
      nexora::math::Quaternion::FromAxisAngleRadians({0, 0, 1}, std::numbers::pi_v<float> + .01F);
  const auto current = runtime.Update(42, a, .1);
  Require(current && runtime.BeginTransition(42, target, target, .5), "pi branch transition");
  InertialPoseBlend reference;
  Require(reference.Begin(current->joints, target, .5), "zero rotation derivative reference");
  const auto frame = runtime.Update(42, target, .03);
  const auto expected = reference.Update(target, .03);
  Require(frame && expected, "pi output");
  SamePose(frame->joints, *expected);
}
void PaletteAndRootAuthority() {
  auto runtime = Runtime();
  std::vector<nexora::math::Matrix4> inverse(2);
  inverse[1](1, 3) = -1;
  Require(runtime.Bind(42, std::vector<std::int32_t>{-1, 0}, inverse), "inverse bind");
  inverse[1](1, 3) = 999; // Caller storage is not retained.
  std::vector<JointPose> poses(2);
  poses[0].translation = {100, 0, 0};
  poses[1].translation = {0, 1, 0};
  auto frame = runtime.Update(42, poses, .1, {10, 0, 0});
  Require(frame && frame->root_motion.x == 0 && frame->joints[0].translation.x == 0,
          "initial in-place sample suppresses displacement");
  for (const auto &matrix : frame->skinning_matrices)
    for (std::size_t r = 0; r < 4; ++r)
      for (std::size_t c = 0; c < 4; ++c)
        Near(matrix[r * 4 + c], r == c ? 1 : 0, "bind palette identity");
  poses[1].rotation =
      nexora::math::Quaternion::FromAxisAngleRadians({0, 0, 1}, std::numbers::pi_v<float> / 2);
  frame = runtime.Update(42, poses, .1, {.25F, 0, 0});
  Require(frame && frame->root_motion.x == .25F, "root displacement forwarded once");
  const auto &m = frame->skinning_matrices[1];
  Near(m[1] * 2 + m[3], -1, "bind point rotated around child pivot x");
  Near(m[5] * 2 + m[7], 1, "bind point rotated around child pivot y");
  Require(runtime.HasVelocityHistory(), "history ready");
  Require(runtime.Update(42, poses, 0).has_value() && runtime.HasVelocityHistory(),
          "unchanged pause preserves history");
  runtime.ResetHistory();
  Require(!runtime.HasVelocityHistory() && !runtime.Active(),
          "reset clears correction and velocity history");
  frame = runtime.Update(42, poses, .1, {999, 0, 0});
  Require(frame && frame->root_motion.x == 0,
          "teleport/reactivation suppresses first displacement");
}
void TransactionalRejection() {
  auto runtime = Runtime();
  std::vector<JointPose> poses(2);
  Require(runtime.Update(42, poses, 0).has_value(), "initial");
  poses[1].translation.x = 1;
  Require(runtime.Update(42, poses, .1).has_value(), "history");
  auto target = poses;
  target[1].translation.x = 2;
  Require(runtime.BeginTransition(42, target, {}, .5), "live transition");
  auto reference = runtime;
  Require(!runtime.Update(9, target, .1), "skeleton identity rejected");
  Require(!runtime.Update(42, target, -.1), "negative time rejected");
  Require(!runtime.Update(42, target, 0, {1, 0, 0}), "paused displacement rejected");
  auto invalid = target;
  invalid[1].scale.x = 0;
  Require(!runtime.Update(42, invalid, .1), "invalid TRS rejected");
  Require(!runtime.BeginTransition(42, target, invalid, .5), "invalid previous target rejected");
  Require(!runtime.BeginTransition(42, target, {}, 0), "invalid duration rejected");
  Require(
      !runtime.Bind(42, std::vector<std::int32_t>{-1, 1}, std::vector<nexora::math::Matrix4>(2)),
      "cyclic parent rejected");
  SamePose(runtime.Update(42, target, .1)->joints, reference.Update(42, target, .1)->joints);
  runtime.ResetHistory();
  auto huge = target;
  huge[0].scale = huge[1].scale = {1e30F, 1e30F, 1e30F};
  Require(!runtime.Update(42, huge, .1), "global matrix overflow rejected");
  Require(!runtime.HasVelocityHistory(), "failed update preserves reset history");
  const auto next = runtime.Update(42, target, .1, {1, 0, 0});
  Require(next && next->root_motion.x == 0,
          "failed sample does not consume first-frame suppression");
  auto previous = target;
  previous[1].translation.x = -std::numeric_limits<float>::max();
  Require(runtime.Update(42, target, 1e-30).has_value(), "tiny finite timestep");
  Require(!runtime.BeginTransition(42, target, previous, .5),
          "unrepresentable residual velocity rejected");
}
} // namespace
int main() {
  HistoryAndInterruption();
  PiBranch();
  PaletteAndRootAuthority();
  TransactionalRejection();
}
