#include "Nexora/Animation/RootRotationWarp.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <limits>
#include <new>
#include <numeric>
#include <stdexcept>
#include <string_view>
#include <utility>
namespace {
long allocation_failure_after = -1;
}
#if defined(__GNUC__)
__attribute__((visibility("default")))
#endif
void *operator new(std::size_t size) {
  if (allocation_failure_after == 0) {
    allocation_failure_after = -1;
    throw std::bad_alloc();
  }
  if (allocation_failure_after > 0)
    --allocation_failure_after;
  if (auto *p = std::malloc(size ? size : 1))
    return p;
  throw std::bad_alloc();
}
void *operator new[](std::size_t size) { return ::operator new(size); }
void operator delete(void *p) noexcept { std::free(p); }
void operator delete[](void *p) noexcept { std::free(p); }
void operator delete(void *p, std::size_t) noexcept { std::free(p); }
void operator delete[](void *p, std::size_t) noexcept { std::free(p); }
using namespace nexora;
using namespace nexora::animation;
namespace {
void Require(bool ok, const char *message) {
  if (!ok)
    throw std::runtime_error(message);
}
math::Quaternion Axis(unsigned axis, double angle) {
  std::array<float, 4> q{0, 0, 0, float(std::cos(angle / 2))};
  q[axis] = float(std::sin(angle / 2));
  return {q[0], q[1], q[2], q[3]};
}
math::Quaternion Product(math::Quaternion a, math::Quaternion b) {
  return {
      a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
      a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
void Near(math::Quaternion a, math::Quaternion b) {
  const double an =
      std::hypot(std::hypot(double(a.x), double(a.y)), std::hypot(double(a.z), double(a.w)));
  const double bn =
      std::hypot(std::hypot(double(b.x), double(b.y)), std::hypot(double(b.z), double(b.w)));
  Require(std::isfinite(an) && std::abs(an - 1) < 2e-6, "finite unit rotation");
  const double sign =
      double(a.x) * b.x + double(a.y) * b.y + double(a.z) * b.z + double(a.w) * b.w < 0 ? -1 : 1;
  const std::array<double, 4> av{a.x, a.y, a.z, a.w}, bv{b.x, b.y, b.z, b.w};
  for (unsigned n = 0; n < 4; ++n)
    Require(std::abs(av[n] / an - sign * bv[n] / bn) < 4e-5,
            "rotation composition/reference mismatch");
}
AnimationPoseStorage Poses(unsigned frames, unsigned joints = 2) {
  std::vector<JointPose> values(std::size_t(frames) * joints);
  for (unsigned f = 0; f < frames; ++f) {
    const double t = double(f) / std::max(1U, frames - 1);
    values[std::size_t(f) * joints].rotation =
        Product(Axis(2, .7), Product(Axis(0, t * .9), Axis(1, t * 1.3)));
    for (unsigned j = 1; j < joints; ++j)
      values[std::size_t(f) * joints + j].rotation = Axis(2, 2 + t + j * .01);
  }
  AnimationPoseStorage result;
  Require(result.Build(joints, values), "actual NPS1 rotation fixture");
  return result;
}
math::Quaternion Inverse(math::Quaternion q) { return {-q.x, -q.y, -q.z, q.w}; }
bool Same(math::Quaternion a, math::Quaternion b) {
  return std::bit_cast<std::array<std::uint32_t, 4>>(a) ==
         std::bit_cast<std::array<std::uint32_t, 4>>(b);
}
RootRotationTrack Curve() {
  const std::array keys{RootRotationKey{0, Axis(2, .7)},
                        RootRotationKey{.5, Product(Axis(2, .7), Axis(0, 1.1))},
                        RootRotationKey{1, Product(Axis(2, .7), Axis(1, .8))}};
  RootRotationTrack result;
  Require(result.Build(1, keys), "noncommuting source");
  return result;
}
std::array<std::uint64_t, 35> Snapshot(const RootRotationWarp &warp) {
  std::array<std::uint64_t, 35> out{};
  out[0] = warp.SourceFingerprint();
  out[1] = std::bit_cast<std::uint64_t>(warp.WindowBegin());
  out[2] = std::bit_cast<std::uint64_t>(warp.WindowEnd());
  for (unsigned n = 0; n < 8; ++n) {
    const auto q = warp.Delta(n * .0625, .25 + n * .125);
    Require(bool(q), "retained binding sample");
    const auto bits = std::bit_cast<std::array<std::uint32_t, 4>>(*q);
    for (unsigned c = 0; c < 4; ++c)
      out[3 + n * 4 + c] = bits[c];
  }
  return out;
}
void Model() {
  auto source = Curve();
  RootRotationWarp warp;
  const auto start = Axis(2, .3), target = Product(Axis(0, 1.2), Axis(1, -.6));
  Require(warp.Bind(source, .25, .75, true, start, target) &&
              warp.SourceFingerprint() == source.Fingerprint() && warp.WindowBegin() == .25 &&
              warp.WindowEnd() == .75,
          "own copied source and frozen world window");
  Near(Product(start, warp.Delta(.25, .75).value()), target);
  for (unsigned n = 0; n < 2048; ++n) {
    const double begin = double(n % 97) / 71, end = begin + double(n % 31) / 19,
                 middle = std::midpoint(begin, end);
    Near(warp.Delta(begin, end).value(),
         Product(warp.Delta(begin, middle).value(), warp.Delta(middle, end).value()));
    const double before = double(n % 31) / 256;
    Require(Same(warp.Delta(before, .25).value(), source.Delta(before, .25, true).value()),
            "exact pre-window authored increment");
    const double after = .75 + double(n) / 97;
    Require(Same(warp.Delta(after, after + .125).value(),
                 source.Delta(after, after + .125, true).value()),
            "exact post-window authored increment/no replay");
  }
  for (const double edge : {.25, .75})
    for (const bool left : {false, true}) {
      const double epsilon = 1e-4, a = edge - (left ? epsilon : 0), b = edge + (left ? 0 : epsilon);
      const auto residual =
          Product(warp.Delta(a, b).value(), Inverse(source.Delta(a, b, true).value()));
      Require(
          4 * std::hypot(std::hypot(double(residual.x), double(residual.y)), double(residual.z)) /
                  epsilon <
              .02,
          "vanishing added correction angular velocity at both edges");
    }
  const auto saved = Snapshot(warp);
  auto copied = warp;
  RootRotationWarp assigned;
  assigned = warp;
  Require(source.Build(1, std::array{RootRotationKey{0, {}}, RootRotationKey{1, {}}}) &&
              Snapshot(warp) == saved,
          "caller source replacement cannot affect frozen warp");
  RootRotationWarp moved(std::move(copied));
  Require(!copied.SourceFingerprint() && !copied.WindowBegin() && !copied.WindowEnd() &&
              !copied.Delta(0, 0),
          "moved-from unbound");
  copied = std::move(moved);
  Require(!moved.SourceFingerprint() && Snapshot(copied) == saved && Snapshot(assigned) == saved,
          "owning copy and move assignment");
  Require(warp.Bind(source, 0, 1, false, {}, {}), "identity correction remains finite");
  Near(warp.Delta(0, .5).value(), {});
  Require(warp.Bind(source, 0, 1, false, {}, math::Quaternion{1, 0, 0, 0}),
          "deterministic half-turn target");
  Near(warp.Delta(0, .5).value(), Axis(0, 1.57079632679489661923));
  Near(warp.Delta(0, 1).value(), {1, 0, 0, 0});
  auto poses = Poses(17);
  const auto old_bytes = std::vector<std::uint8_t>(poses.Bytes().begin(), poses.Bytes().end());
  Require(source.BuildFromPoseStorage(1, poses) &&
              warp.Bind(source, .125, 2.75, true, start, target),
          "actual compressed root rotation warp");
  Near(Product(start, warp.Delta(.125, 2.75).value()), target);
  Require(std::ranges::equal(old_bytes, poses.Bytes()), "compressed source unchanged");
  Near(warp.Delta(.5, .5).value(), {});
  std::cout << "ANIMATION_ROTATION_WARP_MODEL target=1 noncommuting=1 replay2048=1 split=1 "
               "exact_before=1 exact_after=1 no_replay=1 edge_velocity=1 frozen_source=1 owning=1 "
               "copy_move=1 half_turn=1 compressed=1 equal_identity=1\n";
}
void Limits() {
  const auto source = Curve();
  RootRotationWarp warp;
  Require(!warp.SourceFingerprint() && !warp.Delta(0, 0), "unbound refuses");
  Require(warp.Bind(source, .25, .75, true, {}, Axis(0, .6)), "initial binding");
  const auto before = Snapshot(warp);
  for (unsigned fault = 0; fault < 14; ++fault) {
    double begin = .25, end = .75;
    math::Quaternion start{}, target = Axis(0, .6);
    if (fault == 0)
      begin = -.1;
    if (fault == 1)
      end = begin;
    if (fault == 2)
      begin = 1;
    if (fault == 3)
      begin = std::numeric_limits<double>::quiet_NaN();
    if (fault == 4)
      end = std::numeric_limits<double>::quiet_NaN();
    if (fault == 5)
      end = std::numeric_limits<double>::infinity();
    if (fault == 6)
      begin = std::numeric_limits<double>::infinity();
    if (fault == 7)
      end = 1000001;
    if (fault == 8)
      start = {0, 0, 0, 0};
    if (fault == 9)
      target = {0, 0, 0, 0};
    if (fault == 10)
      target.x = std::numeric_limits<float>::quiet_NaN();
    if (fault == 11)
      target.w = std::numeric_limits<float>::infinity();
    if (fault == 12)
      start = {0, 0, 0, 1e-13F};
    if (fault == 13)
      target = {0, 0, 0, 1e-13F};
    allocation_failure_after = 0;
    const auto accepted = warp.Bind(source, begin, end, true, start, target);
    allocation_failure_after = -1;
    Require(!accepted && Snapshot(warp) == before, "noalloc Bind refusal preserves full binding");
  }
  RootRotationTrack empty;
  Require(!warp.Bind(empty, .1, .9, false, {}, {}), "unbound source refuses");
  Require(!warp.Bind(source, 0, 1.01, false, {}, {}), "nonloop domain refuses");
  for (const auto times :
       std::array<std::array<double, 2>, 6>{{{-1, 0},
                                             {1, .5},
                                             {0, 1000001},
                                             {0, std::numeric_limits<double>::infinity()},
                                             {std::numeric_limits<double>::quiet_NaN(), 0},
                                             {0, std::numeric_limits<double>::max()}}})
    Require(!warp.Delta(times[0], times[1]) && Snapshot(warp) == before,
            "interval bounds preserve binding");
  allocation_failure_after = 0;
  const auto interior = warp.Delta(.1, .9), maximum = warp.Delta(.1, 1000000);
  const auto fp = warp.SourceFingerprint();
  const auto metadata = std::array{warp.WindowBegin(), warp.WindowEnd()};
  allocation_failure_after = -1;
  Require(interior && maximum && fp == source.Fingerprint() && metadata == std::array{.25, .75},
          "all immutable sample and metadata APIs noalloc");
  const auto poses = Poses(17);
  RootRotationTrack other;
  Require(other.BuildFromPoseStorage(1, poses), "other owning source");
  RootRotationWarp candidate;
  Require(candidate.Bind(other, .1, .9, true, Axis(1, .2), Axis(2, 1.1)), "replacement source");
  unsigned failures = 0;
  for (unsigned operation = 0; operation < 2; ++operation) {
    bool done = false;
    for (long allowed = 0; allowed < 64 && !done; ++allowed) {
      auto test = warp;
      allocation_failure_after = allowed;
      try {
        bool ok = true;
        if (operation == 0)
          ok = test.Bind(other, .1, .9, true, Axis(1, .2), Axis(2, 1.1));
        else
          test = candidate;
        allocation_failure_after = -1;
        Require(ok, "successful staged ownership");
        done = true;
      } catch (const std::bad_alloc &) {
        allocation_failure_after = -1;
        ++failures;
        Require(Snapshot(test) == before, "Bind/copy allocation strong source-window-target retry");
      }
    }
    Require(done, "allocation sweep completes");
  }
  Require(failures >= 2, "both fallible ownership paths exercised");
  RootRotationTrack constant;
  Require(constant.Build(1, std::array{RootRotationKey{0, {}}, RootRotationKey{1, {}}}),
          "constant curve");
  const float high = std::numeric_limits<float>::max();
  Require(warp.Bind(constant, 0, 1000000, true, {0, 0, 0, high}, {high, -high, 0, 0}),
          "million-cycle window/huge quaternion norms");
  Near(warp.Delta(0, 1000000).value(), {1, -1, 0, 0});
  const auto largest = Poses(4096, 1);
  Require(other.BuildFromPoseStorage(1, largest) &&
              warp.Bind(other, 0, 1000000, true, {}, Axis(2, .8)) &&
              warp.SourceFingerprint() == other.Fingerprint(),
          "4096-key owning source");
  Near(warp.Delta(0, 1000000).value(), Axis(2, .8));
  Require(warp.Bind(constant, 0, std::numeric_limits<double>::denorm_min(), false, {}, Axis(1, .9)),
          "positive subnormal window bound");
  Near(warp.Delta(0, std::numeric_limits<double>::denorm_min()).value(), Axis(1, .9));
  std::cout << "ANIMATION_ROTATION_WARP_LIMITS bounds=1 noalloc_refusal=1 sample_noalloc=1 "
               "metadata=1 strong_state=1 bind_allocation=1 copy_allocation=1 huge_norm=1 "
               "keys4096=1 max_cycles=1 tiny_window=1 unbound=1\n";
}
void Wire() {
  char mode{};
  unsigned count{}, loop{};
  double duration{}, wb{}, we{}, begin{}, end{};
  math::Quaternion start{}, target{};
  while (std::cin >> mode >> count >> duration >> wb >> we >> loop >> start.x >> start.y >>
         start.z >> start.w >> target.x >> target.y >> target.z >> target.w >> begin >> end) {
    Require(count && count <= 4096, "bounded wire producer");
    std::vector<RootRotationKey> keys(count);
    for (auto &k : keys)
      std::cin >> k.seconds >> k.rotation.x >> k.rotation.y >> k.rotation.z >> k.rotation.w;
    RootRotationTrack source;
    AnimationPoseStorage poses;
    bool built = false;
    if (mode == 'P') {
      std::vector<JointPose> frames(count * 2);
      for (unsigned n = 0; n < count; ++n) {
        frames[n * 2].rotation = keys[n].rotation;
        frames[n * 2 + 1].rotation = Axis(2, 2.1);
      }
      Require(poses.Build(2, frames), "actual wire NPS1");
      built = source.BuildFromPoseStorage(duration, poses);
    } else
      built = source.Build(duration, keys);
    Require(built, "valid wire source");
    RootRotationWarp warp;
    const bool bound = warp.Bind(source, wb, we, bool(loop), start, target);
    allocation_failure_after = 0;
    const auto q = warp.Delta(begin, end), authored = source.Delta(begin, end, bool(loop));
    allocation_failure_after = -1;
    std::cout << std::setprecision(17) << "{\"bound\":" << bound
              << ",\"source\":" << source.Fingerprint()
              << ",\"frozen\":" << warp.SourceFingerprint() << ",\"window\":[" << warp.WindowBegin()
              << ',' << warp.WindowEnd() << "],\"delta\":";
    if (q)
      std::cout << '[' << q->x << ',' << q->y << ',' << q->z << ',' << q->w << ']';
    else
      std::cout << "null";
    std::cout << ",\"authored\":";
    if (authored)
      std::cout << '[' << authored->x << ',' << authored->y << ',' << authored->z << ','
                << authored->w << ']';
    else
      std::cout << "null";
    std::cout << ",\"nps1\":\"";
    for (auto b : poses.Bytes())
      std::cout << std::hex << std::setw(2) << std::setfill('0') << unsigned(b);
    std::cout << std::dec << "\"}\n";
  }
}
} // namespace
int main(int argc, char **argv) {
  try {
    const std::string_view mode = argc > 1 ? argv[1] : "model";
    if (mode == "--wire")
      Wire();
    else if (mode == "limits")
      Limits();
    else {
      Require(mode == "model", "mode");
      Model();
    }
    return 0;
  } catch (const std::exception &e) {
    allocation_failure_after = -1;
    std::cerr << e.what() << '\n';
    return 1;
  }
}
