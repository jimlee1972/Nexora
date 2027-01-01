#include "Nexora/AIIntegration/NavMeshCharacterFollower.h"
#include "Nexora/Math/Math.h"
#include "Nexora/Runtime/Runtime.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <new>
#include <random>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <utility>
namespace {
long allocation_failure_after = -1;
std::size_t allocations_seen{};
bool count_allocations{};
} // namespace
#if defined(__GNUC__)
__attribute__((visibility("default")))
#endif
void *operator new(std::size_t size) {
  if (count_allocations)
    ++allocations_seen;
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
#include "../NothrowAllocation.inc"
void operator delete(void *p) noexcept { std::free(p); }
void operator delete[](void *p) noexcept { std::free(p); }
void operator delete(void *p, std::size_t) noexcept { std::free(p); }
void operator delete[](void *p, std::size_t) noexcept { std::free(p); }
using namespace nexora;
using namespace nexora::ai;
using namespace nexora::ai::integration;
using namespace nexora::runtime;
using nexora::runtime::large_world::StreamingManager;
using namespace std::chrono_literals;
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
NavMeshTile Tile(std::uint32_t id = 1, double x = 0, double z = 0, double edge = 8) {
  return {{id, 1},
          {{x, 0, z}, {x + edge, 0, z}, {x + edge, 0, z + edge}, {x, 0, z + edge}},
          {{0, 1, 2}, {0, 2, 3}}};
}
struct Files final {
  std::filesystem::path root;
  Files() {
    std::random_device random;
    for (unsigned i = 0; i < 16; ++i) {
      root =
          std::filesystem::temp_directory_path() / ("nexora-nav-world-" + std::to_string(random()));
      std::error_code error;
      if (std::filesystem::create_directory(root, error))
        return;
    }
    throw std::runtime_error("temporary follower directory unavailable");
  }
  ~Files() {
    std::error_code error;
    std::filesystem::remove_all(root, error);
  }
  void Write(const NavMeshTile &tile) const {
    const auto bytes = EncodeNavMeshTile(tile);
    Require(!bytes.empty(), "valid owning NXNM source geometry");
    std::ofstream out(root / (std::to_string(tile.key.id) + "_1.nxnav"), std::ios::binary);
    out.write(reinterpret_cast<const char *>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
    Require(bool(out), "actual cooked source write");
  }
};
struct NavigationFixture final {
  Files files;
  StreamingManager manager{{100000, 0}, 0};
  NavMeshCellStreamer nav{CreateDirectoryNavMeshSource(files.root)};
  runtime::PhysicsWorld physics;
  runtime::CharacterController controller{{.05, 1.8, 1, 50, .4, .25}};
  core::JobSystem jobs{2};
  std::uint64_t tick{1};
  explicit NavigationFixture(std::vector<NavMeshTile> tiles) {
    std::vector<NavMeshCellBinding> bindings;
    for (const auto &tile : tiles) {
      files.Write(tile);
      auto low = tile.vertices.front(), high = low;
      for (auto v : tile.vertices) {
        low.x = std::min(low.x, v.x);
        low.y = std::min(low.y, v.y);
        low.z = std::min(low.z, v.z);
        high.x = std::max(high.x, v.x);
        high.y = std::max(high.y, v.y);
        high.z = std::max(high.z, v.z);
      }
      Require(manager.AddCell({tile.key.id,
                               1000 + tile.key.id,
                               2000 + tile.key.id,
                               {{low.x, low.y - 1, low.z}, {high.x, high.y + 1, high.z}},
                               100,
                               0,
                               10,
                               0}),
              "real Runtime cell");
      bindings.push_back({tile.key.id, tile.key});
    }
    Require(nav.BindCells(bindings) && manager.AddOrUpdateSource({90, {2, 0, 2}, 100, 100, 1}) &&
                manager.Update(),
            "real Runtime catalog and granted demand");
    jobs.Start();
    const auto deadline = std::chrono::steady_clock::now() + 10s;
    while (nav.Metrics().ready != tiles.size()) {
      Require(nav.Synchronize(manager, jobs, tick++), "actual source work synchronization");
      Require(std::chrono::steady_clock::now() < deadline, "actual source load deadline");
      std::this_thread::sleep_for(1ms);
    }
    Require(physics.AddBody({1, {-10, -1, -10}, {20, 0, 20}}), "actual supporting collision body");
  }
  ~NavigationFixture() { jobs.Stop(); }
  ai::NavigationPath Query(Vec3 from, Vec3 to) {
    const auto a = nav.Locate(from), b = nav.Locate(to);
    Require(a && b, "demand-ready query endpoints");
    NavigationQueryScheduler scheduler(1);
    const auto t = tick++;
    Require(scheduler.Submit(1, *a, *b, 0, t, nav.Mesh().World().Generation()) &&
                scheduler.Dispatch(jobs, nav.Mesh().World(), t) == 1,
            "actual Core path snapshot");
    jobs.Stop();
    Require(scheduler.Collect(nav.Mesh().World().Generation()) == 1,
            "actual Core result collection");
    const auto results = scheduler.DrainResults();
    Require(results.size() == 1 && results[0].path, "actual scheduled path ready");
    jobs.Start();
    return *results[0].path;
  }
};
struct Destination final {
  World world{WorldKind::Play};
  Id scene{}, root{}, child{}, sentinel{};
};
Destination Target(std::array<double, 4> q = {0, 0, 0, 1}) {
  Destination d;
  d.scene = d.world.LoadScene("Character target");
  d.root = d.world.CreateEntity(d.scene).id;
  {
    auto &child = d.world.CreateEntity(d.scene);
    d.child = child.id;
    child.parent = d.root;
    child.light = true;
    child.light_data.intensity = 2.5;
  }
  {
    auto &sibling = d.world.CreateEntity(d.scene);
    d.sentinel = sibling.id;
    sibling.mesh_renderer = true;
    sibling.mesh_data.mesh = 78;
    sibling.mesh_data.material.shader = 9;
  }
  Transform root_pose;
  root_pose.x = 100;
  root_pose.y = 200;
  root_pose.z = -300;
  root_pose.sx = 2;
  root_pose.sy = 3;
  root_pose.sz = -4;
  root_pose.qx = q[0];
  root_pose.qy = q[1];
  root_pose.qz = q[2];
  root_pose.qw = q[3];
  Transform local;
  local.x = .25;
  local.y = .5;
  local.z = -.75;
  local.sx = .5;
  local.sy = 1.5;
  local.sz = 2;
  const auto child_q = Axis(2, .3);
  local.qx = child_q.x;
  local.qy = child_q.y;
  local.qz = child_q.z;
  local.qw = child_q.w;
  Transform sentinel;
  sentinel.x = 7;
  sentinel.y = 8;
  sentinel.z = 9;
  sentinel.sx = 1.25;
  sentinel.sy = 2.5;
  sentinel.sz = -.75;
  const auto sibling_q = Axis(1, .4);
  sentinel.qx = sibling_q.x;
  sentinel.qy = sibling_q.y;
  sentinel.qz = sibling_q.z;
  sentinel.qw = sibling_q.w;
  Require(d.world.SetTransforms(std::array{TransformWrite{d.root, root_pose},
                                           TransformWrite{d.child, local},
                                           TransformWrite{d.sentinel, sentinel}}) &&
              d.world.Activate(d.scene),
          "real active Play World target hierarchy");
  return d;
}
bool SameWorld(const Destination &a, const Destination &b) {
  const auto *ar = a.world.FindEntity(a.root), *br = b.world.FindEntity(b.root);
  const auto *ac = a.world.FindEntity(a.child), *bc = b.world.FindEntity(b.child);
  const auto *as = a.world.FindEntity(a.sentinel), *bs = b.world.FindEntity(b.sentinel);
  return ar && br && ac && bc && as && bs && ar->transform == br->transform && ar->parent == 0 &&
         br->parent == 0 && ac->parent == a.root && bc->parent == b.root &&
         ac->transform == bc->transform && ac->light && bc->light &&
         ac->light_data.intensity == bc->light_data.intensity && as->parent == 0 &&
         bs->parent == 0 && as->transform == bs->transform && as->mesh_renderer &&
         bs->mesh_renderer && as->mesh_data.mesh == 78 && bs->mesh_data.mesh == 78 &&
         as->mesh_data.material.shader == 9 && bs->mesh_data.material.shader == 9 &&
         a.world.WorldMatrix(a.root) == b.world.WorldMatrix(b.root) &&
         a.world.WorldMatrix(a.child) == b.world.WorldMatrix(b.child) &&
         a.world.FindScene(a.scene)->state == SceneState::Active &&
         b.world.FindScene(b.scene)->state == SceneState::Active;
}

CharacterState Actor(double x = .5) {
  CharacterState a;
  a.position = {x, 0, 4};
  a.ground = CharacterGroundState::OnGround;
  a.velocity = {7, 0, -3};
  return a;
}
bool SameActor(const CharacterState &a, const CharacterState &b) {
  return a.position == b.position && a.velocity == b.velocity && a.ground == b.ground &&
         a.crouched == b.crouched && a.ground_body == b.ground_body;
}
bool SameFrame(const NavMeshFollowFrame &a, const NavMeshFollowFrame &b) {
  if (a.status != b.status || bool(a.movement) != bool(b.movement))
    return false;
  if (!a.movement)
    return true;
  const auto &x = *a.movement, &y = *b.movement;
  return x.requested_motion == y.requested_motion && x.actual_motion == y.actual_motion &&
         x.motion_error == y.motion_error && x.desired_velocity == y.desired_velocity &&
         x.resolved_velocity == y.resolved_velocity && x.ground_normal == y.ground_normal &&
         x.ground == y.ground;
}
void Publish(Destination &d, const CharacterState &a) {
  const auto t =
      WithPosition(d.world.FindEntity(d.root)->transform, a.position.x, a.position.y, a.position.z);
  Require(d.world.SetTransforms(std::array{TransformWrite{d.root, t}}), "manual World control");
}
std::optional<NavMeshFollowFrame> Step(NavigationFixture &f, NavMeshCharacterFollower &owner,
                                       Destination &d, CharacterState &a, std::uint64_t tick,
                                       double dt = .25, NavMeshFollowSettings settings = {5, .02},
                                       bool ready = true) {
  return owner.TickWorld(d.world, d.root, a, dt, f.physics, f.controller, tick, settings, ready);
}
void Wall(NavigationFixture &f) {
  Require(f.physics.AddBody({2, {4, 0, -1}, {4.2, 5, 9}}), "actual uncrossable wall");
}
NavMeshFollowStatus Compare(NavigationFixture &f, NavMeshCharacterFollower &actual,
                            NavMeshCharacterFollower &control, Destination &world,
                            Destination &reference, CharacterState &actor, CharacterState &expected,
                            std::uint64_t tick, double dt = .25,
                            NavMeshFollowSettings settings = {5, .02}, bool ready = true) {
  const auto b = control.Tick(expected, dt, f.physics, f.controller, tick, settings, ready);
  const auto a = Step(f, actual, world, actor, tick, dt, settings, ready);
  Require(a && b, "actual and explicit-control follower accepted");
  Publish(reference, expected);
  Require(SameFrame(*a, *b) && SameActor(actor, expected) && SameWorld(world, reference) &&
              world.world.SaveScene(world.scene) == reference.world.SaveScene(reference.scene) &&
              actual.LastTick() == control.LastTick(),
          "full frame/actor/scene/affine/tick manual control");
  return a->status;
}
void Model() {
  NavigationFixture f({Tile()});
  Wall(f);
  const auto path = f.Query({.5, 0, 4}, {7.5, 0, 4});
  for (unsigned n = 0; n < 2048; ++n) {
    NavMeshCharacterFollower actual(f.nav), control(f.nav);
    auto actor = Actor(.5 + double(n % 101) / 50), expected = actor;
    auto world = Target({.1 + double(n % 7) / 10, .2, .3, 1}), reference = world;
    Compare(f, actual, control, world, reference, actor, expected, 1);
    Require(actual.Adopt(path, {actor.position.x, 0, 4}, {7.5, 0, 4}) &&
                control.Adopt(path, {actor.position.x, 0, 4}, {7.5, 0, 4}),
            "owning source corridor");
    for (unsigned phase = 1; phase < 8; ++phase) {
      const bool ready = phase != 3;
      const auto settings = NavMeshFollowSettings{phase == 4 ? 0. : phase == 1 ? 2. : 5., .02};
      Compare(f, actual, control, world, reference, actor, expected, phase + 1,
              phase == 1 ? .125 : .25, settings, ready);
    }
    actual.Cancel();
    control.Cancel();
    Compare(f, actual, control, world, reference, actor, expected, 9);
    Require(actual.Adopt(path, {actor.position.x, 0, 4}, {7.5, 0, 4}) &&
                control.Adopt(path, {actor.position.x, 0, 4}, {7.5, 0, 4}),
            "readopt without rewinding tick");
    Compare(f, actual, control, world, reference, actor, expected, 10);
    Require(actor.position.x < 4 && actor.velocity == SimulationVector{},
            "actual blocked no drift or catch-up");
  }
  // Arrival and deviation are holds too; independently supplied destinations do not move actors.
  NavMeshCharacterFollower actual(f.nav), control(f.nav);
  auto actor = Actor(), expected = actor;
  auto world = Target(), reference = world;
  const auto short_path = f.Query({.5, 0, 4}, {.51, 0, 4});
  Require(actual.Adopt(short_path, {.5, 0, 4}, {.51, 0, 4}) &&
              control.Adopt(short_path, {.5, 0, 4}, {.51, 0, 4}),
          "short arrival corridor");
  Require(Compare(f, actual, control, world, reference, actor, expected, 1) ==
              NavMeshFollowStatus::Arrived,
          "arrival hold status");
  Require(actor.position.x == .5 && actor.velocity == SimulationVector{},
          "arrival holds actual feet");
  actor.position.x = expected.position.x = -1;
  Require(Compare(f, actual, control, world, reference, actor, expected, 2) ==
              NavMeshFollowStatus::NeedsPath,
          "deviation hold status");
  Require(f.nav.UpdateRevisions(std::array{NavMeshCellBinding{1, {1, 2}}}),
          "desired revision masks old geometry");
  actor = expected = Actor();
  Require(Compare(f, actual, control, world, reference, actor, expected, 3) ==
              NavMeshFollowStatus::NeedsPath,
          "desired-key retirement hold status");
  Require(f.nav.SetBlockers(std::array{NavMeshBlocker{1, {20, 0, 20}, {21, 1, 21}}}) &&
              f.nav.Mesh().World().Generation() != short_path.generation,
          "actual topology generation advances");
  Require(Compare(f, actual, control, world, reference, actor, expected, 4) ==
              NavMeshFollowStatus::NeedsPath,
          "stale generation hold status");
  // A real L-shaped surface checks face cursor advancement and the exact funnel corner.
  NavigationFixture corner({Tile(1, 0, 0, 1), Tile(2, 1, 0, 1), Tile(3, 1, 1, 1)});
  const Vec3 start{.2, 0, .5}, goal{1.5, 0, 1.8};
  const auto turn = corner.Query(start, goal);
  NavMeshCharacterFollower a(corner.nav), b(corner.nav);
  Require(a.Adopt(turn, start, goal) && b.Adopt(turn, start, goal), "real corner corridor");
  actor = expected = Actor(.2);
  actor.position.z = expected.position.z = .5;
  world = Target();
  reference = world;
  bool seen_corner = false, arrived = false;
  for (std::uint64_t tick = 1; tick < 80; ++tick) {
    Compare(corner, a, b, world, reference, actor, expected, tick, .2);
    seen_corner |= std::hypot(actor.position.x - 1, actor.position.z - 1) < 1e-8;
    if (std::hypot(actor.position.x - goal.x, actor.position.z - goal.z) <= .02) {
      arrived = true;
      break;
    }
  }
  Require(seen_corner && arrived, "actual corner cursor reaches goal without shortcut");
  std::cout << "NAV_WORLD_MODEL replay2048=1 files=1 core_jobs=1 explicit_publication=1 "
               "actual_motor=1 collision=1 corner=1 arrival=1 idle=1 paused=1 waiting=1 stale=1 "
               "deviation=1 resolved_world=1 rotation_scale=1 child_affine=1 sentinel=1 "
               "full_scene=1 cancel_fence=1 no_catchup=1\n";
}
void Limits() {
  NavigationFixture f({Tile()});
  const auto path = f.Query({.5, 0, 4}, {7.5, 0, 4});
  const auto prepare = [&](NavMeshCharacterFollower &owner, Destination &d, CharacterState &a) {
    a = Actor(3);
    Require(owner.Adopt(path, {3, 0, 4}, {7.5, 0, 4}) && Step(f, owner, d, a, 1, .1, {2, .02}),
            "baseline prepared follower");
  };
  NavMeshCharacterFollower original(f.nav);
  auto destination = Target();
  CharacterState actor;
  prepare(original, destination, actor);
  const auto snapshot = destination.world.SaveScene(destination.scene);
  for (unsigned kind = 0; kind < 8; ++kind) {
    auto target = destination;
    auto state = actor;
    auto id = target.root;
    double dt = .25;
    NavMeshFollowSettings settings{5, .02};
    if (kind == 0)
      id = 0;
    if (kind == 1)
      id = std::numeric_limits<Id>::max();
    if (kind == 2)
      id = target.child;
    if (kind == 3) {
      const auto scene = target.world.LoadScene("Invalid target");
      auto &entity = target.world.CreateEntity(scene);
      entity.transform.sx = 0;
      id = entity.id;
    }
    if (kind == 4)
      dt = 0;
    if (kind == 5)
      state.position.x = std::numeric_limits<double>::infinity();
    if (kind == 6)
      settings.speed = 6;
    const auto before = state;
    allocation_failure_after = 0;
    const auto rejected = original.TickWorld(target.world, id, state, dt, f.physics, f.controller,
                                             kind == 7 ? 1 : 2, settings);
    allocation_failure_after = -1;
    Require(!rejected && original.LastTick() == 1 && SameActor(state, before) &&
                destination.world.SaveScene(destination.scene) == snapshot,
            "noalloc destination/input/tick guards");
  }
  for (bool ready : {true, false}) {
    NavMeshCharacterFollower control(f.nav);
    auto expected_world = Target();
    CharacterState expected;
    prepare(control, expected_world, expected);
    allocations_seen = 0;
    count_allocations = true;
    const auto golden = control.Tick(expected, .25, f.physics, f.controller, 2, {5, .02}, ready);
    count_allocations = false;
    const auto core = allocations_seen;
    Require(golden && core > 0, "positive real legacy funnel/pose preparation allocations");
    Publish(expected_world, expected);
    unsigned failures = 0, late = 0;
    bool done = false;
    for (long allowance = 0; allowance < 512 && !done; ++allowance) {
      NavMeshCharacterFollower trial(f.nav);
      auto target = Target();
      CharacterState state;
      prepare(trial, target, state);
      const auto before = state;
      allocation_failure_after = allowance;
      try {
        const auto frame = Step(f, trial, target, state, 2, .25, {5, .02}, ready);
        allocation_failure_after = -1;
        Require(frame && SameFrame(*frame, *golden) && SameActor(state, expected) &&
                    SameWorld(target, expected_world),
                "successful exhaustive World sweep");
        done = true;
      } catch (const std::bad_alloc &) {
        allocation_failure_after = -1;
        ++failures;
        late += std::size_t(allowance) >= core;
        Require(trial.LastTick() == 1 && SameActor(state, before) &&
                    target.world.SaveScene(target.scene) == snapshot,
                "allocation refusal preserves entire scene/actor/cursor/motor/tick");
        const auto retry = Step(f, trial, target, state, 2, .25, {5, .02}, ready);
        Require(retry && SameFrame(*retry, *golden) && SameActor(state, expected) &&
                    SameWorld(target, expected_world),
                "same-tick full frame/face cursor/motor/World retry");
      }
    }
    Require(done && failures >= core + 3 && late >= 3,
            "three late World failures after counted follower work on ready and held paths");
    NavMeshCharacterFollower trial(f.nav);
    auto target = Target();
    CharacterState state;
    prepare(trial, target, state);
    const auto before = state;
    Require(target.world.RequestUnload(target.scene), "actual late lifecycle refusal");
    allocations_seen = 0;
    count_allocations = true;
    const auto rejected = Step(f, trial, target, state, 2, .25, {5, .02}, ready);
    count_allocations = false;
    Require(!rejected && allocations_seen >= core + 3 && trial.LastTick() == 1 &&
                SameActor(state, before) &&
                target.world.FindEntity(target.root)->transform ==
                    destination.world.FindEntity(destination.root)->transform,
            "unloading after full preparation preserves follower");
    auto replacement = destination;
    const auto retry = Step(f, trial, replacement, state, 2, .25, {5, .02}, ready);
    Require(retry && SameFrame(*retry, *golden) && SameWorld(replacement, expected_world),
            "live replacement same-tick retry");
    target.world.EndFrame();
    allocation_failure_after = 0;
    const auto unloaded = Step(f, trial, target, state, 3);
    allocation_failure_after = -1;
    Require(!unloaded && trial.LastTick() == 2, "unloaded noalloc guard");
  }
  // Idle holds have no core allocations but must still roll back their velocity reset.
  NavMeshCharacterFollower idle(f.nav);
  auto target = Target();
  auto state = Actor();
  const auto before = state;
  allocation_failure_after = 0;
  try {
    static_cast<void>(Step(f, idle, target, state, 1));
    Require(false, "World allocation must fail");
  } catch (const std::bad_alloc &) {
    allocation_failure_after = -1;
  }
  Require(!idle.LastTick() && SameActor(state, before),
          "idle hold keeps old velocity on World failure");
  Require(bool(Step(f, idle, target, state, 1)) && state.velocity == SimulationVector{},
          "idle same-tick retry");
  std::cout << "NAV_WORLD_LIMITS destination_preflight=1 parent_guard=1 invalid_trs=1 "
               "input_guard=1 tick_fence=1 ready_allocation=1 held_allocation=1 counted_core=1 "
               "late_world_allocation=1 full_scene=1 actor=1 cursor_motor=1 same_tick_retry=1 "
               "unloading=1 unloaded=1 idle_hold=1\n";
}
template <class T> void Array(const T &m, unsigned size) {
  std::cout << '[';
  for (unsigned i = 0; i < size; ++i) {
    if (i)
      std::cout << ',';
    std::cout << m[i];
  }
  std::cout << ']';
}
void Vector(SimulationVector v) { Array(std::array{v.x, v.y, v.z}, 3); }
void TransformValue(const Transform &t) {
  Array(std::array{t.x, t.y, t.z, t.qx, t.qy, t.qz, t.qw, t.sx, t.sy, t.sz}, 10);
}
void Wire() {
  NavigationFixture f({Tile()});
  Wall(f);
  const auto path = f.Query({.5, 0, 4}, {7.5, 0, 4});
  unsigned id{};
  double x{};
  std::array<double, 4> q{};
  while (std::cin >> id >> x >> q[0] >> q[1] >> q[2] >> q[3]) {
    NavMeshCharacterFollower owner(f.nav);
    auto target = Target(q);
    auto actor = Actor(x);
    for (unsigned phase = 0; phase < 10; ++phase) {
      if (phase == 1 || phase == 9)
        Require(owner.Adopt(path, {actor.position.x, 0, 4}, {7.5, 0, 4}), "wire real corridor");
      if (phase == 8)
        owner.Cancel();
      const auto frame = Step(f, owner, target, actor, phase + 1, phase == 1 ? .125 : .25,
                              {phase == 4   ? 0.
                               : phase == 1 ? 2.
                                            : 5.,
                               .02},
                              phase != 3);
      Require(bool(frame), "wire actual follower TickWorld");
      auto &world = target.world;
      std::cout << std::setprecision(17) << "{\"id\":" << id << ",\"phase\":" << phase
                << ",\"tick\":" << *owner.LastTick() << ",\"status\":" << unsigned(frame->status)
                << ",\"position\":";
      Vector(actor.position);
      std::cout << ",\"velocity\":";
      Vector(actor.velocity);
      std::cout << ",\"ground\":" << unsigned(actor.ground)
                << ",\"ground_body\":" << actor.ground_body;
      std::cout << ",\"requested\":";
      if (frame->movement)
        Vector(frame->movement->requested_motion);
      else
        std::cout << "null";
      std::cout << ",\"actual\":";
      if (frame->movement)
        Vector(frame->movement->actual_motion);
      else
        std::cout << "null";
      std::cout << ",\"root\":";
      TransformValue(world.FindEntity(target.root)->transform);
      std::cout << ",\"world_matrix\":";
      Array(*world.WorldMatrix(target.root), 16);
      std::cout << ",\"child_world\":";
      Array(*world.WorldMatrix(target.child), 16);
      std::cout << ",\"child_local\":";
      TransformValue(world.FindEntity(target.child)->transform);
      std::cout << ",\"sentinel\":";
      TransformValue(world.FindEntity(target.sentinel)->transform);
      std::cout << ",\"hierarchy\":[" << (world.FindEntity(target.root)->parent == 0) << ','
                << (world.FindEntity(target.child)->parent == target.root) << ','
                << (world.FindEntity(target.sentinel)->parent == 0) << ']';
      std::cout << ",\"sentinel_components\":[" << world.FindEntity(target.sentinel)->mesh_renderer
                << ',' << world.FindEntity(target.sentinel)->mesh_data.mesh << ','
                << world.FindEntity(target.sentinel)->mesh_data.material.shader << ']';
      std::cout << ",\"child_light\":" << world.FindEntity(target.child)->light_data.intensity
                << ",\"scene_active\":"
                << (world.FindScene(target.scene)->state == SceneState::Active) << "}\n";
    }
  }
}
} // namespace
int main(int argc, char **argv) {
  try {
    const std::string_view mode = argc > 1 ? argv[1] : "model";
    if (mode == "model")
      Model();
    else if (mode == "limits")
      Limits();
    else if (mode == "wire")
      Wire();
    else
      return 2;
    return 0;
  } catch (const std::exception &e) {
    allocation_failure_after = -1;
    count_allocations = false;
    std::cerr << e.what() << '\n';
    return 1;
  }
}
