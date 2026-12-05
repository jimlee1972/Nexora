#include "EventFixture.h"
#include <iostream>

using namespace nexora::animation;
using namespace nexora::test_motion_events;
namespace {
MotionMatchingFrame Step(MotionMatchingRuntime &r, std::uint64_t tick, double seconds,
                         float feature = 0, std::uint64_t required = 1) {
  const std::array values{feature};
  auto f = r.Update({1, values, required}, tick, seconds);
  Require(f.has_value(), "accepted actual selected event interval");
  return std::move(*f);
}
void SelectedIntervals() {
  Fixture f;
  auto r = std::make_unique<MotionMatchingRuntime>();
  Require(f.Bind(*r), "own event clips");
  auto boot = Step(*r, 1, 0);
  Require(boot.events.empty(), "bootstrap cannot synthesize start event");
  auto first = Step(*r, 2, .5);
  Require(IDs(first.events) == std::vector<std::uint64_t>{11, 12} &&
              first.events[0].elapsed_seconds == .25 && first.events[1].elapsed_seconds == .5,
          "selected first half-open interval and actual offsets");
  Near(first.clip_displacement.x, 1, "root and event interval agree");
  auto wrap = Step(*r, 3, .5);
  Require(IDs(wrap.events) == std::vector<std::uint64_t>{13, 10} && wrap.events[1].cycle == 1,
          "zero-time loop event occurs exactly at next seam");
  Near(wrap.clip_time, 0, "actual normalized loop clock");
  auto after = Step(*r, 4, .75);
  Require(IDs(after.events) == std::vector<std::uint64_t>{11, 12, 13},
          "next normalized interval does not re-emit old seam");
  auto switched = Step(*r, 5, .25, 11, 2);
  Require(switched.clip == 2 && switched.switched &&
              IDs(switched.events) == std::vector<std::uint64_t>{22},
          "switch samples only new selected .5-to-.75, never skipped source/target prefixes");
  Near(switched.clip_displacement.z, .75, "switch event and root share selected interval");
  auto ended = Step(*r, 6, .5, 11, 2);
  Require(IDs(ended.events) == std::vector<std::uint64_t>{23} && ended.clip_time == 1,
          "clamped nonloop duration event");
  Require(Step(*r, 7, .5, 11, 2).events.empty() && Step(*r, 8, 0, 11, 2).events.empty(),
          "clamp and paused ticks do not repeat endpoint");
  auto clone = r->Clone();
  r->Reset();
  Require(Step(*r, 9, 0, 11, 2).events.empty() && Step(*clone, 9, 0, 0, 1).events.empty(),
          "reset/zero-time selection seeks never synthesize events");
  r.reset();
  f.clips.clear();
  f.samples.clear();
  Require(IDs(Step(*clone, 10, .25).events) == std::vector<std::uint64_t>{11},
          "clone retains owned event tracks after original teardown");
  Require(IDs(first.events) == std::vector<std::uint64_t>{11, 12} && first.events[1].payload == 3,
          "output event vectors survive update/reset/clone/destruction");
}
void BudgetsAndAdmission() {
  Fixture looping;
  looping.config.maximum_step_seconds = 4;
  MotionMatchingRuntime multiwrap;
  Require(looping.Bind(multiwrap), "multi-cycle playback fixture");
  Step(multiwrap, 1, 0);
  auto crossed = Step(multiwrap, 2, 2.5);
  Require(IDs(crossed.events) ==
                  std::vector<std::uint64_t>{11, 12, 13, 10, 11, 12, 13, 10, 11, 12} &&
              crossed.events[3].cycle == 1 && crossed.events[7].cycle == 2,
          "actual multiwrap playback preserves chronological repeated-key identities");
  Near(crossed.clip_displacement.x, 5, "multiwrap root/event intervals stay aligned");
  Near(crossed.clip_time, .5, "multiwrap local clock");
  Fixture f;
  f.config.maximum_events_per_update = 1;
  MotionMatchingRuntime r;
  Require(f.Bind(r), "bounded event configuration");
  Step(r, 1, 0);
  const std::array query{0.F};
  Require(!r.Update({1, query, 1}, 2, .5) && r.LastTick() == 1 && r.CurrentTime() == 0,
          "event overflow rejects whole playback without consuming tick or dropping prefix");
  auto retry = Step(r, 2, .25);
  Require(IDs(retry.events) == std::vector<std::uint64_t>{11}, "same-tick budget retry");
  Require(IDs(Step(r, 3, .25).events) == std::vector<std::uint64_t>{12},
          "unplayed interval was not silently lost");
  auto RefusedBind = [&] {
    Require(!f.Bind(r, 2) && r.Generation() == 1 && r.LastTick() == 3 && r.CurrentTime() == .5,
            "invalid event asset/config preserves bound generation and playback");
  };
  f.config.maximum_events_per_update = 0;
  RefusedBind();
  f.config.maximum_events_per_update = 4097;
  RefusedBind();
  f.config.maximum_events_per_update = 256;
  f.clips[0].events.emplace();
  RefusedBind();
  Require(f.clips[0].events->Build(2, true, {}), "mismatched duration fixture");
  RefusedBind();
  Require(f.clips[0].events->Build(1, false, {}), "mismatched loop fixture");
  RefusedBind();
  f.clips[0].events.reset();
  f.clips[1].events.reset();
  Require(f.Bind(r, 2), "absent optional tracks preserve old event-free playback");
  Require(Step(r, 4, 0).events.empty() && Step(r, 5, .5).events.empty(),
          "no implicit authored events");
}
} // namespace
int main() {
  try {
    SelectedIntervals();
    BudgetsAndAdmission();
    std::cout << "MOTION_MATCHING_EVENTS selected_interval=1 loops=1 switch_seek=1 clamp=1 "
                 "no_bootstrap=1 quotas=1 atomic=1 clone=1 owned=1\n";
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
  return 0;
}
