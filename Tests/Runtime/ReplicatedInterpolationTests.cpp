#include "ReplicatedInterpolationTestData.h"
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <limits>
#include <new>
#include <string_view>
namespace {
long allocation_failure_after = -1;
}
// Test-only, caller-thread allocation failure injection. The stream fixtures create no workers.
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
using namespace replicated_interpolation_test;
namespace {
void Model() {
  ReplicatedTransformWorld world(1);
  ReplicatedTransformInterpolation buffer(world, {8});
  Require(buffer.Capture(0) == Error::NoPublishedFrame && buffer.Sample(0).error == Error::NoFrames,
          "explicit empty/unpublished capture state");
  Publish(world, 1, 1, {7, 1}, {0, 0, 0, 0, 0, 0, 1, 1, 2, 3});
  Require(buffer.Capture(0) == Error::None, "first explicit timestamp0 capture");
  const double half = std::sqrt(0.5);
  Publish(world, 1, 2, {7, 1}, {10, 20, 30, 0, 0, half, half, 3, 4, 5});
  Require(buffer.Sample(50).error == Error::SourceNotCaptured,
          "new source cannot silently render stale local lifetimes");
  Require(buffer.Capture(100) == Error::None, "new explicit timestamp capture");
  const auto before = world.World().SaveScene(world.Scene());
  const auto middle = buffer.Sample(50);
  Require(middle.error == Error::None && middle.entities.size() == 1 && !middle.snapped_entities &&
              !middle.clamped,
          "actual same-lifetime interpolation sample");
  const auto pose = middle.entities[0].transform;
  Near(pose.x, 5, "independent midpoint x");
  Near(pose.y, 10, "independent midpoint y");
  Near(pose.z, 15, "independent midpoint z");
  Near(pose.sx, 2, "independent scale x");
  Near(pose.sy, 3, "independent scale y");
  Near(pose.sz, 4, "independent scale z");
  Near(pose.qz, std::sin(std::acos(-1.0) / 8), "independent SLERP z");
  Near(pose.qw, std::cos(std::acos(-1.0) / 8), "independent SLERP w");
  Require(world.World().SaveScene(world.Scene()) == before && world.Current().id == 2,
          "presentation never rewinds authority");
  Require(buffer.Sample(101).clamped && buffer.Sample(0).entities[0].transform.x == 0 &&
              !buffer.Sample(100).clamped,
          "bounded endpoint clamping without extrapolation");
  const auto original_local = world.Resolve(NetworkEntityID{7, 1});
  Publish(world, 1, 3, {7, 2}, {20, 0, 0});
  const auto state = buffer.State();
  Require(buffer.Capture(99) == Error::InvalidTimestamp && buffer.State() == state &&
              buffer.Sample(50).error == Error::SourceNotCaptured,
          "stale host timestamp preserves history and refuses changed source");
  Require(buffer.Capture(200) == Error::None, "corrected timestamp retries same source frame");
  auto sample = buffer.Sample(50);
  Require(sample.entities.size() == 1 &&
              sample.entities[0].binding.network == NetworkEntityID{7, 2} &&
              sample.entities[0].binding.local != *original_local && sample.snapped_entities == 1 &&
              sample.entities[0].transform.x == 20,
          "generation replacement never resurrects older visible identity");
  const auto departed = world.Resolve(NetworkEntityID{7, 2});
  Empty(world, 1, 4);
  Require(buffer.Capture(300) == Error::None && buffer.Sample(150).entities.empty(),
          "latest empty membership suppresses historical departed entities");
  Publish(world, 1, 5, {7, 2}, {30, 0, 0});
  Require(buffer.Capture(400) == Error::None, "same-generation re-entry capture");
  sample = buffer.Sample(200);
  Require(sample.snapped_entities == 1 && sample.entities[0].binding.local != *departed &&
              sample.entities[0].transform.x == 30,
          "same network generation cannot interpolate across different local lifetimes");
  const auto owning = middle;
  Require(world.ResetEpoch(2) && buffer.Sample(400).error == Error::EpochMismatch &&
              !buffer.ResetEpoch(3) && buffer.ResetEpoch(2) && buffer.State().frames == 0,
          "source-first explicit epoch reset clears timeline");
  Require(owning.entities[0].transform.x == 5 && owning.frame == 2,
          "owning samples survive source/buffer mutation");
  ReplicatedTransformWorld mirror(1);
  ReplicatedTransformInterpolation mirrored(mirror);
  Publish(mirror, 1, 1, {1, 1}, {});
  Require(mirrored.Capture(0) == Error::None, "mirror first capture");
  Publish(mirror, 1, 2, {1, 1}, {10, 0, 0, 0, 0, 0, 1, -1, 1, 1});
  Require(mirrored.Capture(100) == Error::None, "mirror changed capture");
  sample = mirrored.Sample(50);
  Require(sample.snapped_entities == 1 && sample.entities[0].transform.x == 10 &&
              sample.entities[0].transform.sx == -1,
          "opposite scale signs snap latest rather than crossing singular zero");
  ReplicatedTransformWorld shortest(1);
  ReplicatedTransformInterpolation arc(shortest);
  Publish(shortest, 1, 1, {1, 1}, {});
  Require(arc.Capture(0) == Error::None, "arc first capture");
  Publish(shortest, 1, 2, {1, 1}, {0, 0, 0, 0, 0, 0, -1});
  Require(arc.Capture(100) == Error::None, "arc second capture");
  sample = arc.Sample(50);
  Near(std::abs(sample.entities[0].transform.qw), 1,
       "antipodal quaternion follows shortest arc without spin");
  std::cout << "NETWORK_REPLICATED_INTERPOLATION_MODEL actual_world=1 explicit_capture=1 lerp=1 "
               "slerp=1 shortest_arc=1 clamp=1 latest_lifetime=1 reentry=1 mirror=1 epoch=1 "
               "owning=1 no_authority_write=1\n";
}
void AllocationRollback() {
  for (bool full : {false, true}) {
    bool completed = false;
    std::size_t failures = 0;
    for (long point = 0; point < 128; ++point) {
      ReplicatedTransformWorld world(1);
      ReplicatedTransformInterpolation buffer(world, {2});
      Publish(world, 1, 1, {1, 1}, {});
      Require(buffer.Capture(0) == Error::None, "allocation first capture");
      if (full) {
        Publish(world, 1, 2, {1, 1}, {10, 0, 0});
        Require(buffer.Capture(100) == Error::None, "allocation full ring setup");
      }
      Publish(world, 1, full ? 3 : 2, {1, 1}, {20, 0, 0});
      const auto state = buffer.State();
      const auto view = world.Current();
      const auto scene = world.World().SaveScene(world.Scene());
      bool threw = false;
      bool accepted = false;
      allocation_failure_after = point;
      try {
        accepted = buffer.Capture(full ? 200 : 100) == Error::None;
      } catch (const std::bad_alloc &) {
        threw = true;
      } catch (...) {
        allocation_failure_after = -1;
        throw;
      }
      allocation_failure_after = -1;
      if (!threw && accepted) {
        completed = true;
        break;
      }
      ++failures;
      Require(buffer.State() == state && world.Current() == view &&
                  world.World().SaveScene(world.Scene()) == scene,
              "failed pose snapshot allocation preserves complete ring and actual source World");
      Require(buffer.Capture(full ? 200 : 100) == Error::None && buffer.State().frames == 2,
              "same capture retries after allocation refusal");
      const auto sample = buffer.Sample(50);
      Near(sample.entities[0].transform.x, full ? 10 : 10,
           "eviction only after complete capture publication");
    }
    Require(completed && failures >= 2,
            "actual World snapshot and retained pose allocation stages covered");
  }
}
void Limits() {
  ReplicatedTransformWorld world(1);
  for (auto capacity : {0U, 1U, 33U}) {
    bool refused = false;
    try {
      ReplicatedTransformInterpolation invalid(world, {capacity});
    } catch (const std::invalid_argument &) {
      refused = true;
    }
    Require(refused, "bounded2..32 history capacity");
  }
  ReplicatedTransformInterpolation buffer(world, {2});
  Publish(world, 1, 1, {1, 1}, {});
  Require(buffer.Capture(0) == Error::None, "limits first capture");
  Require(buffer.Capture(1) == Error::StaleFrame,
          "same authoritative frame cannot fabricate a new capture");
  Publish(world, 1, 2, {1, 1}, {10, 0, 0});
  Require(buffer.Capture(0) == Error::InvalidTimestamp && buffer.Capture(100) == Error::None,
          "strict host timestamps, corrected same frame");
  Publish(world, 1, 3, {1, 1}, {20, 0, 0});
  Require(buffer.Capture(200) == Error::None && buffer.State().frames == 2 &&
              buffer.State().oldest_timestamp == 100 && buffer.State().newest_timestamp == 200,
          "exact oldest eviction from fixed-capacity ring");
  auto sample = buffer.Sample(0);
  Require(sample.clamped && sample.entities[0].transform.x == 10,
          "old request clamps retained oldest only");
  Publish(world, 1, 4, {1, 1}, {30, 0, 0});
  const auto maximum = std::numeric_limits<std::uint64_t>::max();
  Require(buffer.Capture(maximum) == Error::None,
          "terminal host timestamp accepted without addition overflow");
  sample = buffer.Sample(maximum - 1);
  Require(sample.error == Error::None && std::isfinite(sample.entities[0].transform.x) &&
              sample.entities[0].transform.x <= 30 && sample.entities[0].transform.x >= 20,
          "large unsigned interval ratio remains finite and bounded");
  Publish(world, 1, 5, {1, 1}, {40, 0, 0});
  const auto old = buffer.State();
  Require(buffer.Capture(maximum) == Error::InvalidTimestamp &&
              buffer.Capture(1) == Error::InvalidTimestamp && buffer.State() == old &&
              buffer.Sample(maximum).error == Error::SourceNotCaptured,
          "exhausted/backward timestamps cannot rewind or expose uncaptured source");
  Require(world.ResetEpoch(2) && buffer.ResetEpoch(2), "fresh epoch resets timestamp namespace");
  Publish(world, 2, 1, {1, 1}, {});
  Require(buffer.Capture(0) == Error::None, "new epoch allows timestamp0 again");
  const auto state = buffer.State();
  bool threw = false;
  allocation_failure_after = 0;
  try {
    (void)buffer.Sample(0);
  } catch (const std::bad_alloc &) {
    threw = true;
  } catch (...) {
    allocation_failure_after = -1;
    throw;
  }
  allocation_failure_after = -1;
  Require(threw && buffer.State() == state && buffer.Sample(0).error == Error::None,
          "sample allocation exception never mutates capture history");
  AllocationRollback();
  ReplicatedTransformInterpolation max_buffer(world, {32});
  for (unsigned i = 2; i <= 34; ++i) {
    Publish(world, 2, i, {1, 1}, {double(i), 0, 0});
    Require(max_buffer.Capture(i) == Error::None, "maximum32 frame ring capture");
  }
  Require(max_buffer.State().frames == 32 && max_buffer.State().oldest_timestamp == 3,
          "exact32 frame capacity and wrap");
  std::cout << "NETWORK_REPLICATED_INTERPOLATION_LIMITS frames32=1 eviction=1 timestamps=1 "
               "stale_source=1 uint64_max=1 epoch_clock=1 allocation=1 sample_failure=1\n";
}
void Emit() {
  ReplicatedTransformWorld world(1);
  ReplicatedTransformInterpolation buffer(world);
  Publish(world, 1, 1, {7, 1}, {0, 0, 0, 0, 0, 0, 1, 1, 2, 3});
  Require(buffer.Capture(0) == Error::None, "oracle initial capture");
  const auto half = std::sqrt(0.5);
  Publish(world, 1, 2, {7, 1}, {10, 20, 30, 0, 0, half, half, 3, 4, 5});
  Require(buffer.Capture(100) == Error::None, "oracle final capture");
  std::cout << std::setprecision(17) << '[';
  bool first = true;
  for (auto time : {0ULL, 25ULL, 50ULL, 75ULL, 100ULL, 101ULL,
                    std::numeric_limits<unsigned long long>::max()}) {
    const auto s = buffer.Sample(time);
    Require(s.error == Error::None && s.entities.size() == 1, "oracle actual sample");
    const auto &p = s.entities[0];
    if (!first)
      std::cout << ',';
    first = false;
    std::cout << '[' << time << ',' << s.epoch << ',' << s.frame << ',' << s.left_timestamp << ','
              << s.right_timestamp << ',' << int(s.clamped) << ',' << s.snapped_entities << ','
              << p.binding.network.index << ',' << p.binding.network.generation << ','
              << p.binding.local << ",[";
    const auto &t = p.transform;
    const std::array values{t.x, t.y, t.z, t.qx, t.qy, t.qz, t.qw, t.sx, t.sy, t.sz};
    for (unsigned i = 0; i < values.size(); ++i) {
      if (i)
        std::cout << ',';
      std::cout << values[i];
    }
    std::cout << "]]";
  }
  std::cout << "]\n";
}
} // namespace
int main(int argc, char **argv) {
  try {
    const std::string_view mode = argc > 1 ? argv[1] : "model";
    if (mode == "model")
      Model();
    else if (mode == "limits")
      Limits();
    else if (mode == "--samples")
      Emit();
    else
      Require(false, "unknown replicated interpolation mode");
    return 0;
  } catch (const std::exception &e) {
    allocation_failure_after = -1;
    std::cerr << e.what() << '\n';
    return 1;
  }
}
