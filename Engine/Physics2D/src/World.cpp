#include "Nexora/Physics2D/World.h"
#include "Nexora/Foundation/CheckpointLimits.h"
#include "Nexora/Foundation/CheckpointOwners.h"
#include "Nexora/Physics2D/Codec.h"
#include <algorithm>
#include <box2d/box2d.h>
#include <charconv>
#include <cmath>
#include <iomanip>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <tuple>

namespace nexora::physics2d {
namespace {
bool Number(double v, double limit = 1000000) { return std::isfinite(v) && std::abs(v) <= limit; }
bool Vector(Vec2 v) { return Number(v.x) && Number(v.y); }
b2Vec2 Native(Vec2 v) { return {v.x, v.y}; }
Vec2 Value(b2Vec2 v) { return {v.x, v.y}; }
b2Filter Native(Filter f) {
  // Native query/sensor trees have no positive-group override. Keep those proxies
  // discoverable; private contact filtering and copied sensor/query results use logical bits.
  return {f.group > 0 && !f.category ? UINT64_MAX : f.category, f.group > 0 ? UINT64_MAX : f.mask,
          f.group};
}
std::size_t ShapeCount(const BodyDef &body) {
  std::size_t count{};
  for (const auto &fixture : body.fixtures)
    count +=
        fixture.kind == ShapeKind::Chain ? fixture.vertices.size() - (fixture.loop ? 0 : 3) : 1;
  return count;
}
nexora::detail::CheckpointOwners &Owners() {
  static nexora::detail::CheckpointOwners owners;
  return owners;
}
b2SurfaceMaterial Material(const Fixture &f) {
  auto result = b2DefaultSurfaceMaterial();
  result.friction = f.friction;
  result.restitution = f.restitution;
  result.rollingResistance = f.rollingResistance;
  result.tangentSpeed = f.tangentSpeed;
  return result;
}
std::vector<b2Vec2> Vertices(const Fixture &f) {
  std::vector<b2Vec2> result;
  const auto rotation = b2MakeRot(f.angle);
  for (auto v : f.vertices)
    result.push_back(b2Add(Native(f.center), b2RotateVector(rotation, Native(v))));
  return result;
}
std::optional<b2ShapeProxy> Proxy(const Fixture &f, Vec2 position, float angle) {
  if (!ValidateFixture(f) || f.kind == ShapeKind::Chain || !Vector(position) || !Number(angle))
    return {};
  std::vector<b2Vec2> points;
  float radius{};
  if (f.kind == ShapeKind::Circle) {
    points.push_back(Native(f.center));
    radius = f.radius;
  } else if (f.kind == ShapeKind::Box) {
    const auto polygon =
        b2MakeOffsetBox(f.halfExtent.x, f.halfExtent.y, Native(f.center), b2MakeRot(f.angle));
    points.assign(polygon.vertices, polygon.vertices + polygon.count);
  } else {
    points = Vertices(f);
    radius = f.kind == ShapeKind::Capsule ? f.radius : 0;
  }
  const auto rotation = b2MakeRot(angle);
  for (auto &p : points)
    p = b2Add(Native(position), b2RotateVector(rotation, p));
  return b2MakeProxy(points.data(), static_cast<int>(points.size()), radius);
}

} // namespace
bool ValidateFixture(const Fixture &f) noexcept {
  if (static_cast<unsigned>(f.kind) > 4 || !Vector(f.center) || !Vector(f.halfExtent) ||
      !Number(f.radius) || !Number(f.angle) || !Number(f.density) || f.density < 0 ||
      !Number(f.friction) || f.friction < 0 || !Number(f.restitution, 1) || f.restitution < 0 ||
      !Number(f.rollingResistance) || f.rollingResistance < 0 || !Number(f.tangentSpeed) ||
      f.vertices.size() > 64)
    return false;
  for (auto point : f.vertices)
    if (!Vector(point))
      return false;
  if (f.kind == ShapeKind::Circle)
    return f.radius > .0001F && f.vertices.empty();
  if (f.kind == ShapeKind::Box)
    return f.halfExtent.x > .0001F && f.halfExtent.y > .0001F && f.vertices.empty();
  if (f.kind == ShapeKind::Capsule)
    return f.radius > .0001F && f.vertices.size() == 2 &&
           std::hypot(f.vertices[0].x - f.vertices[1].x, f.vertices[0].y - f.vertices[1].y) > .001F;
  if (f.kind == ShapeKind::Polygon) {
    if (f.vertices.size() < 3 || f.vertices.size() > 8)
      return false;
    b2Vec2 points[8]{};
    for (std::size_t i = 0; i < f.vertices.size(); ++i)
      points[i] = Native(f.vertices[i]);
    const auto hull = b2ComputeHull(points, static_cast<int>(f.vertices.size()));
    return hull.count == static_cast<int>(f.vertices.size()) && b2ValidateHull(&hull);
  }
  if (f.sensor || f.vertices.size() < 4)
    return false;
  for (std::size_t i = 1; i < f.vertices.size(); ++i)
    if (std::hypot(f.vertices[i].x - f.vertices[i - 1].x, f.vertices[i].y - f.vertices[i - 1].y) <
        .01F)
      return false;
  return !f.loop || std::hypot(f.vertices.front().x - f.vertices.back().x,
                               f.vertices.front().y - f.vertices.back().y) >= .01F;
}
bool ValidateBody(const BodyDef &d) noexcept {
  if (static_cast<unsigned>(d.type) > 2 || !Vector(d.position) || !Vector(d.velocity) ||
      !Number(d.angle) || !Number(d.angularVelocity) || !Number(d.linearDamping) ||
      d.linearDamping < 0 || !Number(d.angularDamping) || d.angularDamping < 0 ||
      !Number(d.gravityScale) || !Number(d.sleepThreshold) || d.sleepThreshold < 0 ||
      d.fixtures.size() > 64)
    return false;
  for (const auto &f : d.fixtures)
    if (!ValidateFixture(f) || (d.type == BodyType::Dynamic && f.kind == ShapeKind::Chain))
      return false;
  return true;
}
bool ValidateWorld(const WorldDef &d) noexcept {
  return Vector(d.gravity) && Number(d.step) && d.step >= .001 && d.step <= .1 && d.substeps >= 1 &&
         d.substeps <= 16 && d.maxSteps >= 1 && d.maxSteps <= 64;
}
namespace {
// Replay validated public operations to recover Box2D's private contact and sleep state.
// This stream never contains native IDs, pointers, padding or raw solver memory.
struct SolverHistory {
  static constexpr std::size_t Limit = 16U << 20;
  static constexpr std::uint64_t WorkLimit = 64000000;
  std::string data;
  std::uint64_t work{};
  bool enabled = true;
  void Drop() noexcept {
    enabled = false;
    std::string{}.swap(data);
  }
  bool Charge(std::uint64_t units) noexcept {
    if (units > WorkLimit - work) {
      Drop();
      return false;
    }
    work += units;
    return true;
  }
  void Put(char c) { data.push_back(c); }
  void Put(bool b) { Put(b ? '1' : '0'); }
  void Put(Handle h) { Fields(h.owner, h.index, h.generation); }
  void Put(Vec2 v) { Fields(v.x, v.y); }
  void Put(const WorldDef &d) { Fields(d.gravity, d.step, d.substeps, d.maxSteps); }
  void Put(const BodyDef &d) {
    auto bytes = EncodeBody(d);
    if (bytes.empty() || bytes.size() > 65536) {
      Drop();
      return;
    }
    Put(bytes.size());
    Put(' ');
    data.append(reinterpret_cast<const char *>(bytes.data()), bytes.size());
  }
  void Put(const BodyState &b) {
    Fields(b.position, b.velocity, b.angle, b.angularVelocity, b.awake, b.enabled);
  }
  void Put(const JointDef &j) {
    Fields(unsigned(j.kind), j.a, j.b, j.anchorA, j.anchorB, j.axis, j.target, j.referenceAngle,
           j.length, j.minimum, j.maximum, j.hertz, j.dampingRatio, j.motorSpeed, j.maxMotorForce,
           j.maxMotorTorque, j.maxForce, j.maxTorque, j.correctionFactor, j.collideConnected,
           j.spring, j.limit, j.motor);
  }
  template <class T> void Put(T value) {
    char buffer[64];
    const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value);
    if (result.ec != std::errc{})
      Drop();
    else
      data.append(buffer, result.ptr);
  }
  void Fields(const auto &...values) { ((Put(' '), Put(values)), ...); }
  void Record(char op, std::uint64_t cost, const auto &...values) noexcept {
    if (!enabled || !Charge(cost))
      return;
    try {
      Put(op);
      Fields(values...);
      Put('\n');
      if (!enabled || data.size() > Limit)
        Drop();
    } catch (...) {
      Drop();
    }
  }
};

} // namespace
struct World::State final {
  SolverHistory history;
  std::uint64_t Complexity() const { return 1 + bodies.size() + joints.size() + shapes.size(); }
  struct Force {
    Vec2 force{}, point{};
    bool wake{};
  };
  struct Torque {
    float value{};
    bool wake{};
  };
  struct Body {
    std::uint32_t generation{1};
    bool live{};
    BodyDef definition{};
    b2BodyId native{};
    std::vector<Force> forces;
    std::vector<Torque> torques;
    std::optional<b2MassData> massOverride{};
  };
  struct Joint {
    std::uint32_t generation{1};
    bool live{};
    JointDef definition{};
    b2JointId native{};
  };
  struct Shape {
    Handle body;
    std::uint32_t fixture;
    bool sensor;
  };
  using Pair = std::tuple<bool, Handle, std::uint32_t, Handle, std::uint32_t>;
  WorldDef definition;
  using Lease = nexora::detail::CheckpointOwners::Lease;
  Lease bodyLease, jointLease;
  std::uint64_t bodyOwner, jointOwner;
  std::thread::id thread{std::this_thread::get_id()};
  b2WorldId native{};
  std::vector<Body> bodies;
  std::vector<Joint> joints;
  std::map<std::uint64_t, Shape> shapes;
  std::map<Pair, ContactEvent> touching;
  // Box2D does not rebuild sleeping contact manifolds in a newly reconstructed World.
  // Retain known unchanged sleeping pairs until native contacts or a mutation supersede them.
  std::set<Pair> reconstructedContacts;
  void InvalidateReconstructedContacts(Handle body) {
    std::erase_if(reconstructedContacts, [&](const Pair &pair) {
      return std::get<1>(pair) == body || std::get<3>(pair) == body;
    });
  }
  std::vector<ContactEvent> events;
  double accumulator{};
  std::size_t bodyCount{}, jointCount{}, pendingForces{};
  bool AcceptContact(b2ShapeId a, b2ShapeId b) const {
    const auto first = shapes.find(b2StoreShapeId(a)), second = shapes.find(b2StoreShapeId(b));
    if (first == shapes.end() || second == shapes.end())
      return false;
    const auto *bodyA = Find(first->second.body), *bodyB = Find(second->second.body);
    if (!bodyA || !bodyB)
      return false;
    const auto &filterA = bodyA->definition.fixtures[first->second.fixture].filter;
    const auto &filterB = bodyB->definition.fixtures[second->second.fixture].filter;
    if (filterA.group && filterA.group == filterB.group)
      return filterA.group > 0;
    return (filterA.category & filterB.mask) && (filterB.category & filterA.mask);
  }
  explicit State(WorldDef d, Lease body = {}, Lease joint = {})
      : definition(d), bodyLease(body ? std::move(body) : Owners().Allocate()),
        jointLease(joint ? std::move(joint) : Owners().Allocate()), bodyOwner(*bodyLease),
        jointOwner(*jointLease) {
    if (!ValidateWorld(d))
      throw std::invalid_argument("Invalid Physics2D World settings");
    auto def = b2DefaultWorldDef();
    def.gravity = Native(d.gravity);
    def.workerCount = 0;
    native = b2CreateWorld(&def);
    if (!b2World_IsValid(native))
      throw std::runtime_error("Physics2D World allocation failed");
    b2World_SetCustomFilterCallback(
        native,
        [](b2ShapeId a, b2ShapeId b, void *context) {
          return static_cast<const State *>(context)->AcceptContact(a, b);
        },
        this);
    // Reconstructed reload branches do not inherit undocumented contact impulse caches.
    b2World_EnableWarmStarting(native, false);
    history.Record('C', 1, d);
  }
  ~State() {
    if (b2World_IsValid(native))
      b2DestroyWorld(native);
  }
  void Check() const {
    if (thread != std::this_thread::get_id())
      throw std::logic_error("Physics2D owner thread required");
  }
  Body *Find(Handle h) {
    return h.owner == bodyOwner && h.index < bodies.size() && bodies[h.index].live &&
                   bodies[h.index].generation == h.generation
               ? &bodies[h.index]
               : nullptr;
  }
  const Body *Find(Handle h) const { return const_cast<State *>(this)->Find(h); }
  Joint *FindJoint(Handle h) {
    return h.owner == jointOwner && h.index < joints.size() && joints[h.index].live &&
                   joints[h.index].generation == h.generation
               ? &joints[h.index]
               : nullptr;
  }
  const Joint *FindJoint(Handle h) const { return const_cast<State *>(this)->FindJoint(h); }
  Handle BodyHandle(std::size_t i) const {
    return {bodyOwner, static_cast<std::uint32_t>(i), bodies[i].generation};
  }
  b2BodyId MakeBody(const BodyDef &d, Handle handle) {
    auto def = b2DefaultBodyDef();
    def.type = static_cast<b2BodyType>(d.type);
    def.position = Native(d.position);
    def.rotation = b2MakeRot(d.angle);
    def.linearVelocity = Native(d.velocity);
    def.angularVelocity = d.angularVelocity;
    def.linearDamping = d.linearDamping;
    def.angularDamping = d.angularDamping;
    def.gravityScale = d.gravityScale;
    def.sleepThreshold = d.sleepThreshold;
    def.isBullet = d.bullet;
    def.fixedRotation = d.fixedRotation;
    def.enableSleep = d.enableSleep;
    def.isAwake = d.awake;
    def.isEnabled = d.enabled;
    const auto id = b2CreateBody(native, &def);
    try {
      for (std::size_t i = 0; i < d.fixtures.size(); ++i) {
        const auto &f = d.fixtures[i];
        auto shape = b2DefaultShapeDef();
        shape.material = Material(f);
        shape.density = f.density;
        shape.filter = Native(f.filter);
        shape.isSensor = f.sensor;
        shape.enableSensorEvents = true;
        shape.enableContactEvents = true;
        shape.enableHitEvents = true;
        b2ShapeId created{};
        if (f.kind == ShapeKind::Circle) {
          const b2Circle circle{Native(f.center), f.radius};
          created = b2CreateCircleShape(id, &shape, &circle);
        } else if (f.kind == ShapeKind::Box) {
          const auto box =
              b2MakeOffsetBox(f.halfExtent.x, f.halfExtent.y, Native(f.center), b2MakeRot(f.angle));
          created = b2CreatePolygonShape(id, &shape, &box);
        } else {
          const auto points = Vertices(f);
          if (f.kind == ShapeKind::Capsule) {
            const b2Capsule capsule{points[0], points[1], f.radius};
            created = b2CreateCapsuleShape(id, &shape, &capsule);
          } else if (f.kind == ShapeKind::Polygon) {
            const auto hull = b2ComputeHull(points.data(), static_cast<int>(points.size()));
            const auto polygon = b2MakePolygon(&hull, 0);
            created = b2CreatePolygonShape(id, &shape, &polygon);
          } else {
            auto chain = b2DefaultChainDef();
            chain.points = points.data();
            chain.count = static_cast<int>(points.size());
            chain.filter = Native(f.filter);
            chain.isLoop = f.loop;
            chain.enableSensorEvents = true;
            const auto material = Material(f);
            chain.materials = &material;
            chain.materialCount = 1;
            const auto createdChain = b2CreateChain(id, &chain);
            std::vector<b2ShapeId> segments(
                static_cast<std::size_t>(b2Chain_GetSegmentCount(createdChain)));
            const auto count = b2Chain_GetSegments(createdChain, segments.data(),
                                                   static_cast<int>(segments.size()));
            for (int segment = 0; segment < count; ++segment)
              shapes.emplace(b2StoreShapeId(segments[static_cast<std::size_t>(segment)]),
                             Shape{handle, static_cast<std::uint32_t>(i), false});
            continue;
          }
        }
        if (!b2Shape_IsValid(created))
          throw std::runtime_error("Physics2D shape creation failed");
        shapes.emplace(b2StoreShapeId(created),
                       Shape{handle, static_cast<std::uint32_t>(i), f.sensor});
      }
    } catch (...) {
      b2DestroyBody(id);
      std::erase_if(shapes, [&](const auto &entry) { return entry.second.body == handle; });
      throw;
    }
    return id;
  }
  struct Query {
    const State &state;
    QueryFilter filter;
    std::vector<Hit> &hits;
    bool Accept(b2ShapeId id, Hit &hit) const {
      const auto shape = state.shapes.find(b2StoreShapeId(id));
      if (shape == state.shapes.end() || shape->second.body == filter.exclude ||
          (!filter.includeSensors && shape->second.sensor))
        return false;
      const auto *body = state.Find(shape->second.body);
      if (!body || !b2Body_IsEnabled(body->native))
        return false;
      const auto &collision = body->definition.fixtures[shape->second.fixture].filter;
      const auto &request = filter.collision;
      if (request.group && request.group == collision.group) {
        if (request.group < 0)
          return false;
      } else if (!(request.category & collision.mask) || !(collision.category & request.mask))
        return false;
      hit.body = shape->second.body;
      hit.fixture = shape->second.fixture;
      return true;
    }
  };
  b2JointId MakeJoint(const JointDef &);
  void CollectEvents();
};
b2JointId World::State::MakeJoint(const JointDef &j) {
  const auto a = Find(j.a)->native, b = Find(j.b)->native;
  const auto initialize = [&](auto &d) {
    d.bodyIdA = a;
    d.bodyIdB = b;
    if constexpr (requires { d.collideConnected; })
      d.collideConnected = j.collideConnected;
    if constexpr (requires { d.localAnchorA; }) {
      d.localAnchorA = Native(j.anchorA);
      d.localAnchorB = Native(j.anchorB);
    }
    if constexpr (requires { d.localAxisA; })
      d.localAxisA = Native(j.axis);
    if constexpr (requires { d.referenceAngle; })
      d.referenceAngle = j.referenceAngle;
    if constexpr (requires { d.enableSpring; }) {
      d.enableSpring = j.spring;
      d.hertz = j.hertz;
      d.dampingRatio = j.dampingRatio;
    }
    if constexpr (requires { d.enableLimit; })
      d.enableLimit = j.limit;
    if constexpr (requires { d.enableMotor; }) {
      d.enableMotor = j.motor;
      d.motorSpeed = j.motorSpeed;
    }
  };
  switch (j.kind) {
  case JointKind::Distance: {
    auto d = b2DefaultDistanceJointDef();
    initialize(d);
    d.length = j.length;
    d.minLength = j.minimum;
    d.maxLength = j.maximum;
    d.maxMotorForce = j.maxMotorForce;
    return b2CreateDistanceJoint(native, &d);
  }
  case JointKind::Revolute: {
    auto d = b2DefaultRevoluteJointDef();
    initialize(d);
    d.lowerAngle = j.minimum;
    d.upperAngle = j.maximum;
    d.targetAngle = j.target.x;
    d.maxMotorTorque = j.maxMotorTorque;
    return b2CreateRevoluteJoint(native, &d);
  }
  case JointKind::Prismatic: {
    auto d = b2DefaultPrismaticJointDef();
    initialize(d);
    d.lowerTranslation = j.minimum;
    d.upperTranslation = j.maximum;
    d.targetTranslation = j.target.x;
    d.maxMotorForce = j.maxMotorForce;
    return b2CreatePrismaticJoint(native, &d);
  }
  case JointKind::Weld: {
    auto d = b2DefaultWeldJointDef();
    initialize(d);
    d.linearHertz = d.angularHertz = j.spring ? j.hertz : 0;
    d.linearDampingRatio = d.angularDampingRatio = j.dampingRatio;
    return b2CreateWeldJoint(native, &d);
  }
  case JointKind::Wheel: {
    auto d = b2DefaultWheelJointDef();
    initialize(d);
    d.lowerTranslation = j.minimum;
    d.upperTranslation = j.maximum;
    d.maxMotorTorque = j.maxMotorTorque;
    return b2CreateWheelJoint(native, &d);
  }
  case JointKind::Motor: {
    auto d = b2DefaultMotorJointDef();
    initialize(d);
    d.linearOffset = Native(j.target);
    d.angularOffset = j.referenceAngle;
    d.maxForce = j.maxForce;
    d.maxTorque = j.maxTorque;
    d.correctionFactor = j.correctionFactor;
    return b2CreateMotorJoint(native, &d);
  }
  case JointKind::Mouse: {
    auto d = b2DefaultMouseJointDef();
    initialize(d);
    d.target = Native(j.target);
    d.hertz = j.hertz;
    d.dampingRatio = j.dampingRatio;
    d.maxForce = j.maxForce;
    return b2CreateMouseJoint(native, &d);
  }
  case JointKind::Filter: {
    auto d = b2DefaultFilterJointDef();
    initialize(d);
    return b2CreateFilterJoint(native, &d);
  }
  }
  return {};
}
void World::State::CollectEvents() {
  std::map<Pair, ContactEvent> current;
  const auto add = [&](b2ShapeId a, b2ShapeId b, bool sensor, Vec2 point, Vec2 normal) {
    const auto first = shapes.find(b2StoreShapeId(a)), second = shapes.find(b2StoreShapeId(b));
    if (first == shapes.end() || second == shapes.end() || !AcceptContact(a, b))
      return;
    auto sa = first->second, sb = second->second;
    if (!sensor && std::tie(sa.body, sa.fixture) > std::tie(sb.body, sb.fixture)) {
      std::swap(sa, sb);
      normal = {-normal.x, -normal.y};
    }
    current.try_emplace(Pair{sensor, sa.body, sa.fixture, sb.body, sb.fixture},
                        ContactEvent{sensor ? EventKind::SensorBegin : EventKind::ContactBegin,
                                     sa.body, sb.body, sa.fixture, sb.fixture, point, normal});
  };
  for (const auto &body : bodies)
    if (body.live) {
      std::vector<b2ContactData> contacts(
          static_cast<std::size_t>(b2Body_GetContactCapacity(body.native)));
      const auto count =
          b2Body_GetContactData(body.native, contacts.data(), static_cast<int>(contacts.size()));
      for (int i = 0; i < count; ++i) {
        const auto &contact = contacts[static_cast<std::size_t>(i)];
        const auto point =
            contact.manifold.pointCount ? Value(contact.manifold.points[0].point) : Vec2{};
        add(contact.shapeIdA, contact.shapeIdB, false, point, Value(contact.manifold.normal));
      }
    }
  for (const auto &[stored, shape] : shapes)
    if (shape.sensor) {
      const auto id = b2LoadShapeId(stored);
      std::vector<b2ShapeId> overlaps(static_cast<std::size_t>(b2Shape_GetSensorCapacity(id)));
      const auto count =
          b2Shape_GetSensorOverlaps(id, overlaps.data(), static_cast<int>(overlaps.size()));
      for (int i = 0; i < count; ++i)
        if (b2Shape_IsValid(overlaps[static_cast<std::size_t>(i)]))
          add(id, overlaps[static_cast<std::size_t>(i)], true, {}, {});
    }
  std::erase_if(reconstructedContacts, [&](const Pair &pair) {
    if (current.contains(pair))
      return true;
    const auto *a = Find(std::get<1>(pair)), *b = Find(std::get<3>(pair));
    if (!a || !b || !b2Body_IsEnabled(a->native) || !b2Body_IsEnabled(b->native) ||
        b2Body_IsAwake(a->native) || b2Body_IsAwake(b->native))
      return true;
    const auto previous = touching.find(pair);
    if (previous == touching.end())
      return true;
    current.emplace(pair, previous->second);
    return false;
  });
  for (const auto &[pair, previous] : touching)
    if (!current.contains(pair)) {
      auto event = previous;
      event.kind = std::get<0>(pair) ? EventKind::SensorEnd : EventKind::ContactEnd;
      events.push_back(event);
    }
  for (const auto &[pair, event] : current)
    if (!touching.contains(pair))
      events.push_back(event);
  const auto hits = b2World_GetContactEvents(native);
  for (int i = 0; i < hits.hitCount; ++i) {
    const auto &hit = hits.hitEvents[i];
    const auto a = shapes.find(b2StoreShapeId(hit.shapeIdA)),
               b = shapes.find(b2StoreShapeId(hit.shapeIdB));
    if (a != shapes.end() && b != shapes.end())
      events.push_back({EventKind::Hit, a->second.body, b->second.body, a->second.fixture,
                        b->second.fixture, Value(hit.point), Value(hit.normal), hit.approachSpeed});
  }
  touching.swap(current);
}
World::World(WorldDef definition) : state_(std::make_unique<State>(definition)) {}
World::World(std::unique_ptr<State> state) : state_(std::move(state)) {}
World::~World() = default;
std::optional<Handle> World::CreateBody(const BodyDef &definition) {
  auto &s = *state_;
  s.Check();
  if (!ValidateBody(definition) || s.bodyCount >= 4096 ||
      ShapeCount(definition) > 65536 - s.shapes.size())
    return {};
  std::size_t index{};
  while (index < s.bodies.size() &&
         (s.bodies[index].live || s.bodies[index].generation == UINT32_MAX))
    ++index;
  State::Body record;
  record.live = true;
  record.definition = definition;
  if (index < s.bodies.size())
    record.generation = s.bodies[index].generation;
  else
    s.bodies.reserve(index + 1);
  const Handle handle{s.bodyOwner, static_cast<std::uint32_t>(index), record.generation};
  record.native = s.MakeBody(definition, handle);
  if (!definition.awake)
    b2Body_SetAwake(record.native, false);
  if (index == s.bodies.size())
    s.bodies.push_back(std::move(record));
  else
    s.bodies[index] = std::move(record);
  ++s.bodyCount;
  s.history.Record('B', s.bodies.size(), definition);
  return handle;
}
bool World::DestroyBody(Handle handle) {
  auto &s = *state_;
  s.Check();
  auto *body = s.Find(handle);
  if (!body)
    return false;
  for (std::size_t i = 0; i < s.joints.size(); ++i) {
    const auto &joint = s.joints[i];
    if (joint.live && (joint.definition.a == handle || joint.definition.b == handle))
      DestroyJoint({s.jointOwner, static_cast<std::uint32_t>(i), joint.generation});
  }
  b2DestroyBody(body->native);
  std::erase_if(s.shapes, [&](const auto &entry) { return entry.second.body == handle; });
  s.pendingForces -= body->forces.size() + body->torques.size();
  body->forces.clear();
  body->torques.clear();
  body->definition.fixtures.clear();
  body->live = false;
  if (body->generation != UINT32_MAX)
    ++body->generation;
  --s.bodyCount;
  s.history.Record('D', s.Complexity(), handle);
  return true;
}
std::optional<BodyDef> World::Definition(Handle handle) const {
  state_->Check();
  const auto *body = state_->Find(handle);
  return body ? std::optional{body->definition} : std::nullopt;
}
std::optional<BodyState> World::ReadBody(Handle handle) const {
  state_->Check();
  const auto *body = state_->Find(handle);
  if (!body)
    return {};
  const auto id = body->native;
  return BodyState{Value(b2Body_GetPosition(id)),
                   Value(b2Body_GetLinearVelocity(id)),
                   Value(b2Body_GetLocalCenterOfMass(id)),
                   b2Rot_GetAngle(b2Body_GetRotation(id)),
                   b2Body_GetAngularVelocity(id),
                   b2Body_GetMass(id),
                   b2Body_GetRotationalInertia(id),
                   b2Body_IsAwake(id),
                   b2Body_IsEnabled(id)};
}
bool World::WriteBody(Handle handle, const BodyState &value) {
  auto &s = *state_;
  s.Check();
  auto *body = s.Find(handle);
  if (!body || !Vector(value.position) || !Vector(value.velocity) || !Number(value.angle) ||
      !Number(value.angularVelocity))
    return false;
  if (Value(b2Body_GetPosition(body->native)) != value.position ||
      b2Rot_GetAngle(b2Body_GetRotation(body->native)) != value.angle ||
      b2Body_IsEnabled(body->native) != value.enabled)
    s.InvalidateReconstructedContacts(handle);
  b2Body_SetTransform(body->native, Native(value.position), b2MakeRot(value.angle));
  b2Body_SetLinearVelocity(body->native, Native(value.velocity));
  b2Body_SetAngularVelocity(body->native, value.angularVelocity);
  if (value.enabled)
    b2Body_Enable(body->native);
  else
    b2Body_Disable(body->native);
  b2Body_SetAwake(body->native, value.awake);
  s.history.Record('W', 1, handle, value);
  return true;
}
bool World::ApplyForce(Handle handle, Vec2 force, Vec2 point, bool impulse, bool wake) {
  auto &s = *state_;
  s.Check();
  auto *body = s.Find(handle);
  if (!body || body->definition.type != BodyType::Dynamic || !Vector(force) || !Vector(point))
    return false;
  if (impulse)
    b2Body_ApplyLinearImpulse(body->native, Native(force), Native(point), wake);
  else {
    if (s.pendingForces >= 65536)
      return false;
    body->forces.push_back({force, point, wake});
    ++s.pendingForces;
  }
  s.history.Record('L', 1, handle, force, point, impulse, wake);
  return true;
}
bool World::ApplyTorque(Handle handle, float torque, bool impulse, bool wake) {
  auto &s = *state_;
  s.Check();
  auto *body = s.Find(handle);
  if (!body || body->definition.type != BodyType::Dynamic || !Number(torque))
    return false;
  if (impulse)
    b2Body_ApplyAngularImpulse(body->native, torque, wake);
  else {
    if (s.pendingForces >= 65536)
      return false;
    body->torques.push_back({torque, wake});
    ++s.pendingForces;
  }
  s.history.Record('T', 1, handle, torque, impulse, wake);
  return true;
}
std::optional<Handle> World::CreateJoint(const JointDef &definition) {
  auto &s = *state_;
  s.Check();
  const auto *a = s.Find(definition.a), *b = s.Find(definition.b);
  if (!a || !b || definition.a == definition.b || s.jointCount >= 8192 ||
      static_cast<unsigned>(definition.kind) > 7 ||
      (a->definition.type != BodyType::Dynamic && b->definition.type != BodyType::Dynamic) ||
      !Vector(definition.anchorA) || !Vector(definition.anchorB) || !Vector(definition.axis) ||
      !Vector(definition.target))
    return {};
  for (float value : {definition.referenceAngle, definition.length, definition.minimum,
                      definition.maximum, definition.hertz, definition.dampingRatio,
                      definition.motorSpeed, definition.maxMotorForce, definition.maxMotorTorque,
                      definition.maxForce, definition.maxTorque, definition.correctionFactor})
    if (!Number(value))
      return {};
  if (definition.minimum > definition.maximum || definition.hertz < 0 ||
      definition.dampingRatio < 0 || definition.maxMotorForce < 0 ||
      definition.maxMotorTorque < 0 || definition.maxForce < 0 || definition.maxTorque < 0 ||
      definition.correctionFactor < 0 || definition.correctionFactor > 1 ||
      (definition.kind == JointKind::Distance &&
       (definition.length <= 0 || definition.minimum < 0)) ||
      ((definition.kind == JointKind::Prismatic || definition.kind == JointKind::Wheel) &&
       std::abs(std::hypot(definition.axis.x, definition.axis.y) - 1) > .0001) ||
      ((definition.kind == JointKind::Revolute || definition.kind == JointKind::Weld) &&
       !Number(definition.referenceAngle, 3.1415927)) ||
      (definition.kind == JointKind::Revolute &&
       (!Number(definition.minimum, 3.1415927) || !Number(definition.maximum, 3.1415927))) ||
      (definition.kind == JointKind::Mouse && b->definition.type != BodyType::Dynamic))
    return {};
  std::size_t index{};
  while (index < s.joints.size() &&
         (s.joints[index].live || s.joints[index].generation == UINT32_MAX))
    ++index;
  State::Joint record;
  record.live = true;
  record.definition = definition;
  if (index < s.joints.size())
    record.generation = s.joints[index].generation;
  else
    s.joints.reserve(index + 1);
  record.native = s.MakeJoint(definition);
  if (!b2Joint_IsValid(record.native))
    return {};
  if (!definition.collideConnected)
    std::erase_if(s.reconstructedContacts, [&](const State::Pair &pair) {
      return (std::get<1>(pair) == definition.a && std::get<3>(pair) == definition.b) ||
             (std::get<1>(pair) == definition.b && std::get<3>(pair) == definition.a);
    });
  const Handle handle{s.jointOwner, static_cast<std::uint32_t>(index), record.generation};
  if (index == s.joints.size())
    s.joints.push_back(std::move(record));
  else
    s.joints[index] = std::move(record);
  ++s.jointCount;
  s.history.Record('J', s.joints.size(), definition);
  return handle;
}
bool World::DestroyJoint(Handle handle) {
  auto &s = *state_;
  s.Check();
  auto *joint = s.FindJoint(handle);
  if (!joint)
    return false;
  b2DestroyJoint(joint->native);
  joint->live = false;
  if (joint->generation != UINT32_MAX)
    ++joint->generation;
  --s.jointCount;
  s.history.Record('X', 1, handle);
  return true;
}
std::optional<JointState> World::ReadJoint(Handle handle) const {
  state_->Check();
  const auto *joint = state_->FindJoint(handle);
  if (!joint)
    return {};
  return JointState{Value(b2Joint_GetConstraintForce(joint->native)),
                    b2Joint_GetConstraintTorque(joint->native)};
}
std::optional<JointDef> World::JointDefinition(Handle handle) const {
  state_->Check();
  const auto *joint = state_->FindJoint(handle);
  return joint ? std::optional{joint->definition} : std::nullopt;
}
std::optional<std::uint32_t> World::Advance(double seconds) {
  auto &s = *state_;
  s.Check();
  if (!Number(seconds) || seconds < 0)
    return {};
  const auto total = s.accumulator + seconds;
  const auto count = std::floor((total + s.definition.step * 1e-9) / s.definition.step);
  if (!std::isfinite(total) || count > s.definition.maxSteps)
    return {};
  s.events.clear();
  for (std::uint32_t step = 0; step < static_cast<std::uint32_t>(count); ++step) {
    for (auto &body : s.bodies)
      if (body.live) {
        for (const auto &force : body.forces)
          b2Body_ApplyForce(body.native, Native(force.force), Native(force.point), force.wake);
        for (const auto &torque : body.torques)
          b2Body_ApplyTorque(body.native, torque.value, torque.wake);
        s.pendingForces -= body.forces.size() + body.torques.size();
        body.forces.clear();
        body.torques.clear();
      }
    b2World_Step(s.native, static_cast<float>(s.definition.step),
                 static_cast<int>(s.definition.substeps));
    s.CollectEvents();
  }
  s.accumulator = std::max(0.0, total - count * s.definition.step);
  s.history.Record(
      'S', 1 + static_cast<std::uint64_t>(count) * s.Complexity() * s.definition.substeps, seconds);
  return static_cast<std::uint32_t>(count);
}
std::span<const ContactEvent> World::Events() const {
  state_->Check();
  return state_->events;
}
namespace {
void SortHits(std::vector<Hit> &hits) {
  std::sort(hits.begin(), hits.end(), [](const auto &a, const auto &b) {
    return std::tie(a.fraction, a.body, a.fixture) < std::tie(b.fraction, b.body, b.fixture);
  });
  // Chain segments share one logical fixture. Retain its earliest hit.
  std::set<std::pair<Handle, std::uint32_t>> seen;
  std::erase_if(hits, [&](const auto &hit) {
    const auto key = std::pair{hit.body, hit.fixture};
    return !seen.insert(key).second;
  });
}
} // namespace
std::optional<std::vector<Hit>> World::Raycast(Vec2 from, Vec2 to, QueryFilter filter) const {
  auto &s = *state_;
  s.Check();
  if (!Vector(from) || !Vector(to) || from == to)
    return {};
  std::vector<Hit> hits;
  hits.reserve(s.shapes.size());
  State::Query query{s, filter, hits};
  b2World_CastRay(
      s.native, Native(from), b2Sub(Native(to), Native(from)), {UINT64_MAX, UINT64_MAX},
      [](b2ShapeId shape, b2Vec2 point, b2Vec2 normal, float fraction, void *opaque) {
        auto &q = *static_cast<State::Query *>(opaque);
        Hit hit;
        if (q.Accept(shape, hit)) {
          hit.point = Value(point);
          hit.normal = Value(normal);
          hit.fraction = fraction;
          q.hits.push_back(hit);
        }
        return 1.F;
      },
      &query);

  SortHits(hits);
  return hits;
}
std::optional<std::vector<Hit>> World::Overlap(const Fixture &fixture, Vec2 position, float angle,
                                               QueryFilter filter) const {
  auto &s = *state_;
  s.Check();
  const auto proxy = Proxy(fixture, position, angle);
  if (!proxy)
    return {};
  std::vector<Hit> hits;
  hits.reserve(s.shapes.size());
  State::Query query{s, filter, hits};
  b2World_OverlapShape(
      s.native, &*proxy, {UINT64_MAX, UINT64_MAX},
      [](b2ShapeId shape, void *opaque) {
        auto &q = *static_cast<State::Query *>(opaque);
        Hit hit;
        if (q.Accept(shape, hit))
          q.hits.push_back(hit);
        return true;
      },
      &query);

  SortHits(hits);
  return hits;
}
std::optional<std::vector<Hit>> World::Sweep(const Fixture &fixture, Vec2 from, Vec2 to,
                                             float angle, QueryFilter filter) const {
  auto &s = *state_;
  s.Check();
  const auto proxy = Proxy(fixture, from, angle);
  if (!proxy || !Vector(to))
    return {};
  auto hits = Overlap(fixture, from, angle, filter);
  if (!hits)
    return {};
  hits->reserve(s.shapes.size() * 2);
  State::Query query{s, filter, *hits};
  b2World_CastShape(
      s.native, &*proxy, b2Sub(Native(to), Native(from)), {UINT64_MAX, UINT64_MAX},
      [](b2ShapeId shape, b2Vec2 point, b2Vec2 normal, float fraction, void *opaque) {
        auto &q = *static_cast<State::Query *>(opaque);
        Hit hit;
        if (q.Accept(shape, hit)) {
          hit.point = Value(point);
          hit.normal = Value(normal);
          hit.fraction = fraction;
          q.hits.push_back(hit);
        }
        return 1.F;
      },
      &query);

  SortHits(*hits);
  return hits;
}
std::optional<std::string> World::Checkpoint() const {
  state_->Check();
  std::stringstream io;
  io.imbue(std::locale::classic());
  io << std::setprecision(17);
  if (!TransferCheckpoint(io, nullptr) || io.view().size() > foundation::kCheckpointSectionBytes)
    return {};
  const auto &history = state_->history;
  if (history.enabled) {
    const auto prefix = "NXH1 " + std::to_string(io.view().size()) + " ";
    if (prefix.size() + io.view().size() + history.data.size() <=
        foundation::kCheckpointSectionBytes)
      return prefix + io.str() + history.data;
  }
  return io.str();
}
std::optional<std::string> World::CheckpointWithHistory() const {
  auto result = Checkpoint();
  if (!result || !result->starts_with("NXH1 "))
    return {};
  return result;
}
bool World::ReplayHistory(std::string_view bytes) {
  if (bytes.empty() || bytes.size() > SolverHistory::Limit || bytes.front() != 'C')
    return false;
  std::istringstream in{std::string(bytes)};
  in.imbue(std::locale::classic());
  auto fields = [&](auto &...values) { return bool((in >> ... >> values)); };
  auto vec = [&](Vec2 &v) { return fields(v.x, v.y); };
  auto handle = [&](Handle &h) { return fields(h.owner, h.index, h.generation); };
  state_->history = {};
  while (in.peek() != std::char_traits<char>::eof()) {
    const auto op = in.get();
    Handle h;
    switch (op) {
    case 'C': {
      WorldDef d;
      if (!vec(d.gravity) || !fields(d.step, d.substeps, d.maxSteps) || !Configure(d))
        return false;
      break;
    }
    case 'S': {
      double dt{};
      if (!fields(dt) || !Advance(dt))
        return false;
      break;
    }
    case 'B':
    case 'R': {
      std::size_t size{};
      if ((op == 'R' && !handle(h)) || !fields(size) || !size || size > 65536 || in.get() != ' ')
        return false;
      std::vector<std::byte> encoded(size);
      if (!in.read(reinterpret_cast<char *>(encoded.data()), size))
        return false;
      auto d = DecodeBody(encoded);
      if (!d)
        return false;
      if (op == 'B') {
        if (!CreateBody(*d))
          return false;
      } else {
        // Keep the already replayed prefix out of the internal fork.
        auto history = std::move(state_->history);
        state_->history.Drop();
        if (!ReplaceBody(h, *d))
          return false;
        history.Record('R', state_->Complexity(), h, *d);
        state_->history = std::move(history);
      }
      break;
    }
    case 'D':
      if (!handle(h) || !DestroyBody(h))
        return false;
      break;
    case 'X':
      if (!handle(h) || !DestroyJoint(h))
        return false;
      break;
    case 'W': {
      BodyState b;
      if (!handle(h) || !vec(b.position) || !vec(b.velocity) ||
          !fields(b.angle, b.angularVelocity, b.awake, b.enabled) || !WriteBody(h, b))
        return false;
      break;
    }
    case 'M': {
      Vec2 center;
      float mass{}, inertia{};
      if (!handle(h) || !fields(mass, inertia) || !vec(center) ||
          !SetMass(h, mass, inertia, center))
        return false;
      break;
    }
    case 'L': {
      Vec2 f, p;
      bool impulse{}, wake{};
      if (!handle(h) || !vec(f) || !vec(p) || !fields(impulse, wake) ||
          !ApplyForce(h, f, p, impulse, wake))
        return false;
      break;
    }
    case 'T': {
      float t{};
      bool impulse{}, wake{};
      if (!handle(h) || !fields(t, impulse, wake) || !ApplyTorque(h, t, impulse, wake))
        return false;
      break;
    }
    case 'J': {
      JointDef j;
      unsigned kind{};
      if (!fields(kind) || kind > 7 || !handle(j.a) || !handle(j.b) || !vec(j.anchorA) ||
          !vec(j.anchorB) || !vec(j.axis) || !vec(j.target) ||
          !fields(j.referenceAngle, j.length, j.minimum, j.maximum, j.hertz, j.dampingRatio,
                  j.motorSpeed, j.maxMotorForce, j.maxMotorTorque, j.maxForce, j.maxTorque,
                  j.correctionFactor, j.collideConnected, j.spring, j.limit, j.motor))
        return false;
      j.kind = JointKind(kind);
      if (!CreateJoint(j))
        return false;
      break;
    }
    case 'F': {
      auto history = std::move(state_->history);
      state_->history.Drop();
      auto next = Fork();
      if (!next)
        return false;
      state_.swap(next->state_);
      history.Record('F', state_->Complexity());
      state_->history = std::move(history);
      break;
    }
    default:
      return false;
    }
    if (in.get() != '\n' || !state_->history.enabled)
      return false;
  }
  return state_->history.data == bytes;
}
bool World::RestoreCheckpoint(std::string_view bytes) { return Restore(bytes, false); }
bool World::RestorePlayerCheckpoint(std::string_view bytes) { return Restore(bytes, true); }
bool World::Restore(std::string_view bytes, bool reclaim) {
  state_->Check();
  if (bytes.empty() || bytes.size() > foundation::kCheckpointSectionBytes)
    return false;
  const auto original = bytes;
  std::string_view history;
  if (bytes.starts_with("NXH1 ")) {
    bytes.remove_prefix(5);
    const auto end = bytes.find(' ');
    std::size_t size{};
    if (end == bytes.npos)
      return false;
    const auto result = std::from_chars(bytes.data(), bytes.data() + end, size);
    if (result.ec != std::errc{} || result.ptr != bytes.data() + end)
      return false;
    bytes.remove_prefix(end + 1);
    if (size >= bytes.size())
      return false;
    history = bytes.substr(size);
    bytes = bytes.substr(0, size);
  }
  std::stringstream io{std::string(bytes)};
  io.imbue(std::locale::classic());
  World branch(std::make_unique<State>(state_->definition, state_->bodyLease, state_->jointLease));
  if (!branch.TransferCheckpoint(io, &branch, reclaim) ||
      io.peek() != std::char_traits<char>::eof())
    return false;
  if (!history.empty()) {
    World replay(
        std::make_unique<State>(WorldDef{}, branch.state_->bodyLease, branch.state_->jointLease));
    if (!replay.ReplayHistory(history))
      return false;
    const auto check = replay.Checkpoint();
    if (!check || *check != original)
      return false;
    state_.swap(replay.state_);
    return true;
  }
  branch.state_->history.Drop();
  state_.swap(branch.state_);
  return true;
}
// Only a disposable branch ever reads. The encoder visits the same fields in the same order.
bool World::TransferCheckpoint(std::iostream &io, World *target, bool reclaim) const {
  const bool read = target != nullptr;
  auto &s = *state_;
  auto fields = [&](auto &...v) {
    if (read)
      (io >> ... >> v);
    else
      ((io << ' ' << v), ...);
    return bool(io) &&
           (read || io.tellp() <= static_cast<std::streamoff>(foundation::kCheckpointSectionBytes));
  };
  auto handle = [&](Handle &h) { return fields(h.owner, h.index, h.generation); };
  auto vector = [&](Vec2 &v) { return fields(v.x, v.y) && Vector(v); };
  unsigned version = 1;
  auto bodyOwner = s.bodyOwner, jointOwner = s.jointOwner;
  auto d = s.definition;
  if (!fields(version, bodyOwner, jointOwner) || version != 1 || !bodyOwner || !jointOwner ||
      bodyOwner == jointOwner || !vector(d.gravity) || !fields(d.step, d.substeps, d.maxSteps) ||
      !ValidateWorld(d))
    return false;
  if (bodyOwner != s.bodyOwner || jointOwner != s.jointOwner) {
    if (!read || !reclaim)
      return false;
    auto body = bodyOwner == s.bodyOwner ? s.bodyLease : Owners().Reclaim(bodyOwner);
    auto joint = jointOwner == s.jointOwner ? s.jointLease : Owners().Reclaim(jointOwner);
    if (!body || !joint)
      return false;
    s.bodyLease = std::move(body);
    s.jointLease = std::move(joint);
    s.bodyOwner = bodyOwner;
    s.jointOwner = jointOwner;
  }
  if (read) {
    s.definition = d;
    b2World_SetGravity(s.native, Native(d.gravity));
  }
  if (!fields(s.accumulator) || !std::isfinite(s.accumulator) || s.accumulator < 0 ||
      s.accumulator >= d.step)
    return false;
  auto count = s.bodies.size();
  if (!fields(count) || count > 4096)
    return false;
  if (read)
    s.bodies.resize(count);
  for (std::size_t i = 0; i < count; ++i) {
    auto &record = s.bodies[i];
    if (!fields(record.generation, record.live) || !record.generation)
      return false;
    if (!record.live)
      continue;
    auto h = s.BodyHandle(i);
    auto encoded = read ? std::vector<std::byte>{} : EncodeBody(record.definition);
    auto length = encoded.size();
    if (!fields(length) || !length || length > (1u << 20))
      return false;
    if (read) {
      encoded.resize(length);
      if (io.get() != ' ' || !io.read(reinterpret_cast<char *>(encoded.data()), length))
        return false;
      auto decoded = DecodeBody(encoded);
      if (!decoded || ShapeCount(*decoded) > 65536 - s.shapes.size())
        return false;
      record.definition = std::move(*decoded);
    } else
      io << ' ' << std::string_view(reinterpret_cast<const char *>(encoded.data()), encoded.size());
    auto live = read ? BodyState{} : *ReadBody(h);
    bool mass = record.massOverride.has_value();
    if (!vector(live.position) || !vector(live.velocity) ||
        !fields(live.angle, live.angularVelocity, live.awake, live.enabled, mass) ||
        !Number(live.angle) || !Number(live.angularVelocity))
      return false;
    if (read) {
      auto def = record.definition;
      def.position = live.position;
      def.velocity = live.velocity;
      def.angle = live.angle;
      def.angularVelocity = live.angularVelocity;
      def.awake = live.awake;
      def.enabled = live.enabled;
      if (!ValidateBody(def))
        return false;
      record.native = s.MakeBody(def, h);
      ++s.bodyCount;
    }
    if (mass) {
      auto data = record.massOverride.value_or(b2MassData{});
      if (!fields(data.mass, data.rotationalInertia, data.center.x, data.center.y) ||
          (read && !target->SetMass(h, data.mass, data.rotationalInertia, Value(data.center))))
        return false;
    }
    if (read && !live.awake)
      b2Body_SetAwake(record.native, false);
    auto forces = record.forces.size(), torques = record.torques.size();
    if (!fields(forces, torques) || forces > 65536 || torques > 65536 - forces)
      return false;
    if (read) {
      if (s.pendingForces + forces + torques > 65536 ||
          ((forces || torques) && record.definition.type != BodyType::Dynamic))
        return false;
      s.pendingForces += forces + torques;
      record.forces.resize(forces);
      record.torques.resize(torques);
    }
    for (auto &f : record.forces)
      if (!vector(f.force) || !vector(f.point) || !fields(f.wake))
        return false;
    for (auto &t : record.torques)
      if (!fields(t.value, t.wake) || !Number(t.value))
        return false;
  }
  count = s.joints.size();
  if (!fields(count) || count > 8192)
    return false;
  std::vector<State::Joint> slots;
  if (read)
    slots.resize(count);
  for (std::size_t i = 0; i < count; ++i) {
    auto &record = read ? slots[i] : s.joints[i];
    if (!fields(record.generation, record.live) || !record.generation)
      return false;
    if (!record.live)
      continue;
    auto &j = record.definition;
    unsigned kind = unsigned(j.kind);
    if (!fields(kind) || kind > 7 || !handle(j.a) || !handle(j.b) || !vector(j.anchorA) ||
        !vector(j.anchorB) || !vector(j.axis) || !vector(j.target) ||
        !fields(j.referenceAngle, j.length, j.minimum, j.maximum, j.hertz, j.dampingRatio,
                j.motorSpeed, j.maxMotorForce, j.maxMotorTorque, j.maxForce, j.maxTorque,
                j.correctionFactor, j.collideConnected, j.spring, j.limit, j.motor))
      return false;
    if (read) {
      j.kind = JointKind(kind);
      auto made = target->CreateJoint(j);
      if (!made)
        return false;
      record.native = s.joints[made->index].native;
    }
  }
  if (read)
    s.joints.swap(slots);
  // The next step still owes an end event when a body was destroyed between steps.
  const auto priorBody = [&](Handle h) {
    return h && h.owner == s.bodyOwner && h.index < s.bodies.size() &&
           h.generation <= s.bodies[h.index].generation;
  };
  auto event = [&](ContactEvent &e) {
    unsigned kind = unsigned(e.kind);
    if (!fields(kind) || kind > 4 || !handle(e.a) || !handle(e.b) || !priorBody(e.a) ||
        !priorBody(e.b) || !fields(e.fixtureA, e.fixtureB) || !vector(e.point) ||
        !vector(e.normal) || !fields(e.speed) || !Number(e.speed))
      return false;
    if (read)
      e.kind = EventKind(kind);
    return true;
  };
  count = s.touching.size();
  if (!fields(count) || count > 65536)
    return false;
  if (read) {
    for (std::size_t i = 0; i < count; ++i) {
      ContactEvent e;
      if (!event(e) || (e.kind != EventKind::ContactBegin && e.kind != EventKind::SensorBegin))
        return false;
      State::Pair key{e.kind == EventKind::SensorBegin, e.a, e.fixtureA, e.b, e.fixtureB};
      if (!s.touching.emplace(key, e).second)
        return false;
      s.reconstructedContacts.insert(key);
    }
  } else
    for (auto &item : s.touching)
      if (!event(item.second))
        return false;
  count = s.events.size();
  if (!fields(count) || count > 65536)
    return false;
  if (read)
    s.events.resize(count);
  for (auto &e : s.events)
    if (!event(e))
      return false;
  return bool(io);
}

std::unique_ptr<World> World::Fork() const {
  const auto &s = *state_;
  s.Check();
  auto next = std::make_unique<State>(s.definition, s.bodyLease, s.jointLease);
  next->history = s.history;
  next->history.Record('F', s.Complexity());
  next->bodies = s.bodies;
  next->joints = s.joints;
  next->bodyCount = s.bodyCount;
  next->jointCount = s.jointCount;
  next->accumulator = s.accumulator;
  next->pendingForces = s.pendingForces;
  next->touching = s.touching;
  for (const auto &[pair, event] : s.touching) {
    static_cast<void>(event);
    next->reconstructedContacts.insert(pair);
  }
  next->events = s.events;
  for (std::size_t i = 0; i < next->bodies.size(); ++i) {
    auto &record = next->bodies[i];
    if (!record.live)
      continue;
    const auto handle = s.BodyHandle(i);
    const auto live = *ReadBody(handle);
    auto definition = record.definition;
    definition.position = live.position;
    definition.velocity = live.velocity;
    definition.angle = live.angle;
    definition.angularVelocity = live.angularVelocity;
    definition.awake = live.awake;
    definition.enabled = live.enabled;
    record.native = next->MakeBody(definition, handle);
    if (record.massOverride)
      b2Body_SetMassData(record.native, *record.massOverride);
    if (!live.awake)
      b2Body_SetAwake(record.native, false);
  }
  for (auto &record : next->joints)
    if (record.live)
      record.native = next->MakeJoint(record.definition);
  return std::unique_ptr<World>(new World(std::move(next)));
}
bool World::ReplaceBody(Handle handle, const BodyDef &definition) {
  state_->Check();
  if (!state_->Find(handle) || !ValidateBody(definition))
    return false;
  const auto oldCount = std::ranges::count_if(
      state_->shapes, [&](const auto &entry) { return entry.second.body == handle; });
  if (ShapeCount(definition) > 65536 - state_->shapes.size() + static_cast<std::size_t>(oldCount))
    return false;
  for (const auto &joint : state_->joints) {
    if (!joint.live || (joint.definition.a != handle && joint.definition.b != handle))
      continue;
    const auto other = joint.definition.a == handle ? joint.definition.b : joint.definition.a;
    if ((definition.type != BodyType::Dynamic &&
         state_->Find(other)->definition.type != BodyType::Dynamic) ||
        (joint.definition.kind == JointKind::Mouse && joint.definition.b == handle &&
         definition.type != BodyType::Dynamic))
      return false;
  }
  auto next = Fork();
  auto &s = *next->state_;
  auto &body = *s.Find(handle);
  s.InvalidateReconstructedContacts(handle);
  b2DestroyBody(body.native);
  std::erase_if(s.shapes, [&](const auto &entry) { return entry.second.body == handle; });
  body.definition = definition;
  s.pendingForces -= body.forces.size() + body.torques.size();
  body.forces.clear();
  body.torques.clear();
  body.native = s.MakeBody(definition, handle);
  body.massOverride.reset();
  if (!definition.awake)
    b2Body_SetAwake(body.native, false);
  for (auto &joint : s.joints)
    if (joint.live && (joint.definition.a == handle || joint.definition.b == handle))
      joint.native = s.MakeJoint(joint.definition);
  s.history = std::move(state_->history);
  s.history.Record('R', s.Complexity(), handle, definition);
  state_.swap(next->state_);
  return true;
}
bool World::SetMass(Handle handle, float mass, float inertia, Vec2 center) {
  auto &s = *state_;
  s.Check();
  auto *body = s.Find(handle);
  if (!body || body->definition.type != BodyType::Dynamic || !Number(mass) || mass <= 0 ||
      !Number(inertia) || inertia < 0 || !Vector(center) ||
      (body->definition.fixedRotation && inertia != 0))
    return false;
  const b2MassData data{mass, Native(center), inertia};
  b2Body_SetMassData(body->native, data);
  body->massOverride = data;
  s.history.Record('M', 1, handle, mass, inertia, center);
  return true;
}
bool World::Configure(WorldDef definition) {
  auto &s = *state_;
  s.Check();
  if (!ValidateWorld(definition))
    return false;
  s.accumulator = s.accumulator / s.definition.step * definition.step;
  b2World_SetGravity(s.native, Native(definition.gravity));
  s.definition = definition;
  s.history.Record('C', 1, definition);
  return true;
}
WorldDef World::Settings() const {
  state_->Check();
  return state_->definition;
}
std::size_t World::BodyCount() const {
  state_->Check();
  return state_->bodyCount;
}
std::size_t World::JointCount() const {
  state_->Check();
  return state_->jointCount;
}
} // namespace nexora::physics2d
