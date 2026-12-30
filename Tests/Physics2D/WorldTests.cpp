#include "Nexora/Foundation/CheckpointOwners.h"
#include "Nexora/Physics2D/Codec.h"
#include "Nexora/Physics2D/World.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <thread>
using namespace nexora::physics2d;
namespace {
void Check(bool value, const char *text) {
  if (!value)
    throw std::runtime_error(text);
}
void Step(World &world, unsigned count) {
  for (unsigned i = 0; i < count; ++i)
    Check(world.Advance(world.Settings().step) == 1U, "fixed step");
}
void OwnerAllocation() {
  nexora::detail::CheckpointOwners ids;
  Check(!ids.Reclaim(0) && !ids.Reclaim(UINT64_MAX), "reserved identities");
  auto future = ids.Reclaim(2);
  Check(future && !ids.Reclaim(2), "duplicate live reservation");
  auto branch = future;
  future.reset();
  Check(!ids.Reclaim(2), "reload lost its lease");
  branch.reset();
  Check(*ids.Allocate() == 1 && *ids.Allocate() == 3, "reused an imported identity");
  Check(ids.Reclaim(UINT64_MAX - 1) && *ids.Allocate() == 4, "import exhausted owner sequence");
}
void ReplacementOwners() {
  auto source = std::make_unique<World>();
  auto a = source->CreateBody({});
  BodyDef body;
  body.position = {2, 0};
  auto b = source->CreateBody(body);
  Check(a && b, "replacement bodies");
  JointDef def;
  def.a = *a;
  def.b = *b;
  def.length = 2;
  auto joint = source->CreateJoint(def);
  auto saved = source->Checkpoint();
  Check(joint && saved, "replacement checkpoint");
  auto branch = source->Fork();
  source.reset();
  World candidate;
  auto provisional = candidate.CreateBody({});
  Check(provisional && !candidate.RestorePlayerCheckpoint(*saved) &&
            candidate.ReadBody(*provisional),
        "adopted an owner held by a reload fork");
  branch.reset();
  Check(!candidate.RestoreCheckpoint(*saved) && !candidate.RestorePlayerCheckpoint(*saved + "x") &&
            candidate.ReadBody(*provisional),
        "strict or malformed restore changed candidate");
  Check(candidate.RestorePlayerCheckpoint(*saved) && candidate.ReadBody(*a) &&
            candidate.ReadJoint(*joint) && !candidate.ReadBody(*provisional),
        "could not resume saved logical handles");
  World another;
  Check(!another.RestorePlayerCheckpoint(*saved), "live player identity claimed twice");
}
void Checkpoint() {
  World world;
  BodyDef body;
  const auto a = world.CreateBody(body);
  body.position = {2, 0};
  const auto hole = world.CreateBody(body);
  body.position = {4, 0};
  const auto b = world.CreateBody(body);
  Check(a && b && hole && world.DestroyBody(*hole), "checkpoint bodies");
  JointDef joint;
  joint.a = *a;
  joint.b = *b;
  joint.length = 4;
  const auto j = world.CreateJoint(joint);
  const auto half = world.Settings().step / 2;
  Check(j && world.Advance(half) == 0 && world.ApplyForce(*a, {0, 100}, {0, 0}), "pending force");
  const auto bytes = world.Checkpoint();
  Check(bytes && world.DestroyBody(*b) && !world.RestoreCheckpoint(*bytes + "x") &&
            !world.ReadBody(*b),
        "invalid snapshot published");
  Check(world.RestoreCheckpoint(*bytes) && world.ReadJoint(*j) && !world.ReadBody(*hole) &&
            world.Advance(half) == 1 && world.ReadBody(*a)->velocity.y > 0,
        "restore solver progress");
  body.position = {2, 0};
  const auto reused = world.CreateBody(body);
  Check(reused && reused->index == hole->index && reused->generation != hole->generation,
        "slot reuse");
}
void SolverContinuation() {
  World world;
  BodyDef floor;
  floor.type = BodyType::Static;
  floor.position.y = -.5F;
  floor.fixtures[0].halfExtent = {10, .5F};
  const auto ground = world.CreateBody(floor);
  BodyDef dynamic;
  dynamic.position = {0, .51F};
  const auto body = world.CreateBody(dynamic);
  Check(ground && body && world.ReplaceBody(*body, dynamic), "solver history setup");
  Check(world.SetMass(*body, 1, .2F, {}) && world.ApplyTorque(*body, .001F, true, true),
        "history mutations");
  Step(world, 18);
  const auto saved = world.CheckpointWithHistory();
  Check(saved && saved->starts_with("NXH1 "), "solver history missing");
  auto continuation = [&] {
    for (unsigned i = 0; i < 100; ++i) {
      Step(world, 1);
      if (i == 50)
        Check(world.ApplyForce(*body, {0, 3}, {0, .5F}, true, true), "wake resting body");
    }
    return world.CheckpointWithHistory();
  };
  const auto uninterrupted = continuation();
  auto damaged = *saved;
  damaged.back() = 'x';
  Check(uninterrupted && !world.RestoreCheckpoint(damaged) &&
            world.CheckpointWithHistory() == uninterrupted,
        "history corruption published");
  Check(world.RestoreCheckpoint(*saved) && world.CheckpointWithHistory() == saved &&
            continuation() == uninterrupted,
        "continued solver state diverged");
  const auto split = saved->find(' ', 5);
  const auto legacy = saved->substr(split + 1, std::stoull(saved->substr(5, split - 5)));
  Check(world.RestoreCheckpoint(legacy) && !world.CheckpointWithHistory() &&
            world.Checkpoint().has_value(),
        "logical legacy fallback");
}
void Contacts() {
  World world;
  BodyDef floor;
  floor.type = BodyType::Static;
  floor.position.y = -.5F;
  floor.fixtures[0].halfExtent = {10, .5F};
  const auto ground = world.CreateBody(floor);
  BodyDef dynamic;
  dynamic.position = {0, 4};
  const auto body = world.CreateBody(dynamic);
  Check(ground && body, "rigid-body creation");
  bool began{}, ended{};
  for (unsigned i = 0; i < 240; ++i) {
    Step(world, 1);
    for (const auto &event : world.Events())
      began |= event.kind == EventKind::ContactBegin;
  }
  auto state = *world.ReadBody(*body);
  Check(began && std::abs(state.position.y - .5F) < .025 && std::abs(state.velocity.y) < .01,
        "gravity/contact solver did not settle on floor");
  Check(!state.awake, "rigid body never slept");
  auto fork = world.Fork();
  Check(fork && fork->ReadBody(*body) && fork->BodyCount() == 2, "reload branch logical handles");
  Step(world, 1);
  Step(*fork, 1);
  Check(std::ranges::none_of(fork->Events(),
                             [](const auto &event) {
                               return event.kind == EventKind::ContactBegin ||
                                      event.kind == EventKind::ContactEnd;
                             }),
        "resting reload emitted a false contact edge");
  Step(world, 60);
  Step(*fork, 60);
  auto detached = fork->Fork();
  Check(detached && detached->DestroyBody(*body), "destroy touching body");
  const auto pending = detached->Checkpoint();
  Check(pending && detached->RestoreCheckpoint(*pending), "restore pending contact end");
  Step(*detached, 1);
  Check(std::ranges::any_of(detached->Events(),
                            [](const auto &event) { return event.kind == EventKind::ContactEnd; }),
        "lost pending contact end");
  Check(std::abs(world.ReadBody(*body)->position.y - fork->ReadBody(*body)->position.y) < .01,
        "reload branch changed resting body");
  Check(world.ApplyForce(*body, {0, 10}, {0, .5F}, true), "impulse");
  Step(world, 10);
  for (const auto &event : world.Events())
    ended |= event.kind == EventKind::ContactEnd;
  Check(world.ReadBody(*body)->position.y > 1 && fork->ReadBody(*body)->position.y < .53,
        "impulse or branch storage isolation");
  const auto endedContact = [](const World &branch) {
    return std::ranges::any_of(
        branch.Events(), [](const auto &event) { return event.kind == EventKind::ContactEnd; });
  };
  auto removed = fork->Fork();
  Check(removed->DestroyBody(*ground), "resting fork ground teardown");
  Step(*removed, 1);
  Check(endedContact(*removed), "destroyed body retained reconstructed contact");
  auto filtered = fork->Fork();
  auto replacementDef = *filtered->Definition(*body);
  replacementDef.fixtures[0].filter.mask = 0;
  Check(filtered->ReplaceBody(*body, replacementDef), "resting fixture replacement");
  Step(*filtered, 1);
  Check(endedContact(*filtered), "replaced fixture retained reconstructed contact");
  auto moved = *fork->ReadBody(*body);
  moved.position.y = 4;
  Check(fork->WriteBody(*body, moved), "sleeping teleport");
  Step(*fork, 1);
  Check(endedContact(*fork), "teleported body retained reconstructed contact");
  Step(*fork, 1);
  Check(!endedContact(*fork), "reconstructed contact ended more than once");
  static_cast<void>(ended);
  const auto before = *world.ReadBody(*body);
  Check(!world.Advance(1000) && !world.Advance(-1) &&
            !world.ApplyForce(*body, {std::numeric_limits<float>::quiet_NaN(), 0}, {}) &&
            world.ReadBody(*body)->position.y == before.position.y,
        "invalid command mutated simulation");
  bool rejected{};
  std::thread foreign([&] {
    try {
      static_cast<void>(world.BodyCount());
    } catch (const std::logic_error &) {
      rejected = true;
    }
  });
  foreign.join();
  Check(rejected, "foreign owner thread admitted");
  Check(world.DestroyBody(*body) && !world.ReadBody(*body), "stale body handle");
  const auto replacement = world.CreateBody(dynamic);
  Check(replacement && replacement->index == body->index &&
            replacement->generation != body->generation && !world.ApplyTorque(*body, 1),
        "body generation alias");
}
void SensorsAndQueries() {
  World world({{0, 0}});
  BodyDef sensor;
  sensor.type = BodyType::Static;
  sensor.fixtures[0].sensor = true;
  const auto trigger = world.CreateBody(sensor);
  BodyDef dynamic;
  dynamic.position = {-2, 0};
  dynamic.velocity = {3, 0};
  dynamic.fixtures[0].kind = ShapeKind::Circle;
  dynamic.fixtures[0].radius = .2F;
  const auto body = world.CreateBody(dynamic);
  Check(trigger && body, "sensor fixture");
  bool begin{}, end{};
  for (unsigned i = 0; i < 100; ++i) {
    Step(world, 1);
    for (const auto &event : world.Events()) {
      begin |= event.kind == EventKind::SensorBegin;
      end |= event.kind == EventKind::SensorEnd;
    }
  }
  Check(begin && end && std::abs(world.ReadBody(*body)->velocity.x - 3) < .001,
        "sensor contact response or event edges");
  const auto ray = world.Raycast({-4, 0}, {4, 0});
  Check(ray && ray->size() == 2 && ray->front().body == *trigger &&
            ray->front().fraction < ray->back().fraction,
        "ordered native ray hits");
  QueryFilter filter;
  filter.includeSensors = false;
  Check(world.Raycast({-4, 0}, {4, 0}, filter)->size() == 1, "query sensor filtering");
  filter.exclude = *body;
  Check(world.Raycast({-4, 0}, {4, 0}, filter)->empty(), "query body exclusion");
  Fixture query;
  query.kind = ShapeKind::Circle;
  query.radius = .1F;
  Check(world.Overlap(query)->size() == 1 && world.Sweep(query, {-4, 0}, {4, 0})->size() == 2,
        "native shape overlap/cast");
  Check(world.Sweep(query, {0, 0}, {4, 0})->front().fraction == 0, "sweep initial overlap");
  Check(world.SetMass(*body, 2, 1, {}) && world.ApplyTorque(*body, 2, true) &&
            std::abs(world.ReadBody(*body)->angularVelocity - 2) < .001,
        "explicit mass/inertia/torque");
  Check(world.ApplyForce(*body, {0, 120}, world.ReadBody(*body)->position), "queued force");
  auto fork = world.Fork();
  Step(world, 1);
  Step(*fork, 1);
  Check(std::abs(world.ReadBody(*body)->velocity.y - fork->ReadBody(*body)->velocity.y) < .001,
        "pending force lost during reload");
}
void ShapesAndCcd() {
  World world({{0, 0}});
  BodyDef wall;
  wall.type = BodyType::Static;
  wall.fixtures[0].halfExtent = {.01F, 10};
  Check(bool(world.CreateBody(wall)), "CCD wall");
  BodyDef bullet;
  bullet.position = {-1, 0};
  bullet.velocity = {200, 0};
  bullet.bullet = true;
  bullet.fixtures[0].kind = ShapeKind::Circle;
  bullet.fixtures[0].radius = .02F;
  const auto handle = world.CreateBody(bullet);
  Check(bool(handle), "CCD bullet");
  Step(world, 1);
  Check(world.ReadBody(*handle)->position.x < 0, "bullet tunneled through thin wall");
  for (const auto kind : {ShapeKind::Capsule, ShapeKind::Polygon, ShapeKind::Chain}) {
    BodyDef body;
    body.type = BodyType::Static;
    body.position = {-3, 3};
    body.fixtures[0].kind = kind;
    auto &fixture = body.fixtures[0];
    if (kind == ShapeKind::Capsule)
      fixture.vertices = {{-.5F, 0}, {.5F, 0}};
    else if (kind == ShapeKind::Polygon)
      fixture.vertices = {{-.5F, -.5F}, {.5F, -.5F}, {0, .5F}};
    else
      fixture.vertices = {{2, 0}, {1, 0}, {-1, 0}, {-2, 0}};
    const auto created = world.CreateBody(body);
    Check(created && !world.Raycast({-3, 5}, {-3, 1})->empty(),
          "native capsule/polygon/chain geometry");
    Check(world.DestroyBody(*created), "shape teardown");
  }
  Fixture invalid;
  invalid.kind = ShapeKind::Polygon;
  invalid.vertices = {{0, 0}, {1, 0}, {.2F, .2F}, {0, 1}};
  Check(!ValidateFixture(invalid), "concave polygon admitted as convex");
}
void ForcedGroupQueries() {
  for (const auto kind : {ShapeKind::Circle, ShapeKind::Box, ShapeKind::Capsule, ShapeKind::Polygon,
                          ShapeKind::Chain}) {
    World world({{0, 0}});
    BodyDef target;
    target.type = BodyType::Static;
    auto &shape = target.fixtures.front();
    shape.kind = kind;
    shape.filter = {0, 0, 7};
    if (kind == ShapeKind::Capsule)
      shape.vertices = {{-.5F, 0}, {.5F, 0}};
    else if (kind == ShapeKind::Polygon)
      shape.vertices = {{-.5F, -.5F}, {.5F, -.5F}, {0, .5F}};
    else if (kind == ShapeKind::Chain)
      shape.vertices = {{2, 0}, {1, 0}, {-1, 0}, {-2, 0}};
    const auto body = world.CreateBody(target);
    Check(bool(body), "forced-group fixture");
    QueryFilter filter;
    filter.collision = {0, 0, 7};
    Fixture probe;
    probe.kind = ShapeKind::Circle;
    probe.radius = .1F;
    const auto ray = world.Raycast({0, 3}, {0, -3}, filter);
    const auto overlap = world.Overlap(probe, {}, 0, filter);
    const auto sweep = world.Sweep(probe, {0, 3}, {0, -3}, 0, filter);
    Check(ray && ray->size() == 1 && overlap && overlap->size() == 1 && sweep &&
              sweep->size() == 1 && sweep->front().fraction > 0 && sweep->front().fraction < .5F,
          "positive group did not override zero category/mask in queries");
    Check(world.Raycast({0, 3}, {0, -3})->empty(), "zero mask ignored without matching group");
    auto disabled = *world.ReadBody(*body);
    disabled.enabled = false;
    Check(world.WriteBody(*body, disabled) && world.Raycast({0, 3}, {0, -3}, filter)->empty() &&
              world.Overlap(probe, {}, 0, filter)->empty() &&
              world.Sweep(probe, {0, 3}, {0, -3}, 0, filter)->empty(),
          "positive-group query admitted disabled body");
  }
}
void ForcedGroupResponse() {
  for (const bool sensor : {false, true})
    for (const bool matching : {false, true}) {
      World world({{0, 0}});
      BodyDef wall;
      wall.type = BodyType::Static;
      wall.fixtures[0].halfExtent = {.1F, 5};
      wall.fixtures[0].filter = {0, matching ? 0 : UINT64_MAX, 9};
      wall.fixtures[0].sensor = sensor;
      wall.fixtures[0].restitution = 1;
      Check(bool(world.CreateBody(wall)), "positive-group wall");
      BodyDef ball;
      ball.position = {-2, 0};
      ball.velocity = {5, 0};
      ball.fixtures[0].kind = ShapeKind::Circle;
      ball.fixtures[0].radius = .2F;
      ball.fixtures[0].restitution = 1;
      ball.fixtures[0].filter = matching ? Filter{0, 0, 9} : Filter{};
      const auto body = world.CreateBody(ball);
      Check(bool(body), "positive-group ball");
      bool begin{}, end{};
      for (unsigned i = 0; i < 60; ++i) {
        Step(world, 1);
        for (const auto &event : world.Events()) {
          begin |= event.kind == (sensor ? EventKind::SensorBegin : EventKind::ContactBegin);
          end |= event.kind == (sensor ? EventKind::SensorEnd : EventKind::ContactEnd);
        }
      }
      const auto state = *world.ReadBody(*body);
      Check(begin == matching && (!sensor || end == matching) &&
                (matching && !sensor ? state.velocity.x < -4.9F : state.velocity.x > 4.9F),
            "positive group response/sensor edges did not preserve logical zero bits");
    }
}
void Codec() {
  BodyDef body;
  body.type = BodyType::Kinematic;
  body.position = {2, 3};
  body.velocity = {4, 5};
  body.angle = .7F;
  body.angularVelocity = .8F;
  body.linearDamping = .9F;
  body.angularDamping = .4F;
  body.gravityScale = .2F;
  body.sleepThreshold = .6F;
  body.bullet = true;
  body.fixedRotation = true;
  body.enableSleep = false;
  body.awake = false;
  body.enabled = false;
  Fixture polygon;
  polygon.kind = ShapeKind::Polygon;
  polygon.vertices = {{0, 0}, {1, 0}, {0, 1}};
  polygon.center = {.5F, .6F};
  polygon.angle = .7F;
  polygon.density = 2;
  polygon.friction = .2F;
  polygon.restitution = .3F;
  polygon.rollingResistance = .1F;
  polygon.tangentSpeed = -2;
  polygon.filter = {3, 7, -2};
  polygon.sensor = true;
  body.fixtures.push_back(polygon);
  const auto bytes = EncodeBody(body);
  const auto decoded = DecodeBody(bytes);
  Check(decoded && EncodeBody(*decoded) == bytes, "portable rigid-body codec roundtrip");
  auto truncated = bytes;
  truncated.pop_back();
  Check(!DecodeBody(truncated), "truncated body component admitted");
  auto invalid = bytes;
  invalid[12] = std::byte{255};
  Check(!DecodeBody(invalid), "unknown rigid-body flags admitted");
}
void Joints() {
  World world({{0, 0}});
  BodyDef ground;
  ground.type = BodyType::Static;
  const auto a = world.CreateBody(ground);
  BodyDef moving;
  moving.position = {1, 0};
  const auto b = world.CreateBody(moving);
  Check(a && b, "joint bodies");
  for (unsigned kind = 0; kind < 8; ++kind) {
    JointDef joint;
    joint.kind = static_cast<JointKind>(kind);
    joint.a = *a;
    joint.b = *b;
    joint.length = 1;
    joint.target = {1, 0};
    const auto handle = world.CreateJoint(joint);
    Check(handle && world.ReadJoint(*handle) && world.JointCount() == 1, "joint kind creation");
    Step(world, 5);
    const auto reaction = *world.ReadJoint(*handle);
    Check(std::isfinite(reaction.force.x) && std::isfinite(reaction.torque),
          "joint solver reaction");
    auto fork = world.Fork();
    Check(fork->ReadJoint(*handle).has_value(), "joint reload identity");
    Check(world.DestroyJoint(*handle) && !world.ReadJoint(*handle), "stale joint handle");
    auto body = *world.ReadBody(*b);
    body.position = {1, 0};
    body.velocity = {};
    body.angle = body.angularVelocity = 0;
    body.awake = true;
    Check(world.WriteBody(*b, body), "joint reset");
  }
  JointDef joint;
  joint.a = *a;
  joint.b = *b;
  const auto handle = world.CreateJoint(joint);
  Check(handle && world.DestroyBody(*b) && !world.ReadJoint(*handle) && !world.JointCount(),
        "destroyed body retained dangling joint");
}
void ConstraintDynamics() {
  {
    World world;
    BodyDef anchor;
    anchor.type = BodyType::Static;
    const auto a = world.CreateBody(anchor);
    BodyDef bob;
    bob.position = {1, 0};
    const auto b = world.CreateBody(bob);
    JointDef distance;
    distance.a = *a;
    distance.b = *b;
    const auto joint = world.CreateJoint(distance);
    Check(bool(joint), "pendulum joint");
    Step(world, 300);
    const auto pose = *world.ReadBody(*b);
    Check(std::abs(std::hypot(pose.position.x, pose.position.y) - 1) < .02F &&
              pose.position.y < -.1F,
          "distance constraint failed under gravity");
  }
  {
    World world({{0, 0}});
    BodyDef anchor;
    anchor.type = BodyType::Static;
    const auto a = world.CreateBody(anchor);
    const auto b = world.CreateBody({});
    JointDef motor;
    motor.kind = JointKind::Revolute;
    motor.a = *a;
    motor.b = *b;
    motor.motor = true;
    motor.motorSpeed = 2;
    motor.maxMotorTorque = 100;
    Check(bool(world.CreateJoint(motor)), "revolute motor");
    Step(world, 60);
    const auto pose = *world.ReadBody(*b);
    Check(std::abs(pose.angularVelocity - 2) < .02F && pose.angle > 1.5F &&
              std::hypot(pose.position.x, pose.position.y) < .01F,
          "motor failed to drive constrained rotation");
  }
  for (const bool filtered : {false, true}) {
    World world({{0, 0}});
    BodyDef wall;
    wall.type = BodyType::Static;
    wall.fixtures[0].halfExtent = {.1F, 5};
    wall.fixtures[0].restitution = 1;
    Check(bool(world.CreateBody(wall)), "bounce wall");
    BodyDef ball;
    ball.position = {-2, 0};
    ball.velocity = {5, 0};
    ball.fixtures[0].kind = ShapeKind::Circle;
    ball.fixtures[0].radius = .2F;
    ball.fixtures[0].restitution = 1;
    if (filtered)
      ball.fixtures[0].filter.mask = 0;
    const auto b = world.CreateBody(ball);
    Step(world, 60);
    const auto pose = *world.ReadBody(*b);
    Check(filtered ? pose.position.x > 2 && pose.velocity.x > 4.9F
                   : pose.position.x < -2 && pose.velocity.x < -4.9F,
          "collision filtering or restitution response");
  }
}
} // namespace
int main() {
  try {
    OwnerAllocation();
    ReplacementOwners();
    Checkpoint();
    SolverContinuation();
    Contacts();
    SensorsAndQueries();
    ShapesAndCcd();
    ForcedGroupQueries();
    ForcedGroupResponse();
    Joints();
    ConstraintDynamics();
    Codec();
    std::cout
        << "PASS Box2D rigid bodies, contacts, CCD, shapes, joints, queries and reload isolation\n";
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
