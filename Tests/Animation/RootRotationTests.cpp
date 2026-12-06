#include "Nexora/Animation/RootRotationTrack.h"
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
void Model() {
  const std::array keys{RootRotationKey{0, Axis(1, .4)}, RootRotationKey{2, Axis(1, 1.2)}};
  RootRotationTrack track;
  Require(track.Build(2, keys), "authored rotation source");
  for (unsigned n = 0; n < 2048; ++n) {
    const double begin = double((n * 37) % 10003) / 137,
                 end = begin + double((n * 19) % 1001) / 233;
    Near(track.Delta(begin, end, true).value(), Axis(1, .4 * (end - begin)));
  }
  const std::array noncommuting{RootRotationKey{0, Axis(2, .7)},
                                RootRotationKey{.5, Product(Axis(2, .7), Axis(0, 1.1))},
                                RootRotationKey{1, Product(Axis(2, .7), Axis(1, .8))}};
  Require(track.Build(1, noncommuting), "noncommuting cycle source");
  for (unsigned n = 0; n < 2048; ++n) {
    const double begin = double(n % 37) / 41, end = begin + double(n * 487) / 47,
                 middle = std::midpoint(begin, end);
    Near(track.Delta(begin, end, true).value(),
         Product(track.Delta(begin, middle, true).value(), track.Delta(middle, end, true).value()));
  }
  Near(
      track.Delta(.125, 1000000, true).value(),
      Product(track.Delta(.125, 500000, true).value(), track.Delta(500000, 1000000, true).value()));
  const auto source = Poses(17);
  const auto bytes = std::vector<std::uint8_t>(source.Bytes().begin(), source.Bytes().end());
  Require(track.BuildFromPoseStorage(1.75, source) && track.KeyCount() == 17,
          "actual compressed joint-zero keys");
  std::vector<RootRotationKey> decoded;
  for (unsigned f = 0; f < source.FrameCount(); ++f) {
    const auto at = 16 + source.JointCount() * 48 + std::size_t(f) * source.JointCount() * 20 + 6;
    std::array<float, 4> q{};
    for (unsigned c = 0; c < 4; ++c) {
      const auto v = unsigned(bytes[at + c * 2]) + (unsigned(bytes[at + c * 2 + 1]) << 8);
      q[c] = float(v < 32768 ? int(v) : int(v) - 65536) / 32767;
    }
    decoded.push_back({f == 16 ? 1.75 : 1.75 * double(f) / 16, {q[0], q[1], q[2], q[3]}});
  }
  RootRotationTrack reference;
  Require(reference.Build(1.75, decoded), "independent signed-NPS1 decode");
  for (unsigned n = 0; n < 2048; ++n) {
    const double begin = double(n % 71) / 59, end = begin + double(n % 23) / 37;
    Near(track.Delta(begin, end, true).value(), reference.Delta(begin, end, true).value());
  }
  Require(std::ranges::equal(bytes, source.Bytes()), "compressed source not mutated");
  const auto saved = track.Delta(.1, .9, false).value();
  auto copied = track;
  RootRotationTrack assigned;
  assigned = track;
  auto moved = std::move(track);
  Require(!track.KeyCount() && !track.Duration() && !track.Fingerprint() &&
              !track.Delta(0, 0, false),
          "moved-from unbound");
  track = std::move(moved);
  Require(!moved.KeyCount() && !moved.Duration(), "move assignment clears source");
  Require(track.Fingerprint() == copied.Fingerprint() &&
              track.Fingerprint() == assigned.Fingerprint(),
          "owning copies preserve fingerprint");
  Near(copied.Delta(.1, .9, false).value(), saved);
  auto one = Poses(1);
  Require(track.BuildFromPoseStorage(2, one) && track.KeyCount() == 2,
          "single frame stationary endpoints");
  Near(track.Delta(.25, 2000000, true).value(), {});
  std::cout << "ANIMATION_ROOT_ROTATION_MODEL authored=1 shortest=1 replay2048=1 noncommuting=1 "
               "split=1 max_cycles=1 compressed=1 nps1_reference=1 joint_zero=1 source_unchanged=1 "
               "owning=1 copy_move=1 fingerprint=1 one_frame=1\n";
}
void Limits() {
  RootRotationTrack track;
  const std::array original{RootRotationKey{0, {}}, RootRotationKey{1, Axis(0, .8)}};
  Require(track.Build(1, original), "initial retained binding");
  const auto fingerprint = track.Fingerprint();
  const auto saved = track.Delta(.1, .9, false).value();
  for (unsigned fault = 0; fault < 12; ++fault) {
    auto bad = original;
    double duration = 1;
    if (fault == 0)
      duration = 0;
    if (fault == 1)
      duration = 86401;
    if (fault == 2)
      duration = std::numeric_limits<double>::infinity();
    if (fault == 3)
      duration = std::numeric_limits<double>::quiet_NaN();
    if (fault == 4)
      bad[0].seconds = .1;
    if (fault == 5)
      bad[1].seconds = .9;
    if (fault == 6)
      bad[1].seconds = 0;
    if (fault == 7)
      bad[1].rotation = {0, 0, 0, 0};
    if (fault == 8)
      bad[1].rotation = {0, 0, 0, 1e-13F};
    if (fault == 9)
      bad[1].rotation.x = std::numeric_limits<float>::infinity();
    if (fault == 10)
      bad[1].rotation.y = std::numeric_limits<float>::quiet_NaN();
    if (fault == 11)
      bad[0].seconds = -1;
    allocation_failure_after = 0;
    const auto accepted = track.Build(duration, bad);
    allocation_failure_after = -1;
    Require(!accepted && track.Fingerprint() == fingerprint,
            "noalloc invalid key-bound refusal preserves source");
  }
  Require(!track.Build(1, {}) && !track.Build(1, std::span(original).first(1)),
          "empty-one keys refuse");
  std::vector<RootRotationKey> too_many(4097);
  Require(!track.Build(1, too_many), "4097refuse");
  for (const auto interval :
       std::array<std::array<double, 2>, 7>{{{-1, 0},
                                             {1, .5},
                                             {0, 1.01},
                                             {0, 1000001},
                                             {0, std::numeric_limits<double>::infinity()},
                                             {std::numeric_limits<double>::quiet_NaN(), 0},
                                             {0, std::numeric_limits<double>::max()}}})
    Require(!track.Delta(interval[0], interval[1], interval[1] > 2), "invalid interval refuses");
  allocation_failure_after = 0;
  auto identity = track.Delta(1, 1, false);
  auto maximum = track.Delta(.1, 1000000, true);
  auto hash = track.Fingerprint();
  allocation_failure_after = -1;
  Require(identity && maximum && hash == fingerprint, "sample and fingerprint never allocate");
  Near(*identity, {});
  Near(track.Delta(.1, .9, false).value(), saved);
  auto negative = original;
  for (auto &k : negative) {
    auto q = k.rotation;
    k.rotation = {-q.x, -q.y, -q.z, -q.w};
  }
  negative[0].seconds = -0.;
  RootRotationTrack equivalent;
  Require(equivalent.Build(1, negative) && equivalent.Fingerprint() == fingerprint,
          "hemisphere and negative-zero canonical identity");
  const auto high = std::numeric_limits<float>::max();
  const std::array huge{
      RootRotationKey{0, {high, -high, 0, std::numeric_limits<float>::denorm_min()}},
      RootRotationKey{1, {0, 0, 0, high}}};
  Require(equivalent.Build(1, huge), "double normalization avoids float norm overflow");
  Near(equivalent.Delta(0, 1, false).value(), {-float(std::sqrt(.5)), float(std::sqrt(.5)), 0, 0});
  unsigned failures = 0;
  const auto poses = Poses(17);
  RootRotationTrack source;
  Require(source.Build(2, std::array{RootRotationKey{0, {}}, RootRotationKey{2, Axis(2, .4)}}),
          "copy source");
  for (unsigned operation = 0; operation < 3; ++operation) {
    bool finished = false;
    for (long allowed = 0; allowed < 64 && !finished; ++allowed) {
      RootRotationTrack candidate = track;
      const auto before = candidate.Fingerprint();
      allocation_failure_after = allowed;
      try {
        bool ok = true;
        if (operation == 0)
          ok = candidate.Build(2,
                               std::array{RootRotationKey{0, {}}, RootRotationKey{2, Axis(2, .4)}});
        else if (operation == 1)
          ok = candidate.BuildFromPoseStorage(2, poses);
        else
          candidate = source;
        allocation_failure_after = -1;
        Require(ok, "successful allocation sweep");
        finished = true;
      } catch (const std::bad_alloc &) {
        allocation_failure_after = -1;
        ++failures;
        Require(candidate.Fingerprint() == before && candidate.Duration() == 1,
                "whole source preserved on allocation failure");
        Near(candidate.Delta(.1, .9, false).value(), saved);
      }
    }
    Require(finished, "allocation sweep finishes within bound");
  }
  Require(failures >= 3, "all three fallible ownership paths exercised");
  AnimationPoseStorage empty;
  Require(!track.BuildFromPoseStorage(1, empty) && track.Fingerprint() == fingerprint,
          "empty compressed preserves track");
  auto largest = Poses(4096, 1);
  Require(equivalent.BuildFromPoseStorage(1, largest) && equivalent.KeyCount() == 4096,
          "4096endpoint extraction");
  auto samples = Poses(2048, 512);
  Require(equivalent.BuildFromPoseStorage(1, samples) && equivalent.KeyCount() == 2048,
          "maximum actual compressed sample count");
  Require(equivalent.Build(1e-6, std::array{RootRotationKey{0, {}}, RootRotationKey{1e-6, {}}}),
          "minimum duration");
  Require(equivalent.Build(86400, std::array{RootRotationKey{0, {}}, RootRotationKey{86400, {}}}),
          "maximum duration");
  Near(equivalent.Delta(0, 86400000000., true).value(), {});
  std::cout << "ANIMATION_ROOT_ROTATION_LIMITS bounds=1 noalloc_refusal=1 sample_noalloc=1 "
               "keys4096=1 max_samples=1 minmax_duration=1 max_cycles=1 huge_norm=1 canonical=1 "
               "build_allocation=1 extract_allocation=1 copy_allocation=1 strong_state=1\n";
}
void Wire() {
  char mode{};
  unsigned count{}, loop{};
  double duration{}, begin{}, end{};
  while (std::cin >> mode >> count >> duration >> begin >> end >> loop) {
    Require(count && count <= 4096, "bounded producer input");
    std::vector<RootRotationKey> keys(count);
    for (auto &k : keys)
      std::cin >> k.seconds >> k.rotation.x >> k.rotation.y >> k.rotation.z >> k.rotation.w;
    RootRotationTrack track;
    AnimationPoseStorage poses;
    bool built = false;
    if (mode == 'P') {
      std::vector<JointPose> values(count * 2);
      for (unsigned n = 0; n < count; ++n) {
        values[n * 2].rotation = keys[n].rotation;
        values[n * 2 + 1].rotation = Axis(2, 2.1);
      }
      Require(poses.Build(2, values), "wire actual compression");
      built = track.BuildFromPoseStorage(duration, poses);
    } else
      built = track.Build(duration, keys);
    Require(built, "wire valid source");
    const auto before = track.Fingerprint();
    allocation_failure_after = 0;
    const auto q = track.Delta(begin, end, bool(loop));
    allocation_failure_after = -1;
    Require(before == track.Fingerprint(), "immutable wire sample");
    std::cout << std::setprecision(17) << "{\"fingerprint\":" << before
              << ",\"keys\":" << track.KeyCount() << ",\"delta\":";
    if (q)
      std::cout << '[' << q->x << ',' << q->y << ',' << q->z << ',' << q->w << ']';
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
