#include "Nexora/Animation/AdditivePose.h"
#include "Nexora/Animation/CharacterPoseRuntime.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <utility>

using namespace nexora;
using namespace nexora::animation;
namespace {
void Require(bool ok, const char *message) {
  if (!ok)
    throw std::runtime_error(message);
}
void Near(long double a, long double b, long double tolerance = 3e-5L) {
  Require(std::isfinite(a) && std::isfinite(b) && std::abs(a - b) <= tolerance * (1 + std::abs(b)),
          "independent additive oracle mismatch");
}
using Matrix = std::array<long double, 9>;
Matrix Identity() { return {1, 0, 0, 0, 1, 0, 0, 0, 1}; }
Matrix Product(Matrix a, Matrix b) {
  Matrix c{};
  for (unsigned r = 0; r < 3; ++r)
    for (unsigned col = 0; col < 3; ++col)
      for (unsigned k = 0; k < 3; ++k)
        c[r * 3 + col] += a[r * 3 + k] * b[k * 3 + col];
  return c;
}
Matrix Transpose(Matrix a) { return {a[0], a[3], a[6], a[1], a[4], a[7], a[2], a[5], a[8]}; }
Matrix Rotation(math::Quaternion q) {
  long double x = q.x, y = q.y, z = q.z, w = q.w;
  const auto n = std::sqrt(x * x + y * y + z * z + w * w);
  x /= n;
  y /= n;
  z /= n;
  w /= n;
  return {1 - 2 * (y * y + z * z), 2 * (x * y - z * w),     2 * (x * z + y * w),
          2 * (x * y + z * w),     1 - 2 * (x * x + z * z), 2 * (y * z - x * w),
          2 * (x * z - y * w),     2 * (y * z + x * w),     1 - 2 * (x * x + y * y)};
}
// Independent Rodrigues matrix power; dense fixtures avoid the pi branch. Dedicated analytic
// axis fixtures below check both sides of that branch without matrix-to-quaternion inversion.
Matrix Power(Matrix r, long double weight) {
  const auto angle = std::acos(std::clamp((r[0] + r[4] + r[8] - 1) / 2, -1.L, 1.L));
  if (angle < 1e-10L || weight == 0)
    return Identity();
  const auto divisor = 2 * std::sin(angle);
  const std::array<long double, 3> axis{(r[7] - r[5]) / divisor, (r[2] - r[6]) / divisor,
                                        (r[3] - r[1]) / divisor};
  const auto c = std::cos(angle * weight), s = std::sin(angle * weight), t = 1 - c;
  const auto x = axis[0], y = axis[1], z = axis[2];
  return {c + x * x * t,     x * y * t - z * s, x * z * t + y * s, x * y * t + z * s, c + y * y * t,
          y * z * t - x * s, x * z * t - y * s, y * z * t + x * s, c + z * z * t};
}
math::Quaternion Axis(unsigned axis, double angle) {
  const float s = float(std::sin(angle / 2)), c = float(std::cos(angle / 2));
  return {axis == 0 ? s : 0, axis == 1 ? s : 0, axis == 2 ? s : 0, c};
}
void Same(std::span<const JointPose> a, std::span<const JointPose> b) {
  Require(a.size() == b.size(), "pose dimensions");
  for (std::size_t i = 0; i < a.size(); ++i) {
    Near(a[i].translation.x, b[i].translation.x);
    Near(a[i].translation.y, b[i].translation.y);
    Near(a[i].translation.z, b[i].translation.z);
    Near(a[i].scale.x, b[i].scale.x);
    Near(a[i].scale.y, b[i].scale.y);
    Near(a[i].scale.z, b[i].scale.z);
    const auto x = Rotation(a[i].rotation), y = Rotation(b[i].rotation);
    for (std::size_t j = 0; j < x.size(); ++j)
      Near(x[j], y[j]);
  }
}
AdditivePoseLayer Layer(std::uint64_t id, std::uint32_t joints = 5) {
  AdditivePoseLayer l;
  l.id = id;
  l.reference.resize(joints);
  l.mask.resize(joints);
  std::vector<JointPose> values(joints * 4);
  for (std::uint32_t j = 0; j < joints; ++j) {
    l.reference[j].translation = {float(j) * .1F, -.25F, .2F};
    l.reference[j].rotation = Axis(unsigned(id % 3), .1 + double(j) * .001);
    l.reference[j].scale = {.75F, 1.25F, 2};
    l.mask[j] = float(j % 5) * .25F;
    for (unsigned f = 0; f < 4; ++f) {
      auto &p = values[std::size_t(f) * joints + j];
      p.translation = {float(f) * .2F + float(j) * .01F, float(id) * .03F, float(f) * -.1F};
      p.rotation = Axis(unsigned((id + 1) % 3), .2 + double(f) * .11 + double(j) * .001);
      p.scale = {1 + float(f) * .1F, .8F + float(f) * .05F, 1.5F};
    }
  }
  Require(l.poses.Build(joints, values), "actual compressed additive clips");
  return l;
}
void DenseOracle() {
  const std::array layers{Layer(10), Layer(20), Layer(30)};
  AdditivePoseMixer mixer;
  Require(mixer.Bind(77, layers), "own authored composition order");
  for (unsigned tick = 0; tick < 1024; ++tick) {
    std::vector<JointPose> base(5);
    for (std::size_t j = 0; j < base.size(); ++j) {
      base[j].translation = {float(tick % 31) * .1F, float(j) * .2F, -1};
      base[j].rotation = Axis(unsigned(j % 3), .3 + double(tick % 23) * .01);
      base[j].scale = {1.2F, .9F, 1.1F};
    }
    std::array<AdditivePoseSample, 3> inputs{};
    for (std::size_t l = 0; l < inputs.size(); ++l)
      inputs[2 - l] = {layers[l].id, double((tick + unsigned(l) * 137) % 1024) * 3 / 1023,
                       float((tick + unsigned(l) * 3) % 17) / 16};
    auto actual = mixer.Evaluate(77, base, inputs);
    Require(actual.has_value(), "dense bounded evaluation");
    std::array<std::vector<JointPose>, 3> sampled;
    for (std::size_t l = 0; l < layers.size(); ++l) {
      const auto in =
          std::ranges::find_if(inputs, [&](const auto &v) { return v.layer == layers[l].id; });
      sampled[l] = layers[l].poses.Sample(in->frame).value();
    }
    for (std::size_t j = 0; j < base.size(); ++j) {
      std::array<long double, 3> p{base[j].translation.x, base[j].translation.y,
                                   base[j].translation.z};
      std::array<long double, 3> scale{base[j].scale.x, base[j].scale.y, base[j].scale.z};
      auto rotation = Rotation(base[j].rotation);
      for (std::size_t l = 0; l < layers.size(); ++l) {
        const auto in =
            std::ranges::find_if(inputs, [&](const auto &v) { return v.layer == layers[l].id; });
        const long double w = static_cast<long double>(in->weight) * layers[l].mask[j];
        const auto &s = sampled[l][j], &ref = layers[l].reference[j];
        const std::array<long double, 3> st{s.translation.x, s.translation.y, s.translation.z},
            rt{ref.translation.x, ref.translation.y, ref.translation.z};
        const std::array<long double, 3> ss{s.scale.x, s.scale.y, s.scale.z},
            rs{ref.scale.x, ref.scale.y, ref.scale.z};
        for (std::size_t axis = 0; axis < 3; ++axis) {
          p[axis] += (st[axis] - rt[axis]) * w;
          scale[axis] *= std::pow(ss[axis] / rs[axis], w);
        }
        rotation = Product(
            Power(Product(Rotation(s.rotation), Transpose(Rotation(ref.rotation))), w), rotation);
      }
      const auto &v = (*actual)[j];
      Near(v.translation.x, p[0]);
      Near(v.translation.y, p[1]);
      Near(v.translation.z, p[2]);
      Near(v.scale.x, scale[0]);
      Near(v.scale.y, scale[1]);
      Near(v.scale.z, scale[2]);
      const auto r = Rotation(v.rotation);
      for (std::size_t k = 0; k < r.size(); ++k)
        Near(r[k], rotation[k]);
    }
  }
}
void OrderAndPrincipalBranch() {
  std::array<AdditivePoseLayer, 2> layers;
  for (std::size_t i = 0; i < layers.size(); ++i) {
    layers[i].id = i + 1;
    layers[i].reference.resize(1);
    JointPose p;
    p.rotation = Axis(unsigned(i), 1.4);
    Require(layers[i].poses.Build(1, std::span(&p, 1)), "noncommuting layer fixture");
  }
  AdditivePoseMixer a, b;
  Require(a.Bind(77, layers), "ordered layers");
  const std::array base{JointPose{}};
  std::array inputs{AdditivePoseSample{1, 0, 1}, AdditivePoseSample{2, 0, 1}};
  const auto original = a.Evaluate(77, base, inputs).value();
  std::swap(inputs[0], inputs[1]);
  Same(original, a.Evaluate(77, base, inputs).value());
  std::swap(layers[0], layers[1]);
  Require(b.Bind(77, layers), "reverse authored order");
  const auto reverse = b.Evaluate(77, base, inputs).value();
  const auto x = Rotation(original[0].rotation), y = Rotation(reverse[0].rotation);
  Require(std::abs(x[1] - y[1]) > .1L,
          "authored local rotation composition must remain noncommutative");
  for (double angle : {std::numbers::pi - .01, std::numbers::pi + .01}) {
    AdditivePoseLayer layer;
    layer.id = 9;
    layer.reference.resize(1);
    JointPose p;
    p.rotation = Axis(2, angle);
    Require(layer.poses.Build(1, std::span(&p, 1)) && a.Bind(77, std::span(&layer, 1)),
            "principal branch input");
    const auto q = layer.poses.Sample(0)->front().rotation;
    const double principal = 2 * std::atan2(double(q.z), double(q.w));
    const std::array half{AdditivePoseSample{9, 0, .5F}};
    const auto out = a.Evaluate(77, base, half).value();
    const auto r = Rotation(out[0].rotation);
    Near(r[0], std::cos(principal * .5));
    Near(r[3], std::sin(principal * .5));
  }
  AdditivePoseLayer exact;
  exact.id = 9;
  exact.reference.resize(1);
  JointPose pi;
  pi.rotation = {0, 0, -1, 0};
  Require(exact.poses.Build(1, std::span(&pi, 1)) && a.Bind(77, std::span(&exact, 1)),
          "exact antipodal pi");
  const std::array half{AdditivePoseSample{9, 0, .5F}};
  const auto r = Rotation(a.Evaluate(77, base, half)->front().rotation);
  Near(r[3], 1);
  Near(r[0], 0);
}
void NumericEdges() {
  AdditivePoseMixer m;
  AdditivePoseLayer l;
  l.id = 1;
  l.reference.resize(1);
  JointPose sample, base;
  const float anchor = 1e30F;
  const std::array<float, 3> expected{1, -1, 1};
  for (unsigned kind = 0; kind < 3; ++kind) {
    base.translation.x = anchor;
    l.reference[0].translation.x = kind == 0 ? anchor : kind == 1 ? 1 : 2 * anchor;
    sample.translation.x = kind == 1 ? -anchor : kind == 2 ? 2 : 1;
    Require(l.poses.Build(1, std::span(&sample, 1)) && m.Bind(77, std::span(&l, 1)),
            "large anchor input");
    const std::array in{AdditivePoseSample{1, 0, kind == 2 ? .5F : 1.F}};
    const auto out = m.Evaluate(77, std::span(&base, 1), in);
    Require(out && out->front().translation.x == expected[kind],
            "small authored value lost during large-anchor cancellation");
  }
  base = JointPose{};
  sample = JointPose{};
  l.reference[0] = JointPose{};
  sample.scale.x = (std::numeric_limits<float>::max)();
  l.reference[0].scale.x = (std::numeric_limits<float>::denorm_min)();
  Require(l.poses.Build(1, std::span(&sample, 1)) && m.Bind(77, std::span(&l, 1)),
          "extreme positive scales");
  const std::array full{AdditivePoseSample{1, 0, 1}};
  Require(!m.Evaluate(77, std::span(&base, 1), full), "overflowing scale refuses entire output");
  l.reference[0].scale.x = (std::numeric_limits<float>::max)();
  sample.scale.x = (std::numeric_limits<float>::denorm_min)();
  base.scale.x = (std::numeric_limits<float>::denorm_min)();
  Require(l.poses.Build(1, std::span(&sample, 1)) && m.Bind(77, std::span(&l, 1)),
          "underflow input");
  Require(!m.Evaluate(77, std::span(&base, 1), full), "collapsed scale refuses");
  l.mask = {0};
  Require(m.Bind(77, std::span(&l, 1)), "zero mask");
  base.translation.x = -0.F;
  const auto zero = m.Evaluate(77, std::span(&base, 1), full).value();
  Require(std::signbit(zero[0].translation.x) && zero[0].scale.x == base.scale.x,
          "masked channels pass through exactly");
}
void OwnershipAndRefusal() {
  auto layer = Layer(1);
  AdditivePoseMixer mixer;
  Require(mixer.Bind(77, std::span(&layer, 1)), "own assets");
  std::vector<JointPose> base(5);
  const std::array active{AdditivePoseSample{1, 1.25, .7F}};
  const auto saved = mixer.Evaluate(77, base, active).value();
  auto copied = mixer;
  AdditivePoseMixer assigned;
  assigned = copied;
  auto moved = std::move(copied);
  Require(!copied.Skeleton() && !copied.JointCount() && !copied.Evaluate(77, base, active),
          "moved-from binding inactive");
  layer = Layer(22);
  Same(saved, mixer.Evaluate(77, base, active).value());
  Same(saved, moved.Evaluate(77, base, active).value());
  mixer = AdditivePoseMixer{};
  Same(saved, assigned.Evaluate(77, base, active).value());
  const auto good = Layer(1);
  Require(mixer.Bind(77, std::span(&good, 1)), "fresh binding");
  const auto before = mixer.Evaluate(77, base, active).value();
  for (unsigned bad = 0; bad < 10; ++bad) {
    auto invalid = good;
    if (bad == 0)
      invalid.id = 0;
    if (bad == 1)
      invalid.reference.clear();
    if (bad == 2)
      invalid.reference[1].scale.x = 0;
    if (bad == 3)
      invalid.reference[1].rotation = {0, 0, 0, 0};
    if (bad == 4)
      invalid.reference[1].translation.x = std::numeric_limits<float>::infinity();
    if (bad == 5)
      invalid.mask[1] = -1;
    if (bad == 6)
      invalid.mask[1] = 1.01F;
    if (bad == 7)
      invalid.mask[1] = std::numeric_limits<float>::quiet_NaN();
    if (bad == 8)
      invalid.mask.pop_back();
    if (bad == 9)
      invalid.poses = AnimationPoseStorage{};
    Require(!mixer.Bind(77, std::span(&invalid, 1)), "invalid asset binding refused");
    Same(before, mixer.Evaluate(77, base, active).value());
  }
  const std::array duplicate{good, good};
  Require(!mixer.Bind(77, duplicate) && !mixer.Bind(0, std::span(&good, 1)) && !mixer.Bind(77, {}),
          "identity and empty binding");
  for (double frame : {-1., 3.00001, std::numeric_limits<double>::quiet_NaN(),
                       std::numeric_limits<double>::infinity()}) {
    const std::array input{AdditivePoseSample{1, frame, 0}};
    Require(!mixer.Evaluate(77, base, input),
            "inactive input still validates its sample coordinate");
  }
  for (float weight : {-1.F, 1.01F, std::numeric_limits<float>::quiet_NaN(),
                       std::numeric_limits<float>::infinity()}) {
    const std::array input{AdditivePoseSample{1, 0, weight}};
    Require(!mixer.Evaluate(77, base, input), "invalid layer weight");
  }
  const std::array unknown{AdditivePoseSample{99, 0, 0}};
  const std::array dupe{active[0], active[0]};
  Require(!mixer.Evaluate(77, base, unknown) && !mixer.Evaluate(77, base, dupe) &&
              !mixer.Evaluate(99, base, active) && !mixer.Evaluate(77, {}, active),
          "sample identity and joint counts");
  base[1].rotation = {0, 0, 0, 0};
  Require(!mixer.Evaluate(77, base), "base validation is not bypassed by no active layers");
  base[1] = JointPose{};
  Same(before, mixer.Evaluate(77, base, active).value());
}
void Capacity() {
  std::vector<AdditivePoseLayer> layers(16);
  for (std::size_t i = 0; i < layers.size(); ++i) {
    auto &l = layers[i];
    l.id = i + 1;
    l.reference.resize(1);
    JointPose p;
    p.translation.x = 1;
    Require(l.poses.Build(1, std::span(&p, 1)), "capacity clip");
  }
  AdditivePoseMixer mixer;
  Require(mixer.Bind(77, layers), "sixteen layers accepted");
  std::vector<AdditivePoseSample> inputs;
  for (const auto &l : layers)
    inputs.push_back({l.id, 0, 1});
  const std::array base{JointPose{}};
  Require(mixer.Evaluate(77, base, inputs)->front().translation.x == 16,
          "all sixteen authored layers participate");
  layers.push_back(layers[0]);
  layers.back().id = 99;
  Require(!mixer.Bind(77, layers), "seventeenth layer refused");
  std::vector<JointPose> values(std::size_t(512) * 1024);
  AnimationPoseStorage large;
  Require(large.Build(512, values), "actual bounded large compressed fixture");
  values.clear();
  values.shrink_to_fit();
  AdditivePoseLayer a;
  a.id = 1;
  a.poses = large;
  a.reference.resize(512);
  AdditivePoseLayer b = a;
  b.id = 2;
  const std::array exact{a, b};
  Require(mixer.Bind(77, exact) && mixer.JointCount() == 512,
          "exact aggregate1048576 samples accepted");
  auto tiny = a;
  tiny.id = 3;
  Require(tiny.poses.Build(512, tiny.reference), "one-frame overflow layer");
  const std::array excess{a, b, tiny};
  Require(!mixer.Bind(77, excess) && mixer.LayerCount() == 2,
          "aggregate overflow preserves binding");
  const std::array active{AdditivePoseSample{1, 1023, 1}, AdditivePoseSample{2, 512, .5F}};
  const std::vector<JointPose> joints(512);
  Require(mixer.Evaluate(77, joints, active).has_value(), "maximum joint count evaluates");
}
} // namespace
int main() {
  try {
    DenseOracle();
    OrderAndPrincipalBranch();
    NumericEdges();
    OwnershipAndRefusal();
    Capacity();
    std::cout
        << "ADDITIVE_POSE layers16=1 joints512=1 samples1048576=1 matrix_oracle1024=1 masks=1 "
           "order=1 principal_pi=1 compensated=1 scale_bounds=1 ownership=1 transactional=1\n";
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
  return 0;
}
