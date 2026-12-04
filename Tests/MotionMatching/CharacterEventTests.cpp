#include "EventFixture.h"
#include "Nexora/MotionMatchingIntegration/CharacterRuntime.h"
#include <iostream>
#include <limits>

using namespace nexora;
using namespace nexora::animation;
using namespace nexora::animation::integration;
using namespace nexora::runtime;
using namespace nexora::test_motion_events;
namespace {
MotionMatchingCharacterFrame Step(MotionMatchingCharacterRuntime &r, CharacterState &state,
                                  const PhysicsWorld &world, const CharacterController &controller,
                                  std::uint64_t tick, double seconds, float feature = 0,
                                  std::uint64_t required = 1) {
  const std::array values{feature};
  auto frame = r.Tick(state, {1, values, required}, tick, seconds, 0, world, controller);
  Require(frame.has_value(), "actual character event update");
  return std::move(*frame);
}
bool Same(const CharacterState &a, const CharacterState &b) {
  return a.position == b.position && a.velocity == b.velocity && a.ground == b.ground &&
         a.ground_body == b.ground_body && a.crouched == b.crouched;
}
void HoldAndCollision() {
  Fixture f;
  MotionMatchingCharacterRuntime r;
  Require(f.Bind(r), "actual event owner");
  PhysicsWorld world;
  Require(world.AddBody({1, {-100, -1, -100}, {100, 0, 100}, false, false, {}}), "actual floor");
  Require(world.AddBody({2, {1, 0, -10}, {2, 3, 10}, false, false, {}}), "actual wall");
  CharacterController controller;
  CharacterState actor;
  Require(Step(r, actor, world, controller, 1, 0).animation.events.empty(), "no bootstrap events");
  auto hit = Step(r, actor, world, controller, 2, .5);
  Require(hit.movement.actual_motion.x < hit.movement.requested_motion.x &&
              IDs(hit.animation.events) == std::vector<std::uint64_t>{11, 12},
          "accepted authored events survive collision-limited actual movement");
  const auto position = actor.position;
  for (std::uint64_t tick = 3; tick <= 5; ++tick) {
    auto held = r.Tick(actor, {}, tick, .75, 0, world, controller, false, {1000, 1000, 1000});
    Require(held && held->streaming_pending && held->animation.tick == 2 &&
                held->animation.events.empty() && actor.position == position &&
                r.CurrentTime() == .5,
            "copied last-frame events are cleared during unavailable-query streaming holds");
  }
  auto resumed = Step(r, actor, world, controller, 6, .25);
  Require(IDs(resumed.animation.events) == std::vector<std::uint64_t>{13},
          "resume emits only current interval, no held-time catch-up");
  Require(IDs(Step(r, actor, world, controller, 7, .25).animation.events) ==
              std::vector<std::uint64_t>{10},
          "single seam occurrence after resume");
  auto switched = Step(r, actor, world, controller, 8, .25, 11, 2);
  Require(IDs(switched.animation.events) == std::vector<std::uint64_t>{22},
          "inertial switch keeps selected clip event authority");
  r.Reset();
  Require(Step(r, actor, world, controller, 9, 0, 11, 2).animation.events.empty(),
          "reset/bootstrap seek does not manufacture skipped event prefix");
  Require(f.Bind(r, 2) && !r.Tick(actor, {}, 9, 0, 0, world, controller),
          "new generation cannot reopen old event tick");
  Require(Step(r, actor, world, controller, 10, 0).animation.events.empty(),
          "rebind bootstrap empty");
  std::optional<MotionMatchingCharacterFrame> retained;
  {
    MotionMatchingCharacterRuntime scoped;
    Require(f.Bind(scoped), "temporary event owner");
    Step(scoped, actor, world, controller, 11, 0);
    retained = Step(scoped, actor, world, controller, 12, .25);
  }
  Require(IDs(retained->animation.events) == std::vector<std::uint64_t>{11} &&
              IDs(hit.animation.events) == std::vector<std::uint64_t>{11, 12},
          "owning output events survive all later lifetimes");
}
void AtomicMotorAndQuota() {
  Fixture f;
  MotionMatchingCharacterRuntime r, control;
  Require(f.Bind(r) && f.Bind(control), "independent event control");
  PhysicsWorld world;
  CharacterController controller;
  CharacterState actor, untouched;
  Step(r, actor, world, controller, 1, 0);
  Step(control, untouched, world, controller, 1, 0);
  const std::array query{0.F};
  actor.position.x = std::numeric_limits<double>::max();
  const auto before = actor;
  Require(!r.Tick(actor, {1, query, 1}, 2, 1, 0, world, controller, true,
                  {std::numeric_limits<double>::max(), 0, 0}) &&
              Same(actor, before) && r.LastTick() == 1 && r.CurrentTime() == 0,
          "actual motor refusal publishes no actor, event cursor or clock state");
  actor = {};
  auto retry = Step(r, actor, world, controller, 2, .25);
  auto expected = Step(control, untouched, world, controller, 2, .25);
  Require(Same(actor, untouched) && retry.animation.events == expected.animation.events &&
              IDs(retry.animation.events) == std::vector<std::uint64_t>{11} &&
              retry.animation.pose.skinning_matrices == expected.animation.pose.skinning_matrices,
          "same-tick retry matches untouched control's exact events/root/visible history");
  const auto accepted = actor;
  Require(!r.Tick(actor, {1, query, 1}, 2, .25, 0, world, controller) && Same(actor, accepted),
          "duplicate tick cannot emit or apply again");
  f.config.maximum_events_per_update = 1;
  MotionMatchingCharacterRuntime bounded;
  actor = {};
  Require(f.Bind(bounded), "bounded event owner");
  Step(bounded, actor, world, controller, 1, 0);
  const auto initial = actor;
  Require(!bounded.Tick(actor, {1, query, 1}, 2, .5, 0, world, controller) &&
              Same(actor, initial) && bounded.LastTick() == 1 && bounded.CurrentTime() == 0,
          "event overflow refuses before actual actor/clock publication");
  Require(IDs(Step(bounded, actor, world, controller, 2, .25).animation.events) ==
              std::vector<std::uint64_t>{11},
          "quota retry emits complete original prefix");
}
} // namespace
int main() {
  try {
    HoldAndCollision();
    AtomicMotorAndQuota();
    std::cout << "MOTION_MATCHING_CHARACTER_EVENTS actual_collision=1 holds=1 resume=1 switch=1 "
                 "motor_rollback=1 quota_rollback=1 same_tick=1 owned=1\n";
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
  return 0;
}
