#include "Nexora/Animation/ClipEvents.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace nexora::animation;
namespace {
void Require(bool ok, const char *message) {
  if (!ok)
    throw std::runtime_error(message);
}
std::vector<ClipEventOccurrence> Reference(std::span<const ClipEventKey> raw, double duration,
                                           double begin, double end) {
  std::vector<ClipEventOccurrence> expected;
  // Exhaustively enumerate sixteen cycles independently of the production pre-count/bounds.
  for (std::uint32_t cycle = 0; cycle < 16; ++cycle)
    for (const auto &key : raw) {
      const auto absolute = std::fma(double(cycle), duration, key.seconds);
      if (absolute > begin && absolute <= end)
        expected.push_back({key.id, key.payload, key.seconds, absolute - begin, cycle});
    }
  std::ranges::sort(expected, [](const auto &a, const auto &b) {
    if (a.cycle != b.cycle)
      return a.cycle < b.cycle;
    if (a.clip_seconds != b.clip_seconds)
      return a.clip_seconds < b.clip_seconds;
    return a.id < b.id;
  });
  return expected;
}
void DenseAndBoundaries() {
  const std::array keys{ClipEventKey{.75, 9, 900}, ClipEventKey{.25, 4, 400},
                        ClipEventKey{0, 1, 100}, ClipEventKey{.25, 3, 300}};
  ClipEventTrack track;
  Require(track.Build(1, true, keys), "own canonical track");
  for (unsigned interval = 0; interval < 4096; ++interval) {
    const double begin = double(interval % 32) / 32;
    const double end = begin + double((interval * 13) % 129) / 16;
    auto actual = track.Collect(begin, end);
    Require(actual && *actual == Reference(keys, 1, begin, end),
            "dense independent exhaustive occurrence enumeration");
  }
  for (double duration : {.1, .3, 1e-6, 86400.}) {
    auto scaled = keys;
    for (auto &key : scaled)
      key.seconds *= duration;
    ClipEventTrack fractional;
    Require(fractional.Build(duration, true, scaled), "fractional/extreme duration track");
    for (unsigned cycle = 1; cycle <= 8; ++cycle) {
      const double end = double(cycle) * duration;
      for (double boundary : {std::nextafter(end, 0), end, std::nextafter(end, end * 2)}) {
        const auto expected = Reference(scaled, duration, .75 * duration, boundary);
        Require(fractional.Collect(.75 * duration, boundary) == expected,
                "fused occurrence timestamps and exact nonbinary seam ordering");
        Require(fractional.Collect(.75 * duration, boundary,
                                   std::max(std::size_t{1}, expected.size())) == expected &&
                    (expected.size() <= 1 ||
                     !fractional.Collect(.75 * duration, boundary, expected.size() - 1)),
                "preflight count equals actual fused boundary output exactly");
      }
    }
  }
  const auto seam = track.Collect(.75, 1.25);
  Require(seam && seam->size() == 3 && (*seam)[0].id == 1 && (*seam)[0].cycle == 1 &&
              (*seam)[0].elapsed_seconds == .25 && (*seam)[1].id == 3 && (*seam)[2].id == 4,
          "start exclusion, seam-zero and co-timed key-ID ordering");
  Require(track.Collect(0, 0)->empty(), "bootstrap does not synthesize zero-time events");
  auto exact = track.Collect(0, .25);
  Require(exact && exact->size() == 2 && (*exact)[0].id == 3 && (*exact)[1].id == 4,
          "inclusive exact end and canonical ties");
  Require(track.Collect(.25, std::nextafter(.25, 1))->empty(), "exclusive exact start");
  Require(track.Collect(std::nextafter(.25, 0), .25)->size() == 2,
          "adjacent floating begin preserves next event");
  Require(track.Collect(.75, std::nextafter(1., 0))->empty() && track.Collect(.75, 1)->size() == 1,
          "adjacent seam end does not emit early");
  auto reordered = keys;
  std::reverse(reordered.begin(), reordered.end());
  ClipEventTrack other;
  Require(other.Build(1, true, reordered) && other.Collect(0, 3.75) == track.Collect(0, 3.75),
          "input authoring order does not change output");
  const std::array endpoint{ClipEventKey{0, 1, 0}, ClipEventKey{1, 2, 0}};
  ClipEventTrack nonloop;
  Require(nonloop.Build(1, false, endpoint) && nonloop.Collect(0, 1)->size() == 1 &&
              nonloop.Collect(1, 1)->empty() && !nonloop.Collect(0, 1.01),
          "nonloop endpoint emitted exactly once, no implicit wrap/clamp");
  const auto retained = *seam;
  track = {};
  Require(retained[0].id == 1 && retained[2].payload == 400,
          "result data owns event identity/payload beyond track destruction");
}
void ValidationAndQuotas() {
  ClipEventTrack track;
  Require(!track.Collect(0, 1), "unbuilt refuses");
  const std::array keys{ClipEventKey{0, 7, 70}, ClipEventKey{.5, 8, 80}};
  Require(track.Build(1, true, keys), "valid baseline");
  const auto expected = track.Collect(.25, 2);
  auto RefusedBuild = [&](double duration, bool loop, std::span<const ClipEventKey> invalid) {
    Require(!track.Build(duration, loop, invalid) && track.Duration() == 1 && track.Looping() &&
                track.Collect(.25, 2) == expected,
            "bad build preserves all old authored data");
  };
  RefusedBuild(0, true, keys);
  RefusedBuild(std::nextafter(1e-6, 0), true, keys);
  RefusedBuild(std::nextafter(86400., std::numeric_limits<double>::infinity()), true, keys);
  RefusedBuild(std::numeric_limits<double>::infinity(), true, keys);
  RefusedBuild(std::numeric_limits<double>::quiet_NaN(), true, keys);
  for (auto key : std::array{ClipEventKey{.1, 0, 0}, ClipEventKey{1, 9, 0}, ClipEventKey{-.1, 9, 0},
                             ClipEventKey{std::numeric_limits<double>::infinity(), 9, 0},
                             ClipEventKey{std::numeric_limits<double>::quiet_NaN(), 9, 0}}) {
    const std::array invalid{keys[0], key};
    RefusedBuild(1, true, invalid);
  }
  const std::array duplicate{ClipEventKey{.1, 7, 0}, ClipEventKey{.2, 7, 1}};
  RefusedBuild(1, true, duplicate);
  Require(!track.Collect(-.1, 1) && !track.Collect(.5, .25) && !track.Collect(1, 2) &&
              !track.Collect(0, std::numeric_limits<double>::infinity()) &&
              !track.Collect(0, std::numeric_limits<double>::quiet_NaN()) &&
              !track.Collect(0, 1, 0) && !track.Collect(0, 1, 4097) && !track.Collect(0, 1000001),
          "invalid intervals and hard limits refuse");
  Require(track.Collect(0, 2, 4)->size() == 4 && !track.Collect(0, 2, 3),
          "exact event budget passes, one less rejects without truncation");
  std::vector<ClipEventKey> maximum;
  for (std::uint64_t id = 1; id <= ClipEventTrack::MaximumKeys; ++id)
    maximum.push_back({.5, id, id * 3});
  Require(track.Build(1, true, maximum) && track.Collect(0, .5, 4096)->size() == 4096 &&
              !track.Collect(0, .5, 4095),
          "exact hard key/output limits");
  maximum.push_back({.5, 4097, 0});
  Require(!track.Build(1, true, maximum) && track.KeyCount() == 4096,
          "hard key overflow preserves old valid track");
  ClipEventTrack empty;
  Require(empty.Build(1, true, {}) && empty.Collect(0, 1000000)->empty() &&
              !empty.Collect(0, 1000001),
          "empty million-cycle interval has bounded work");
  const std::array zero{ClipEventKey{-0., 1, 1}};
  Require(track.Build(1, true, zero) && track.Collect(0, 4096, 4096)->size() == 4096 &&
              !track.Collect(0, 4097, 4096),
          "many cycles preflight quota without per-cycle scanning");
  const auto event = track.Collect(0, 1);
  Require(event && event->size() == 1 && !std::signbit((*event)[0].clip_seconds),
          "canonical signed-zero key");
  Require(empty.Build(1e-6, true, {}) && empty.Build(86400, false, {}),
          "exact compatible root-duration limits");
}
} // namespace
int main() {
  try {
    DenseAndBoundaries();
    ValidationAndQuotas();
    std::cout << "CLIP_EVENT_TRACK intervals=4096 independent=1 boundaries=1 canonical=1 quotas=1 "
                 "empty_cycles=1 owning=1 transactional=1\n";
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
  return 0;
}
