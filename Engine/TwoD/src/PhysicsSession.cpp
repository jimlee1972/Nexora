#include "Nexora/TwoD/PhysicsSession.h"
#include "Nexora/Foundation/CheckpointLimits.h"
#include "Wire.h"
#if defined(NEXORA_HAS_PHYSICS_2D)
#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <stdexcept>
#include <thread>
#include <tuple>
#include <unordered_map>
namespace nexora::twod {
namespace {
using Matrix = runtime::TransformMatrix;
using Linear = std::array<double, 4>;
using PoolKey = std::tuple<std::uint64_t, std::uint32_t, std::uint32_t>;
PoolKey Key(InstanceHandle h) { return {h.owner, h.index, h.generation}; }
InstanceHandle Handle(PoolKey key) {
  return {std::get<0>(key), std::get<1>(key), std::get<2>(key)};
}
bool Near(double a, double b) {
  return std::abs(a - b) <= 1e-7 * std::max({1.0, std::abs(a), std::abs(b)});
}
bool Same(const Linear &a, const Linear &b) {
  double scale{};
  for (std::size_t i = 0; i < a.size(); ++i)
    scale = std::max({scale, std::abs(a[i]), std::abs(b[i])});
  for (std::size_t i = 0; i < a.size(); ++i)
    if (std::abs(a[i] - b[i]) > scale * 1e-7)
      return false;
  return true;
}
bool Same(const Matrix &a, const Matrix &b) {
  if (!Same(Linear{a[0], a[1], a[4], a[5]}, Linear{b[0], b[1], b[4], b[5]}))
    return false;
  for (std::size_t i = 0; i < a.size(); ++i)
    if (!Near(a[i], b[i]))
      return false;
  return true;
}
bool Planar(const Matrix &m) {
  for (auto v : m)
    if (!std::isfinite(v) || std::abs(v) > 1e12)
      return false;
  return Near(m[2], 0) && Near(m[6], 0) && Near(m[8], 0) && Near(m[9], 0) && m[3] == 0 &&
         m[7] == 0 && m[11] == 0 && m[15] == 1 &&
         std::abs(m[0] * m[5] - m[1] * m[4]) >
             1e-8 * std::hypot(m[0], m[1]) * std::hypot(m[4], m[5]);
}
bool Uniform(const Matrix &m) {
  const double x = m[0] * m[0] + m[1] * m[1], y = m[4] * m[4] + m[5] * m[5];
  return Planar(m) && std::abs(x - y) <= 1e-7 * std::max(x, y) &&
         std::abs(m[0] * m[4] + m[1] * m[5]) <= 1e-7 * std::sqrt(x * y);
}
Linear ShapeLinear(const Matrix &m) {
  const double angle = std::atan2(m[1], m[0]), c = std::cos(angle), s = std::sin(angle);
  return {c * m[0] + s * m[1], -s * m[0] + c * m[1], c * m[4] + s * m[5], -s * m[4] + c * m[5]};
}
std::optional<physics2d::BodyDef> WorldBody(const physics2d::BodyDef &local, const Matrix &matrix) {
  if (!Planar(matrix))
    return {};
  auto result = local;
  result.position = {float(matrix[12]), float(matrix[13])};
  result.angle = float(std::atan2(matrix[1], matrix[0]));
  const auto linear = ShapeLinear(matrix);
  const auto point = [&](physics2d::Vec2 p) {
    return physics2d::Vec2{float(linear[0] * p.x + linear[2] * p.y),
                           float(linear[1] * p.x + linear[3] * p.y)};
  };
  const double a = linear[0] * linear[0] + linear[1] * linear[1],
               b = linear[2] * linear[2] + linear[3] * linear[3],
               d = linear[0] * linear[2] + linear[1] * linear[3];
  const auto radius = float(std::sqrt((a + b + std::sqrt((a - b) * (a - b) + 4 * d * d)) / 2));
  for (auto &fixture : result.fixtures) {
    const auto original = fixture;
    if (fixture.kind == physics2d::ShapeKind::Circle) {
      fixture.center = point(original.center);
      fixture.radius *= radius;
      fixture.angle = 0;
      continue;
    }
    std::vector<physics2d::Vec2> vertices = original.vertices;
    if (fixture.kind == physics2d::ShapeKind::Box) {
      const double c = std::cos(original.angle), sn = std::sin(original.angle);
      const double ax = linear[0] * c + linear[2] * sn, ay = linear[1] * c + linear[3] * sn;
      const double bx = -linear[0] * sn + linear[2] * c, by = -linear[1] * sn + linear[3] * c;
      const double lx = std::hypot(ax, ay), ly = std::hypot(bx, by);
      if (lx > 0 && ly > 0 && std::abs(ax * bx + ay * by) <= 1e-7 * lx * ly) {
        fixture.center = point(original.center);
        fixture.halfExtent = {float(lx * original.halfExtent.x), float(ly * original.halfExtent.y)};
        fixture.angle = float(std::atan2(ay, ax));
        continue;
      }
      vertices = {{-original.halfExtent.x, -original.halfExtent.y},
                  {original.halfExtent.x, -original.halfExtent.y},
                  {original.halfExtent.x, original.halfExtent.y},
                  {-original.halfExtent.x, original.halfExtent.y}};
      fixture.kind = physics2d::ShapeKind::Polygon;
    }
    const double c = std::cos(original.angle), s = std::sin(original.angle);
    for (auto &v : vertices)
      v = point({float(original.center.x + c * v.x - s * v.y),
                 float(original.center.y + s * v.x + c * v.y)});
    if (fixture.kind == physics2d::ShapeKind::Chain &&
        linear[0] * linear[3] - linear[1] * linear[2] < 0)
      std::reverse(vertices.begin(), vertices.end());
    fixture.vertices = std::move(vertices);
    fixture.center = {};
    fixture.angle = 0;
    if (fixture.kind == physics2d::ShapeKind::Capsule)
      fixture.radius *= radius;
  }
  return physics2d::ValidateBody(result) ? std::optional{std::move(result)} : std::nullopt;
}
struct ScenePoses {
  const runtime::Scene *scene{};
  std::vector<runtime::SceneWorldPose> poses;
  std::unordered_map<runtime::Id, std::size_t> indices;
  bool Load(const runtime::World &world, runtime::Id id) {
    scene = world.FindScene(id);
    auto values = world.SceneWorldPoses(id);
    if (!scene || !values || values->size() != scene->entities.size())
      return false;
    poses = std::move(*values);
    indices.reserve(poses.size());
    for (std::size_t i = 0; i < poses.size(); ++i) {
      if (poses[i].id != scene->entities[i].id || !indices.emplace(poses[i].id, i).second)
        return false;
    }
    return true;
  }
  bool MovingBodyValid(runtime::Id id, const physics2d::BodyDef &body) const {
    const auto found = indices.find(id);
    if (found == indices.end())
      return false;
    if (body.type == physics2d::BodyType::Static)
      return true;
    const auto &entity = scene->entities[found->second];
    if (!Near(entity.transform.qx, 0) || !Near(entity.transform.qy, 0))
      return false;
    if (!entity.parent)
      return true;
    const auto parent = indices.find(entity.parent);
    return parent != indices.end() && Uniform(poses[parent->second].matrix);
  }
};
} // namespace
struct PhysicsSession::State final {
  struct Binding {
    physics2d::Handle body;
    physics2d::BodyDef local;
    Matrix published;
    Linear linear;
  };
  struct TileBinding {
    runtime::Id anchor{};
    std::uint64_t revision{};
    math::Vector2 cellSize{}, origin{};
    std::uint32_t group{}, mask{};
    Matrix published{};
    std::vector<physics2d::Handle> bodies;
    runtime::Id driver{};
  };
  runtime::World *world;
  InstancePool *pool;
  std::thread::id thread{std::this_thread::get_id()};
  physics2d::WorldDef settings;
  std::unique_ptr<physics2d::World> solver;
  std::map<runtime::Id, Binding> entities;
  std::map<PoolKey, Binding> instances;
  std::map<runtime::Id, TileBinding> tiles;
  State(runtime::World &w, InstancePool *p) : world(&w), pool(p) {
    if (w.Kind() != runtime::WorldKind::Play)
      throw std::invalid_argument("Physics2D binding requires a Play World");
  }
  void Check() const {
    if (thread != std::this_thread::get_id() || (pool && pool->updating_))
      throw std::logic_error("Physics2D binding requires idle owner thread");
  }
  physics2d::World &Ensure() {
    if (!solver)
      solver = std::make_unique<physics2d::World>(settings);
    return *solver;
  }
  std::unique_ptr<State> Fork(runtime::World &w, InstancePool *p) const {
    auto next = std::make_unique<State>(w, p);
    next->settings = settings;
    if (solver)
      next->solver = solver->Fork();
    next->entities = entities;
    next->instances = instances;
    next->tiles = tiles;
    return next;
  }
};
PhysicsSession::PhysicsSession(runtime::World &world, InstancePool *pool)
    : state_(std::make_unique<State>(world, pool)) {}
PhysicsSession::~PhysicsSession() = default;
bool PhysicsSession::Synchronize(const runtime::World &world,
                                 std::span<const PhysicsSceneView> views, std::string *error) {
  auto &s = *state_;
  s.Check();
  if (error)
    error->clear();
  const auto reject = [&](const char *text) {
    if (error)
      *error = text;
    return false;
  };
  if (world.Kind() != runtime::WorldKind::Play || views.size() > 256)
    return reject("Physics2D requires a bounded Play scene scope.");
  struct Desired {
    const physics2d::BodyDef *definition;
    Matrix matrix;
    Linear linear;
  };
  std::map<runtime::Id, Desired> desired;
  std::map<PoolKey, Desired> pooled;
  struct DesiredTiles {
    const Tilemap *map;
    runtime::Id anchor;
    Matrix matrix;
    runtime::Id driver{};
  };
  std::map<runtime::Id, DesiredTiles> tilemaps;

  bool changed{};
  for (const auto &view : views) {
    if (!view.scene)
      return reject("Physics2D scene metadata is unavailable.");
    if (view.scene->Bodies().empty())
      continue;
    ScenePoses poses;
    if (!poses.Load(world, view.scene->SceneId()))
      return reject("Physics2D World poses are invalid.");
    for (const auto &[id, body] : view.scene->Bodies()) {
      const auto found = poses.indices.find(id);
      if (found == poses.indices.end() || !poses.MovingBodyValid(id, body) ||
          !Planar(poses.poses[found->second].matrix))
        return reject("Moving Body2D requires a planar local rotation and a planar parent with "
                      "uniform world scale.");
      const auto &matrix = poses.poses[found->second].matrix;
      if (desired.size() >= 4096 ||
          !desired.emplace(id, Desired{&body, matrix, ShapeLinear(matrix)}).second)
        return reject("Physics2D body scope is duplicated or exceeds 4096 bodies.");
      const auto old = s.entities.find(id);
      changed = changed || old == s.entities.end() || old->second.local != body ||
                !Same(old->second.published, matrix);
    }
  }
  for (const auto &view : views) {
    if (!view.tiles || view.tiles->Tiles().empty())
      continue;
    if (!view.tiles->Valid())
      return reject("Physics2D Tilemap settings are invalid.");
    const auto prior = s.tiles.find(view.scene->SceneId());
    const bool colliding =
        prior != s.tiles.end() && prior->second.revision == view.tiles->Revision()
            ? !prior->second.bodies.empty()
            : std::ranges::any_of(view.tiles->Tiles(), [&](const auto &entry) {
                return entry.second.collision &&
                       view.tiles->ChunkLoaded(Tilemap::Chunk(entry.second.x, entry.second.y));
              });
    Matrix matrix = runtime::ToMatrix({});
    runtime::Id driver{};
    if (view.tileAnchor) {
      ScenePoses poses;
      if (!poses.Load(world, view.scene->SceneId()))
        return reject("Physics2D Tilemap poses are invalid.");
      const auto anchor = poses.indices.find(view.tileAnchor);
      if (anchor == poses.indices.end())
        return reject("Physics2D Tilemap anchor is unavailable.");
      matrix = poses.poses[anchor->second].matrix;
      auto ancestor = view.tileAnchor;
      while (ancestor) {
        if (const auto *body = view.scene->FindBody(ancestor); colliding && body) {
          if (body->type == physics2d::BodyType::Dynamic)
            return reject("A colliding Tilemap requires a static or kinematic hierarchy.");
          if (!driver && body->type == physics2d::BodyType::Kinematic)
            driver = ancestor;
        }
        const auto node = poses.indices.find(ancestor);
        if (node == poses.indices.end())
          return reject("Physics2D Tilemap hierarchy is invalid.");
        ancestor = poses.scene->entities[node->second].parent;
      }
    }
    const auto old = s.tiles.find(view.scene->SceneId());
    const auto &map = *view.tiles;
    changed = changed ||
              (old == s.tiles.end() || old->second.anchor != view.tileAnchor ||
               old->second.driver != driver || old->second.revision != map.Revision() ||
               old->second.cellSize.x != map.cellSize.x ||
               old->second.cellSize.y != map.cellSize.y || old->second.origin.x != map.origin.x ||
               old->second.origin.y != map.origin.y || old->second.group != map.group ||
               old->second.mask != map.mask || (colliding && !Same(old->second.published, matrix)));
    if (!tilemaps
             .emplace(view.scene->SceneId(),
                      DesiredTiles{view.tiles, view.tileAnchor, matrix, driver})
             .second)
      return reject("Physics2D Tilemap scope is duplicated.");
  }
  for (const auto &[id, binding] : s.tiles) {
    static_cast<void>(binding);
    changed = changed || !tilemaps.contains(id);
  }
  for (const auto &[key, binding] : s.instances) {
    const auto *instance = s.pool ? s.pool->Find(Handle(key)) : nullptr;
    if (!instance) {
      changed = true;
      continue;
    }
    const auto matrix = runtime::ToMatrix(instance->transform);
    if (!Planar(matrix) || (binding.local.type != physics2d::BodyType::Static &&
                            (!Near(instance->transform.qx, 0) || !Near(instance->transform.qy, 0))))
      return reject("Moving pooled Body2D requires a planar local rotation.");
    pooled.emplace(key, Desired{&binding.local, matrix, ShapeLinear(matrix)});
    changed = changed || !binding.body || !Same(binding.published, matrix);
  }
  for (const auto &[id, binding] : s.entities) {
    static_cast<void>(binding);
    changed = changed || !desired.contains(id);
  }
  if (!changed)
    return true;
  auto next = s.Fork(*s.world, s.pool);
  for (auto at = next->entities.begin(); at != next->entities.end();) {
    if (desired.contains(at->first)) {
      ++at;
      continue;
    }
    if (at->second.body && (!next->solver || !next->solver->DestroyBody(at->second.body)))
      return reject("Physics2D retired entity body is invalid.");
    at = next->entities.erase(at);
  }
  for (auto at = next->instances.begin(); at != next->instances.end();) {
    if (pooled.contains(at->first)) {
      ++at;
      continue;
    }
    if (at->second.body && (!next->solver || !next->solver->DestroyBody(at->second.body)))
      return reject("Physics2D retired pool body is invalid.");
    at = next->instances.erase(at);
  }
  for (auto at = next->tiles.begin(); at != next->tiles.end();) {
    if (tilemaps.contains(at->first)) {
      ++at;
      continue;
    }
    for (const auto body : at->second.bodies)
      if (!next->solver || !next->solver->DestroyBody(body))
        return reject("Physics2D Tilemap lifetime is invalid.");
    at = next->tiles.erase(at);
  }
  for (const auto &[id, value] : tilemaps) {
    const auto old = next->tiles.find(id);
    const auto &map = *value.map;
    if (old != next->tiles.end() && old->second.anchor == value.anchor &&
        old->second.driver == value.driver && old->second.revision == map.Revision() &&
        old->second.cellSize.x == map.cellSize.x && old->second.cellSize.y == map.cellSize.y &&
        old->second.origin.x == map.origin.x && old->second.origin.y == map.origin.y &&
        old->second.group == map.group && old->second.mask == map.mask &&
        (old->second.bodies.empty() || Same(old->second.published, value.matrix)))
      continue;
    if (old != next->tiles.end())
      for (const auto body : old->second.bodies)
        if (!next->solver || !next->solver->DestroyBody(body))
          return reject("Physics2D Tilemap body is invalid.");
    State::TileBinding binding{value.anchor, map.Revision(), map.cellSize, map.origin,
                               map.group,    map.mask,       value.matrix, {}};
    binding.driver = value.driver;
    physics2d::BodyDef batch;
    batch.type = value.driver ? physics2d::BodyType::Kinematic : physics2d::BodyType::Static;
    batch.fixtures.clear();
    const auto publish = [&]() {
      if (batch.fixtures.empty())
        return true;
      auto converted = WorldBody(batch, value.matrix);
      if (!converted)
        return false;
      if (value.driver) {
        const auto &driver = desired.at(value.driver).matrix;
        const double angle = std::atan2(driver[1], driver[0]);
        const double c = std::cos(angle), sn = std::sin(angle);
        const double relative = converted->angle - angle;
        const double rc = std::cos(relative), rs = std::sin(relative);
        const double dx = converted->position.x - driver[12];
        const double dy = converted->position.y - driver[13];
        for (auto &fixture : converted->fixtures) {
          const auto center = fixture.center;
          fixture.center = {float(c * dx + sn * dy + rc * center.x - rs * center.y),
                            float(-sn * dx + c * dy + rs * center.x + rc * center.y)};
          fixture.angle += float(relative);
        }
        converted->position = {float(driver[12]), float(driver[13])};
        converted->angle = float(angle);
      }
      const auto body = next->Ensure().CreateBody(*converted);
      if (!body)
        return false;
      binding.bodies.push_back(*body);
      batch.fixtures.clear();
      return true;
    };
    for (const auto &[key, tile] : map.Tiles()) {
      static_cast<void>(key);
      if (!tile.collision || !map.ChunkLoaded(Tilemap::Chunk(tile.x, tile.y)))
        continue;
      physics2d::Fixture fixture;
      fixture.center = {map.origin.x + (float(tile.x) + .5F) * map.cellSize.x,
                        map.origin.y + (float(tile.y) + .5F) * map.cellSize.y};
      fixture.halfExtent = {map.cellSize.x / 2, map.cellSize.y / 2};
      fixture.density = 0;
      fixture.filter.category = map.group;
      fixture.filter.mask = map.mask;
      batch.fixtures.push_back(std::move(fixture));
      if (batch.fixtures.size() == 64 && !publish())
        return reject("Physics2D Tilemap exceeds geometry or aggregate solver budgets.");
    }
    if (!publish())
      return reject("Physics2D Tilemap geometry is invalid.");
    next->tiles.insert_or_assign(id, std::move(binding));
  }
  const auto apply = [&](auto &bindings, const auto &values) {
    for (const auto &[id, value] : values) {
      auto old = bindings.find(id);
      if (old != bindings.end() && old->second.body && old->second.local == *value.definition &&
          Same(old->second.published, value.matrix))
        continue;
      const auto converted = WorldBody(*value.definition, value.matrix);
      if (!converted)
        return false;
      physics2d::Handle handle{};
      if (old == bindings.end() || !old->second.body) {
        const auto created = next->Ensure().CreateBody(*converted);
        if (!created)
          return false;
        handle = *created;
      } else {
        handle = old->second.body;
        if (old->second.local == *value.definition && Same(old->second.linear, value.linear)) {
          auto state = next->Ensure().ReadBody(handle);
          if (!state)
            return false;
          state->position = converted->position;
          state->angle = converted->angle;
          if (!next->solver->WriteBody(handle, *state))
            return false;
        } else if (!next->Ensure().ReplaceBody(handle, *converted))
          return false;
      }
      bindings.insert_or_assign(
          id, State::Binding{handle, *value.definition, value.matrix, value.linear});
    }
    return true;
  };
  if (!apply(next->entities, desired) || !apply(next->instances, pooled))
    return reject("Physics2D geometry, aggregate body/shape budget or binding is invalid.");
  state_.swap(next);
  return true;
}
bool PhysicsSession::Advance(double seconds, std::span<const PhysicsSceneView> views,
                             std::string *error) {
  auto &initial = *state_;
  initial.Check();
  if (!std::isfinite(seconds) || seconds < 0 ||
      seconds > initial.settings.step * initial.settings.maxSteps) {
    if (error)
      *error = "Physics2D time exceeds its fixed-step budget.";
    return false;
  }
  if (!Synchronize(*initial.world, views, error))
    return false;
  auto &s = *state_;
  if (!s.solver)
    return true;
  for (const auto &[id, tiles] : s.tiles) {
    static_cast<void>(id);
    if (!tiles.driver)
      continue;
    const auto driver = s.entities.find(tiles.driver);
    if (driver == s.entities.end())
      return false;
    const auto live = s.solver->ReadBody(driver->second.body);
    if (!live)
      return false;
    for (const auto body : tiles.bodies) {
      auto state = s.solver->ReadBody(body);
      if (!state)
        return false;
      state->position = live->position;
      state->angle = live->angle;
      state->velocity = live->velocity;
      state->angularVelocity = live->angularVelocity;
      state->enabled = live->enabled;
      if (!s.solver->WriteBody(body, *state))
        return false;
    }
  }
  const auto steps = s.solver->Advance(seconds);
  if (!steps) {
    if (error)
      *error = "Physics2D catch-up exceeds its fixed-step budget.";
    return false;
  }
  if (!*steps)
    return true;
  std::vector<runtime::TransformWrite> writes;
  std::vector<std::pair<Instance *, runtime::Transform>> poolWrites;
  std::map<runtime::Id, Matrix> published;
  std::map<PoolKey, Matrix> poolPublished;
  writes.reserve(s.entities.size());
  poolWrites.reserve(s.instances.size());
  for (const auto &view : views) {
    if (view.scene->Bodies().empty())
      continue;
    ScenePoses frame;
    if (!frame.Load(*s.world, view.scene->SceneId()))
      return false;
    std::map<runtime::Id, Matrix> planned;
    for (const auto &[id, body] : view.scene->Bodies()) {
      if (body.type == physics2d::BodyType::Static)
        continue;
      const auto bound = s.entities.find(id);
      const auto pose = frame.indices.find(id);
      if (bound == s.entities.end() || pose == frame.indices.end())
        return false;
      const auto live = s.solver->ReadBody(bound->second.body);
      if (!live)
        return false;
      auto matrix = frame.poses[pose->second].matrix;
      const double delta = live->angle - std::atan2(matrix[1], matrix[0]), c = std::cos(delta),
                   sn = std::sin(delta);
      const auto rotate = [&](unsigned column) {
        const double x = matrix[column], y = matrix[column + 1];
        matrix[column] = c * x - sn * y;
        matrix[column + 1] = sn * x + c * y;
      };
      rotate(0);
      rotate(4);
      matrix[12] = live->position.x;
      matrix[13] = live->position.y;
      planned.emplace(id, matrix);
    }
    const auto parentMatrix = [&](runtime::Id id) -> std::optional<Matrix> {
      std::vector<runtime::Id> path;
      while (id && !planned.contains(id)) {
        const auto found = frame.indices.find(id);
        if (found == frame.indices.end())
          return {};
        path.push_back(id);
        id = frame.scene->entities[found->second].parent;
      }
      Matrix matrix = id ? planned.at(id) : runtime::ToMatrix({});
      for (auto at = path.rbegin(); at != path.rend(); ++at) {
        const auto &entity = frame.scene->entities[frame.indices.at(*at)];
        matrix = runtime::MultiplyMatrices(matrix, runtime::ToMatrix(entity.transform));
        planned.emplace(*at, matrix);
      }
      return matrix;
    };
    for (const auto &[id, body] : view.scene->Bodies()) {
      if (body.type == physics2d::BodyType::Static)
        continue;
      const auto index = frame.indices.at(id);
      const auto &entity = frame.scene->entities[index];
      const auto parent = parentMatrix(entity.parent);
      if (!parent)
        return false;
      const auto live = *s.solver->ReadBody(s.entities.at(id).body);
      const double determinant = (*parent)[0] * (*parent)[5] - (*parent)[1] * (*parent)[4];
      if (!std::isfinite(determinant) || determinant == 0)
        return false;
      auto value = entity.transform;
      const double dx = live.position.x - (*parent)[12], dy = live.position.y - (*parent)[13];
      value.x = ((*parent)[5] * dx - (*parent)[4] * dy) / determinant;
      value.y = (-(*parent)[1] * dx + (*parent)[0] * dy) / determinant;
      const double x = std::cos(live.angle), y = std::sin(live.angle);
      const double localX = ((*parent)[5] * x - (*parent)[4] * y) / determinant;
      const double localY = (-(*parent)[1] * x + (*parent)[0] * y) / determinant;
      const double angle = std::atan2(localY, localX) - (value.sx < 0 ? 3.14159265358979323846 : 0);
      value.qx = value.qy = 0;
      value.qz = std::sin(angle / 2);
      value.qw = std::cos(angle / 2);
      if (!runtime::IsValidTransform(value))
        return false;
      writes.push_back({id, value});
      published.emplace(id, runtime::MultiplyMatrices(*parent, runtime::ToMatrix(value)));
    }
  }
  for (const auto &[key, binding] : s.instances) {
    if (binding.local.type == physics2d::BodyType::Static)
      continue;
    auto *instance = s.pool ? s.pool->Find(Handle(key)) : nullptr;
    const auto live = s.solver->ReadBody(binding.body);
    if (!instance || !live)
      return false;
    auto value = instance->transform;
    value.x = live->position.x;
    value.y = live->position.y;
    const double angle = live->angle - (value.sx < 0 ? 3.14159265358979323846 : 0);
    value.qx = value.qy = 0;
    value.qz = std::sin(angle / 2);
    value.qw = std::cos(angle / 2);
    if (!runtime::IsValidTransform(value))
      return false;
    poolWrites.emplace_back(instance, value);
    poolPublished.emplace(key, runtime::ToMatrix(value));
  }
  if (!s.world->SetTransforms(writes))
    return false;
  for (const auto &[instance, value] : poolWrites)
    instance->transform = value;
  for (const auto &[id, matrix] : published)
    s.entities.at(id).published = matrix;
  for (const auto &[key, matrix] : poolPublished)
    s.instances.at(key).published = matrix;
  for (auto &[id, tiles] : s.tiles) {
    static_cast<void>(id);
    if (tiles.driver && tiles.anchor) {
      const auto matrix = s.world->WorldMatrix(tiles.anchor);
      if (!matrix)
        return false;
      tiles.published = *matrix;
    }
  }
  return true;
}
bool PhysicsSession::SetEntityBody(SpriteScene &scene, runtime::Id id,
                                   std::optional<physics2d::BodyDef> body,
                                   std::span<const PhysicsSceneView> views) {
  state_->Check();
  if (&scene.WorldOwner() != state_->world ||
      std::ranges::none_of(views, [&](const auto &view) { return view.scene == &scene; }))
    return false;
  auto original = scene.bodies_;
  if (body) {
    if (!physics2d::ValidateBody(*body))
      return false;
    original.insert_or_assign(id, std::move(*body));
  } else
    original.erase(id);
  scene.bodies_.swap(original);
  struct Restore {
    SpriteScene &scene;
    std::map<runtime::Id, physics2d::BodyDef> &original;
    bool commit{};
    ~Restore() {
      if (!commit)
        scene.bodies_.swap(original);
    }
  } rollback{scene, original};
  if (!Synchronize(*state_->world, views))
    return false;
  rollback.commit = true;
  return true;
}
bool PhysicsSession::SetInstanceBody(InstanceHandle handle,
                                     std::optional<physics2d::BodyDef> body) {
  auto &s = *state_;
  s.Check();
  auto *instance = s.pool ? s.pool->Find(handle) : nullptr;
  if (!instance)
    return false;
  auto next = s.Fork(*s.world, s.pool);
  const auto key = Key(handle);
  const auto old = next->instances.find(key);
  if (!body) {
    if (old != next->instances.end()) {
      if (!next->solver->DestroyBody(old->second.body))
        return false;
      next->instances.erase(old);
    }
  } else {
    const auto matrix = runtime::ToMatrix(instance->transform);
    if (body->type != physics2d::BodyType::Static &&
        (!Near(instance->transform.qx, 0) || !Near(instance->transform.qy, 0)))
      return false;
    const auto converted = WorldBody(*body, matrix);
    if (!converted)
      return false;
    physics2d::Handle bound{};
    if (old == next->instances.end()) {
      const auto created = next->Ensure().CreateBody(*converted);
      if (!created)
        return false;
      bound = *created;
    } else {
      bound = old->second.body;
      if (!next->Ensure().ReplaceBody(bound, *converted))
        return false;
    }
    next->instances.insert_or_assign(
        key, State::Binding{bound, std::move(*body), matrix, ShapeLinear(matrix)});
  }
  state_.swap(next);
  return true;
}
std::optional<physics2d::Handle> PhysicsSession::EntityBody(runtime::Id id) const {
  state_->Check();
  const auto found = state_->entities.find(id);
  return found == state_->entities.end() ? std::nullopt : std::optional{found->second.body};
}
std::optional<physics2d::Handle> PhysicsSession::InstanceBody(InstanceHandle handle) const {
  state_->Check();
  const auto found = state_->instances.find(Key(handle));
  return found == state_->instances.end() || !state_->pool || !state_->pool->Find(handle)
             ? std::nullopt
             : std::optional{found->second.body};
}
std::optional<PhysicsOwner> PhysicsSession::Describe(physics2d::Handle handle) const {
  state_->Check();
  for (const auto &[entity, binding] : state_->entities)
    if (binding.body == handle)
      return PhysicsOwner{PhysicsOwner::Kind::Entity, entity, {}};
  for (const auto &[key, binding] : state_->instances)
    if (binding.body == handle && state_->pool && state_->pool->Find(Handle(key)))
      return PhysicsOwner{PhysicsOwner::Kind::Instance, 0, Handle(key)};
  for (const auto &[scene, binding] : state_->tiles)
    if (std::ranges::find(binding.bodies, handle) != binding.bodies.end())
      return PhysicsOwner{PhysicsOwner::Kind::Tilemap, binding.anchor ? binding.anchor : scene, {}};
  return {};
}
physics2d::World *PhysicsSession::Solver() noexcept {
  return state_->thread == std::this_thread::get_id() && (!state_->pool || !state_->pool->updating_)
             ? state_->solver.get()
             : nullptr;
}
const physics2d::World *PhysicsSession::Solver() const noexcept {
  return const_cast<PhysicsSession *>(this)->Solver();
}
std::optional<Bytes> PhysicsSession::Checkpoint() const {
  auto &s = *state_;
  s.Check();
  detail::Writer w;
  w.Float(s.settings.gravity.x);
  w.Float(s.settings.gravity.y);
  w.Double(s.settings.step);
  w.U32(s.settings.substeps);
  w.U32(s.settings.maxSteps);
  if (!s.solver) {
    w.U32(0);
    return std::move(w.bytes);
  }
  auto solver = s.solver->Checkpoint();
  if (!solver)
    return {};
  w.Text(*solver);
  auto handle = [&](physics2d::Handle h) {
    w.U64(h.owner);
    w.U32(h.index);
    w.U32(h.generation);
  };
  auto binding = [&](const State::Binding &b) {
    handle(b.body);
    w.Data(physics2d::EncodeBody(b.local));
    for (auto x : b.published)
      w.Double(x);
    for (auto x : b.linear)
      w.Double(x);
  };
  w.U32(static_cast<unsigned>(s.entities.size()));
  for (auto &[id, b] : s.entities) {
    w.U64(id);
    binding(b);
  }
  w.U32(static_cast<unsigned>(s.instances.size()));
  for (auto &[key, b] : s.instances) {
    auto h = Handle(key);
    w.U64(h.owner);
    w.U32(h.index);
    w.U32(h.generation);
    binding(b);
  }
  w.U32(static_cast<unsigned>(s.tiles.size()));
  for (auto &[id, t] : s.tiles) {
    w.U64(id);
    w.U64(t.anchor);
    w.U64(t.driver);
    w.U64(t.revision);
    w.Float(t.cellSize.x);
    w.Float(t.cellSize.y);
    w.Float(t.origin.x);
    w.Float(t.origin.y);
    w.U32(t.group);
    w.U32(t.mask);
    for (auto x : t.published)
      w.Double(x);
    w.U32(static_cast<unsigned>(t.bodies.size()));
    for (auto h : t.bodies)
      handle(h);
  }
  return std::move(w.bytes);
}
bool PhysicsSession::RestoreCheckpoint(std::span<const std::byte> bytes) {
  auto &s = *state_;
  s.Check();
  detail::Reader r(bytes);
  auto next = std::make_unique<State>(*s.world, s.pool);
  auto &d = next->settings;
  d.gravity = {r.Float(), r.Float()};
  d.step = r.Double();
  d.substeps = r.U32();
  d.maxSteps = r.U32();
  if (!physics2d::ValidateWorld(d))
    return false;
  auto solver = r.Text(foundation::kCheckpointSectionBytes);
  if (!r.Valid())
    return false;
  if (!solver.empty()) {
    next->solver = s.solver ? s.solver->Fork() : std::make_unique<physics2d::World>(d);
    if (!next->solver || !next->solver->RestorePlayerCheckpoint(solver))
      return false;
    const auto def = next->solver->Settings();
    if (def.gravity != d.gravity || def.step != d.step || def.substeps != d.substeps ||
        def.maxSteps != d.maxSteps)
      return false;
    std::set<physics2d::Handle> bound;
    auto handle = [&](physics2d::Handle &h) {
      h = {r.U64(), r.U32(), r.U32()};
      return next->solver->ReadBody(h) && bound.insert(h).second;
    };
    auto read = [&](auto &values) {
      for (auto &x : values) {
        x = r.Double();
        if (!std::isfinite(x))
          return false;
      }
      return r.Valid();
    };
    auto binding = [&](State::Binding &b) {
      if (!handle(b.body))
        return false;
      auto body = physics2d::DecodeBody(r.Data());
      if (!body)
        return false;
      b.local = std::move(*body);
      return read(b.published) && read(b.linear);
    };
    auto count = r.U32();
    if (count > 4096)
      return false;
    for (unsigned i = 0; i < count; ++i) {
      auto id = r.U64();
      if (!s.world->FindEntity(id) || next->entities.contains(id) || !binding(next->entities[id]))
        return false;
    }
    count = r.U32();
    if (count > 4096)
      return false;
    for (unsigned i = 0; i < count; ++i) {
      InstanceHandle h{r.U64(), r.U32(), r.U32()};
      if (!s.pool || !s.pool->Find(h) || next->instances.contains(Key(h)) ||
          !binding(next->instances[Key(h)]))
        return false;
    }
    count = r.U32();
    if (count > 256)
      return false;
    for (unsigned i = 0; i < count; ++i) {
      auto id = r.U64();
      if (!s.world->FindScene(id) || next->tiles.contains(id))
        return false;
      auto &t = next->tiles[id];
      t.anchor = r.U64();
      t.driver = r.U64();
      t.revision = r.U64();
      t.cellSize = {r.Float(), r.Float()};
      t.origin = {r.Float(), r.Float()};
      t.group = r.U32();
      t.mask = r.U32();
      if (!read(t.published))
        return false;
      auto n = r.U32();
      if (n > 4096)
        return false;
      t.bodies.resize(n);
      for (auto &h : t.bodies)
        if (!handle(h))
          return false;
    }
  }
  if (!r.Done())
    return false;
  state_.swap(next);
  return true;
}
physics2d::WorldDef PhysicsSession::Settings() const {
  state_->Check();
  return state_->settings;
}
bool PhysicsSession::Configure(physics2d::WorldDef settings) {
  state_->Check();
  if (!physics2d::ValidateWorld(settings))
    return false;
  if (state_->solver && !state_->solver->Configure(settings))
    return false;
  state_->settings = settings;
  return true;
}
std::unique_ptr<PhysicsSession> PhysicsSession::Fork(runtime::World &world,
                                                     InstancePool *pool) const {
  state_->Check();
  if (world.Kind() != runtime::WorldKind::Play || bool(pool) != bool(state_->pool) ||
      (pool && pool->owner_ != state_->pool->owner_))
    return {};
  auto result = std::make_unique<PhysicsSession>(world, pool);
  result->state_ = state_->Fork(world, pool);
  return result;
}
bool PhysicsSession::Rebind(runtime::World &world, InstancePool *pool) noexcept {
  if (state_->thread != std::this_thread::get_id() || world.Kind() != runtime::WorldKind::Play ||
      bool(pool) != bool(state_->pool) || (pool && pool->owner_ != state_->pool->owner_))
    return false;
  state_->world = &world;
  state_->pool = pool;
  return true;
}
void PhysicsSession::ForgetEntity(runtime::Id id) {
  state_->Check();
  for (auto at = state_->tiles.begin(); at != state_->tiles.end();) {
    if (at->second.anchor != id) {
      ++at;
      continue;
    }
    for (const auto body : at->second.bodies)
      if (state_->solver)
        state_->solver->DestroyBody(body);
    at = state_->tiles.erase(at);
  }
  const auto found = state_->entities.find(id);
  if (found != state_->entities.end()) {
    if (state_->solver)
      state_->solver->DestroyBody(found->second.body);
    state_->entities.erase(found);
  }
}
} // namespace nexora::twod
#endif
