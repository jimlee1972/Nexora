#include "Nexora/AIIntegration/NavMeshCharacterNavigation.h"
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
#include <future>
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
  Id scene{}, root{}, child{}, sentinel{}, scene2{}, root2{}, child2{};
};
Destination Target(std::array<double, 4> q = {0, 0, 0, 1},
                   std::array<double, 4> q2 = {0, 0, 0, 1}) {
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
  d.scene2 = d.world.LoadScene("Second agent");
  d.root2 = d.world.CreateEntity(d.scene2).id;
  auto &second_child = d.world.CreateEntity(d.scene2);
  d.child2 = second_child.id;
  second_child.parent = d.root2;
  second_child.light = true;
  second_child.light_data.intensity = 3.5;
  auto second = root_pose;
  second.x = -100;
  second.qx = q2[0];
  second.qy = q2[1];
  second.qz = q2[2];
  second.qw = q2[3];
  second.sx = -2;
  second.sy = .5;
  second.sz = 3;
  Require(d.world.SetTransforms(
              std::array{TransformWrite{d.root2, second}, TransformWrite{d.child2, local}}) &&
              d.world.Activate(d.scene2),
          "second independent active scene/root");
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
void Publish(Destination &d, Id root, const CharacterState &a) {
  const auto t =
      WithPosition(d.world.FindEntity(root)->transform, a.position.x, a.position.y, a.position.z);
  Require(d.world.SetTransforms(std::array{TransformWrite{root, t}}), "manual World control");
}

using Actors = std::array<CharacterState, 2>;
void Finish(NavigationFixture &f) {
  f.jobs.Stop();
  f.jobs.Start();
}
void Register(NavMeshCharacterNavigation &owner) {
  Require(owner.SetGoal(1, {7.5, 0, 4}) && owner.SetGoal(2, {7.5, 0, 4}),
          "two actual registered goals");
}
auto Inputs(Destination &d, Actors &actors, unsigned phase = 2) {
  const NavMeshFollowSettings settings{phase == 4 ? 0. : phase == 1 ? 2. : 5., .02};
  return std::array{NavMeshWorldAgentInput{1, &actors[0], d.root, settings, phase != 3},
                    NavMeshWorldAgentInput{2, &actors[1], d.root2, settings, phase != 3}};
}
bool SameActors(const Actors &a, const Actors &b) {
  return SameActor(a[0], b[0]) && SameActor(a[1], b[1]);
}
bool SameStats(const NavigationSchedulerStats &a, const NavigationSchedulerStats &b) {
  return a.submitted == b.submitted && a.completed == b.completed && a.cancelled == b.cancelled &&
         a.stale == b.stale && a.deferred == b.deferred && a.failed == b.failed &&
         a.max_processed_per_tick == b.max_processed_per_tick;
}
bool SameGoalFrame(const NavMeshNavigationFrame &a, const NavMeshNavigationFrame &b) {
  if (a.dispatched != b.dispatched || a.collected != b.collected ||
      a.retained_queries != b.retained_queries || a.agents.size() != b.agents.size())
    return false;
  for (std::size_t i = 0; i < a.agents.size(); ++i)
    if (a.agents[i].agent != b.agents[i].agent || a.agents[i].status != b.agents[i].status ||
        !SameFrame(a.agents[i].follow, b.agents[i].follow))
      return false;
  return true;
}
bool WholeWorld(const Destination &a, const Destination &b) {
  return SameWorld(a, b) && a.world.SaveScene(a.scene) == b.world.SaveScene(b.scene) &&
         a.world.SaveScene(a.scene2) == b.world.SaveScene(b.scene2) &&
         a.world.WorldMatrix(a.root2) == b.world.WorldMatrix(b.root2) &&
         a.world.WorldMatrix(a.child2) == b.world.WorldMatrix(b.child2);
}
NavMeshNavigationFrame Compare(NavigationFixture &f, NavMeshCharacterNavigation &actual,
                               NavMeshCharacterNavigation &control, Destination &target,
                               Destination &reference, Actors &actors, Actors &expected,
                               std::uint64_t tick, unsigned phase = 2, bool barrier = true) {
  auto source = Inputs(target, actors, phase);
  auto check = Inputs(reference, expected, phase);
  const auto count = phase == 7 ? 1U : 2U;
  std::array<NavMeshAgentInput, 2> legacy;
  for (unsigned i = 0; i < count; ++i)
    legacy[i] = {check[i].agent, check[i].character, check[i].settings, check[i].collision_ready};
  const auto seconds = phase == 1 ? .125 : .25;
  const auto b = control.Update(std::span(legacy).first(count), seconds, f.jobs, f.physics,
                                f.controller, tick);
  const auto a = actual.UpdateWorld(target.world, std::span(source).first(count), seconds, f.jobs,
                                    f.physics, f.controller, tick);
  Require(a && b, "actual and explicit legacy coordinator accepted");
  for (unsigned i = 0; i < count; ++i)
    Publish(reference, check[i].root_entity, expected[i]);
  Require(SameGoalFrame(*a, *b) && SameActors(actors, expected) && WholeWorld(target, reference) &&
              SameStats(actual.QueryStats(), control.QueryStats()) &&
              actual.LastTick() == control.LastTick(),
          "complete frame/query counters/actors/two scenes/full affine explicit control");
  Require(a->dispatched <= 1 && a->retained_queries <= 64, "shared budget/ticket bound");
  if (barrier && (a->dispatched || b->dispatched))
    Finish(f);
  return *a;
}
void Actions(NavMeshCharacterNavigation &owner, unsigned phase) {
  if (phase == 5)
    Require(owner.SetGoal(1, {6.5, 0, 4}), "changed latest goal");
  if (phase == 10)
    Require(owner.ClearGoal(1), "clear goal");
  if (phase == 12)
    Require(owner.Retry(2), "explicit retry");
  if (phase == 14)
    Require(owner.Remove(2) && owner.SetGoal(2, {7.5, 0, 4}), "remove and re-add identity");
}
struct WorkerGate final {
  struct State final {
    std::promise<void> release;
    std::shared_future<void> ready{release.get_future().share()};
    std::atomic<unsigned> entered{};
  };
  std::shared_ptr<State> state{std::make_shared<State>()};
  std::vector<core::JobHandle> handles;
  bool sent{};
  explicit WorkerGate(NavigationFixture &w) {
    for (unsigned i = 0; i < 2; ++i) {
      core::JobDescriptor d;
      d.function = [shared = state](const auto &) {
        ++shared->entered;
        Require(shared->ready.wait_for(10s) == std::future_status::ready,
                "gated native worker deadline");
      };
      handles.push_back(w.jobs.Submit(std::move(d)));
    }
    const auto end = std::chrono::steady_clock::now() + 5s;
    while (state->entered != 2) {
      Require(std::chrono::steady_clock::now() < end, "both actual Core workers entered gate");
      std::this_thread::sleep_for(1ms);
    }
  }
  void Send() {
    if (!sent) {
      state->release.set_value();
      sent = true;
    }
  }
  ~WorkerGate() { Send(); }
  void Finish(NavigationFixture &w) {
    Send();
    w.jobs.Stop();
    w.jobs.Start();
  }
};

void Model() {
  NavigationFixture f({Tile()});
  Require(f.physics.AddBody({2, {4, 0, -1}, {4.2, 5, 9}}), "actual tall wall");
  NavMeshNavigationFrame kept;
  for (unsigned n = 0; n < 256; ++n) {
    NavMeshCharacterNavigation actual(f.nav, 1), control(f.nav, 1);
    Register(actual);
    Register(control);
    Actors actors{Actor(.5 + double(n % 41) / 40), Actor(1.5 + double(n % 23) / 46)},
        expected = actors;
    auto target =
             Target({.1 + double(n % 7) / 10, .2, .3, 1}, {.2, .3, .1 + double(n % 5) / 10, 1}),
         reference = target;
    for (unsigned phase = 0; phase < 16; ++phase) {
      Actions(actual, phase);
      Actions(control, phase);
      const auto omitted_position = actors[1].position;
      if (phase == 7)
        actors[1].position.x = expected[1].position.x = 9;
      const auto frame =
          Compare(f, actual, control, target, reference, actors, expected, phase + 1, phase);
      if (n == 0 && phase == 0)
        kept = frame;
      if (phase == 7)
        actors[1].position = expected[1].position = omitted_position;
      if (phase == 0)
        Require(frame.dispatched == 1 && frame.retained_queries == 2 &&
                    frame.agents[0].status == NavMeshAgentStatus::Planning,
                "planning real shared worker work");
      if (phase == 3)
        Require(frame.agents[0].follow.status == NavMeshFollowStatus::WaitingForCollision,
                "collision readiness hold");
      if (phase == 4)
        Require(frame.agents[0].follow.status == NavMeshFollowStatus::Paused, "zero speed pause");
      if (phase == 7)
        Require(frame.agents.size() == 1, "omitted actor has no World publication");
    }
    Require(actors[0].position.x < 4 && actors[1].position.x < 4,
            "World follows actual blocked actors");
  }
  Require(kept.agents.size() == 2 && kept.agents[0].agent == 1 &&
              kept.agents[0].status == NavMeshAgentStatus::Planning,
          "owning frames survive later updates and owner/actor/World teardown");
  // Keep both workers occupied: cancelled requests remain charged until actual completion.
  {
    NavMeshCharacterNavigation a(f.nav, 1), b(f.nav, 1);
    Register(a);
    Register(b);
    Actors actors{Actor(), Actor(1.5)}, expected = actors;
    auto target = Target(), reference = target;
    WorkerGate gate(f);
    Compare(f, a, b, target, reference, actors, expected, 1, 2, false);
    for (unsigned i = 0; i < 12; ++i) {
      const Vec3 goal{i % 2 ? 6.5 : 7.5, 0, 4};
      Require(a.SetGoal(1, goal) && b.SetGoal(1, goal),
              "latest goal coalesces while native job queued");
      Compare(f, a, b, target, reference, actors, expected, i + 2, 2, false);
      Require(a.RetainedQueries() == 2 && a.QueryStats().submitted == 2 &&
                  actors[0].position.x == .5,
              "cancelled queued ticket stays charged; no synchronous path fallback");
    }
    gate.Finish(f);
    for (unsigned i = 0; i < 8; ++i)
      Compare(f, a, b, target, reference, actors, expected, i + 14);
  }
  {
    // A nearby goal arrives; topology and desired-key retirement preserve actual feet.
    NavMeshCharacterNavigation a(f.nav, 1), b(f.nav, 1);
    Register(a);
    Register(b);
    Require(a.SetGoal(1, {.51, 0, 4}) && b.SetGoal(1, {.51, 0, 4}), "arrival goal");
    Actors actors{Actor(), Actor(1.5)}, expected = actors;
    auto target = Target(), reference = target;
    Compare(f, a, b, target, reference, actors, expected, 1);
    const auto arrived = Compare(f, a, b, target, reference, actors, expected, 2);
    Require(arrived.agents[0].follow.status == NavMeshFollowStatus::Arrived &&
                actors[0].position.x == .5,
            "actual arrival hold");
    Compare(f, a, b, target, reference, actors, expected, 3);
    Require(f.nav.SetBlockers(std::array{NavMeshBlocker{1, {20, 0, 20}, {21, 1, 21}}}),
            "actual generation change");
    const auto stale = Compare(f, a, b, target, reference, actors, expected, 4);
    Require(stale.agents[0].status == NavMeshAgentStatus::Planning,
            "stale path replan holds and writes current feet");
    Require(f.nav.UpdateRevisions(std::array{NavMeshCellBinding{1, {1, 2}}}),
            "actual desired revision retirement");
    const auto waiting = Compare(f, a, b, target, reference, actors, expected, 5);
    Require(waiting.agents[0].status == NavMeshAgentStatus::WaitingForNavigation,
            "navigation unavailable World hold");
  }
  {
    NavigationFixture disconnected({Tile(), Tile(2, 10)});
    NavMeshCharacterNavigation a(disconnected.nav, 1), b(disconnected.nav, 1);
    Require(a.SetGoal(1, {15, 0, 4}) && b.SetGoal(1, {15, 0, 4}) && a.SetGoal(2, {15, 0, 4}) &&
                b.SetGoal(2, {15, 0, 4}),
            "actual unreachable goals");
    Actors actors{Actor(), Actor(1.5)}, expected = actors;
    auto target = Target(), reference = target;
    for (std::uint64_t tick = 1; tick <= 12; ++tick) {
      const auto frame = Compare(disconnected, a, b, target, reference, actors, expected, tick);
      if (tick >= 3)
        Require(frame.agents[0].status == NavMeshAgentStatus::Unreachable &&
                    frame.agents[1].status == NavMeshAgentStatus::Unreachable &&
                    a.QueryStats().submitted == 2,
                "unreachable latch keeps World holds without retry storm");
    }
  }
  std::cout
      << "GOAL_WORLD_MODEL scenarios256=1 agents2=1 files=1 core_jobs=1 explicit_publication=1 "
         "query_budget=1 retained_tickets=1 latest_goal=1 cancellation=1 omission=1 readd=1 "
         "failure_latch=1 actual_motor=1 collision=1 arrival=1 readiness=1 stale=1 retirement=1 "
         "full_frames=1 full_scenes=1 child_affine=1 sentinel=1 owning=1\n";
}
std::optional<NavMeshNavigationFrame> One(NavigationFixture &f, NavMeshCharacterNavigation &owner,
                                          Destination &d, CharacterState &actor, std::uint64_t tick,
                                          bool ready = true) {
  const std::array in{NavMeshWorldAgentInput{1, &actor, d.root, {5, .02}, ready}};
  return owner.UpdateWorld(d.world, in, .25, f.jobs, f.physics, f.controller, tick);
}
void Prepare(NavigationFixture &f, NavMeshCharacterNavigation &owner, Destination &d,
             CharacterState &a) {
  a = Actor(3);
  Require(owner.SetGoal(1, {7.5, 0, 4}), "single prepared goal");
  const std::array in{NavMeshWorldAgentInput{1, &a, d.root, {2, .02}, true}};
  const auto planning = owner.UpdateWorld(d.world, in, .1, f.jobs, f.physics, f.controller, 1);
  Require(planning && planning->dispatched == 1, "prepared actual query");
  Finish(f);
  const auto following = owner.UpdateWorld(d.world, in, .1, f.jobs, f.physics, f.controller, 2);
  Require(following && following->agents[0].status == NavMeshAgentStatus::Following &&
              following->retained_queries == 0 && a.position.x == 3.2,
          "prepared following state with no pending requests");
}
void Limits() {
  NavigationFixture f({Tile()});
  NavMeshCharacterNavigation owner(f.nav, 1);
  Register(owner);
  Actors actors{Actor(), Actor(1.5)};
  auto target = Target();
  const auto before = actors;
  for (unsigned kind = 0; kind < 11; ++kind) {
    auto bad = target;
    auto in = Inputs(bad, actors);
    double seconds = .1;
    if (kind == 0)
      in[1].root_entity = 0;
    if (kind == 1)
      in[1].root_entity = std::numeric_limits<Id>::max();
    if (kind == 2)
      in[1].root_entity = bad.child2;
    if (kind == 3)
      in[1].root_entity = in[0].root_entity;
    if (kind == 4)
      in[1].character = in[0].character;
    if (kind == 5)
      in[1].agent = in[0].agent;
    if (kind == 6)
      in[1].agent = 99;
    if (kind == 7)
      in[1].settings.speed = 6;
    if (kind == 8)
      seconds = 0;
    if (kind == 9)
      in[1].character = nullptr;
    if (kind == 10) {
      auto &e = bad.world.CreateEntity(bad.scene2);
      e.transform.sx = 0;
      in[1].root_entity = e.id;
    }
    const auto snapshot =
        std::array{bad.world.SaveScene(bad.scene), bad.world.SaveScene(bad.scene2)};
    allocation_failure_after = 0;
    const auto rejected =
        owner.UpdateWorld(bad.world, in, seconds, f.jobs, f.physics, f.controller, 1);
    allocation_failure_after = -1;
    Require(
        !rejected && !owner.LastTick() && owner.RetainedQueries() == 0 &&
            owner.QueryStats().submitted == 0 && SameActors(actors, before) &&
            std::array{bad.world.SaveScene(bad.scene), bad.world.SaveScene(bad.scene2)} == snapshot,
        "whole-batch noalloc association/parameter validation before collection and actor writes");
  }
  // Capacity boundary and old queued tickets stay bounded under actual new World entry point.
  NavMeshCharacterNavigation many(f.nav, 1);
  std::array<CharacterState, 64> all;
  std::array<NavMeshWorldAgentInput, 65> in;
  auto world = Target();
  for (unsigned i = 0; i < 64; ++i) {
    all[i] = Actor();
    const Id id = i == 0   ? world.root
                  : i == 1 ? world.root2
                           : world.world.CreateEntity(world.scene).id;
    Require(many.SetGoal(i + 1, {7.5, 0, 4}), "64 registered World roots");
    in[i] = {i + 1, &all[i], id, {5, .02}, true};
  }
  allocation_failure_after = 0;
  const auto oversized = many.UpdateWorld(world.world, in, .1, f.jobs, f.physics, f.controller, 1);
  allocation_failure_after = -1;
  Require(!oversized && !many.LastTick(), "65-item wrapper guard before projection");
  const auto accepted = many.UpdateWorld(world.world, std::span(in).first(64), .1, f.jobs,
                                         f.physics, f.controller, 1);
  Require(accepted && accepted->agents.size() == 64 && accepted->dispatched == 1 &&
              many.RetainedQueries() == 64,
          "real64-agent World admission and shared query bound");
  Finish(f);
  auto duplicate_root = in;
  duplicate_root[63].root_entity = duplicate_root[0].root_entity;
  const auto scene_snapshot =
      std::array{world.world.SaveScene(world.scene), world.world.SaveScene(world.scene2)};
  allocation_failure_after = 0;
  const auto uncollected = many.UpdateWorld(world.world, std::span(duplicate_root).first(64), .1,
                                            f.jobs, f.physics, f.controller, 2);
  allocation_failure_after = -1;
  Require(!uncollected && many.LastTick() == 1 && many.RetainedQueries() == 64 &&
              many.QueryStats().completed == 0 &&
              std::array{world.world.SaveScene(world.scene), world.world.SaveScene(world.scene2)} ==
                  scene_snapshot,
          "late invalid association refuses before collecting a real completed worker result");
  for (bool ready : {true, false}) {
    NavMeshCharacterNavigation reference(f.nav, 1);
    auto expected_world = Target();
    CharacterState expected;
    Prepare(f, reference, expected_world, expected);
    const auto baseline = expected_world;
    const auto baseline_actor = expected;
    const std::array legacy{NavMeshAgentInput{1, &expected, {5, .02}, ready}};
    allocations_seen = 0;
    count_allocations = true;
    const auto golden = reference.Update(legacy, .25, f.jobs, f.physics, f.controller, 3);
    count_allocations = false;
    const auto core = allocations_seen;
    Require(golden && core > 0 && golden->dispatched == 0 && golden->retained_queries == 0,
            "count true legacy prepared following work");
    Publish(expected_world, expected_world.root, expected);
    unsigned failures = 0, late = 0;
    bool done = false;
    for (long allowance = 0; allowance < 1024 && !done; ++allowance) {
      NavMeshCharacterNavigation trial(f.nav, 1);
      auto destination = Target();
      CharacterState state;
      Prepare(f, trial, destination, state);
      allocation_failure_after = allowance;
      try {
        const auto frame = One(f, trial, destination, state, 3, ready);
        allocation_failure_after = -1;
        Require(frame && SameGoalFrame(*frame, *golden) && SameActor(state, expected) &&
                    WholeWorld(destination, expected_world),
                "successful prepared coordinator allocation sweep");
        done = true;
      } catch (const std::bad_alloc &) {
        allocation_failure_after = -1;
        ++failures;
        late += std::size_t(allowance) >= core;
        Require(trial.LastTick() == 2 && trial.RetainedQueries() == 0 &&
                    SameActor(state, baseline_actor) && WholeWorld(destination, baseline),
                "prepared no-request case preserves complete actor/World/follower tick on "
                "allocation failure");
        const auto retry = One(f, trial, destination, state, 3, ready);
        Require(retry && SameGoalFrame(*retry, *golden) && SameActor(state, expected) &&
                    WholeWorld(destination, expected_world),
                "prepared same-tick full-state retry");
      }
    }
    Require(done && failures >= core + 3 && late >= 3,
            "counted prepared ready and held paths have three late World failures");
    NavMeshCharacterNavigation trial(f.nav, 1);
    auto retired = Target();
    CharacterState state;
    Prepare(f, trial, retired, state);
    Require(retired.world.RequestUnload(retired.scene), "late per-agent lifecycle refusal");
    const auto rejected = One(f, trial, retired, state, 3, ready);
    Require(rejected && rejected->agents[0].status == NavMeshAgentStatus::Rejected &&
                trial.LastTick() == 3 && SameActor(state, baseline_actor),
            "World rejection consumes coordinator tick while preserving actor/follower movement");
    allocation_failure_after = 0;
    const auto duplicate = One(f, trial, retired, state, 3, ready);
    allocation_failure_after = -1;
    Require(!duplicate, "retry coordinator on a later tick only");
    auto live = baseline;
    const auto retry = One(f, trial, live, state, 4, ready);
    Require(retry && SameActor(state, expected) && WholeWorld(live, expected_world),
            "later coordinator tick retries complete intended interval");
    retired.world.EndFrame();
    allocation_failure_after = 0;
    const auto unloaded = One(f, trial, retired, state, 5, ready);
    allocation_failure_after = -1;
    Require(!unloaded && trial.LastTick() == 4, "unloaded complete-batch admission guard");
  }
  {
    NavMeshCharacterNavigation batch(f.nav, 2);
    Register(batch);
    Actors a{Actor(3), Actor(2)};
    auto d = Target();
    auto inputs = Inputs(d, a);
    const auto p = batch.UpdateWorld(d.world, inputs, .1, f.jobs, f.physics, f.controller, 1);
    Require(p && p->dispatched == 2, "two real requests for partial publication case");
    Finish(f);
    Require(bool(batch.UpdateWorld(d.world, inputs, .1, f.jobs, f.physics, f.controller, 2)),
            "both following");
    const auto baseline = d;
    const auto previous = a;
    Require(d.world.RequestUnload(d.scene2), "only second target retires");
    const auto frame = batch.UpdateWorld(d.world, inputs, .25, f.jobs, f.physics, f.controller, 3);
    Require(
        frame && frame->agents[0].status == NavMeshAgentStatus::Following &&
            frame->agents[1].status == NavMeshAgentStatus::Rejected &&
            a[0].position.x > previous[0].position.x && SameActor(a[1], previous[1]) &&
            d.world.FindEntity(d.root2)->transform ==
                baseline.world.FindEntity(d.root2)->transform &&
            batch.LastTick() == 3,
        "per-agent rejection does not roll back accepted first actor or shared coordinator clock");
    auto live = baseline;
    auto next = Inputs(live, a);
    const auto retry = batch.UpdateWorld(live.world, next, .25, f.jobs, f.physics, f.controller, 4);
    Require(retry && retry->agents[0].status == NavMeshAgentStatus::Following &&
                retry->agents[1].status == NavMeshAgentStatus::Following &&
                std::abs(a[1].position.x - (previous[1].position.x + 1.25)) < 1e-10 &&
                live.world.FindEntity(live.root)->transform.x == a[0].position.x &&
                live.world.FindEntity(live.root2)->transform.x == a[1].position.x,
            "later batch resumes refused actor without replaying old movement");
  }
  f.jobs.Stop();
  allocation_failure_after = 0;
  const auto stopped = owner.UpdateWorld(target.world, Inputs(target, actors), .1, f.jobs,
                                         f.physics, f.controller, 1);
  allocation_failure_after = -1;
  Require(!stopped && !owner.LastTick(), "stopped pool noalloc admission");
  f.jobs.Start();
  std::cout << "GOAL_WORLD_LIMITS whole_batch_preflight=1 aliases=1 roots=1 parent=1 invalid_trs=1 "
               "parameters=1 capacity64=1 shared_budget=1 counted_core=1 "
               "prepared_ready_allocation=1 prepared_held_allocation=1 late_world_allocation=1 "
               "full_scenes=1 actor_follower=1 prepared_same_tick_retry=1 per_agent_rejected=1 "
               "partial_batch=1 coordinator_fence=1 later_tick_retry=1 unloaded=1 stopped_pool=1\n";
}
template <class T> void Array(const T &v, unsigned count) {
  std::cout << '[';
  for (unsigned i = 0; i < count; ++i) {
    if (i)
      std::cout << ',';
    std::cout << v[i];
  }
  std::cout << ']';
}
void Vector(SimulationVector v) { Array(std::array{v.x, v.y, v.z}, 3); }
void TransformValue(const Transform &t) {
  Array(std::array{t.x, t.y, t.z, t.qx, t.qy, t.qz, t.qw, t.sx, t.sy, t.sz}, 10);
}
void Wire() {
  NavigationFixture f({Tile()});
  Require(f.physics.AddBody({2, {4, 0, -1}, {4.2, 5, 9}}), "wire actual wall");
  unsigned id{};
  double x{}, y{};
  std::array<double, 4> q{}, q2{};
  while (std::cin >> id >> x >> y >> q[0] >> q[1] >> q[2] >> q[3] >> q2[0] >> q2[1] >> q2[2] >>
         q2[3]) {
    NavMeshCharacterNavigation owner(f.nav, 1);
    Register(owner);
    Actors actors{Actor(x), Actor(y)};
    auto d = Target(q, q2);
    for (unsigned phase = 0; phase < 12; ++phase) {
      Actions(owner, phase);
      auto inputs = Inputs(d, actors, phase);
      const unsigned count = phase == 7 ? 1 : 2;
      const auto frame =
          owner.UpdateWorld(d.world, std::span(inputs).first(count), phase == 1 ? .125 : .25,
                            f.jobs, f.physics, f.controller, phase + 1);
      Require(bool(frame), "wire actual goal World update");
      for (unsigned index = 0; index < 2; ++index) {
        const auto at =
            std::ranges::find(frame->agents, AgentId(index + 1), &NavMeshAgentFrame::agent);
        const auto *item = at == frame->agents.end() ? nullptr : &*at;
        const auto root = index ? d.root2 : d.root, child = index ? d.child2 : d.child,
                   scene = index ? d.scene2 : d.scene;
        std::cout << std::setprecision(17) << "{\"id\":" << id << ",\"phase\":" << phase
                  << ",\"agent\":" << index << ",\"tick\":" << *owner.LastTick()
                  << ",\"included\":" << (item != nullptr) << ",\"status\":";
        if (item)
          std::cout << unsigned(item->status);
        else
          std::cout << "null";
        std::cout << ",\"follow\":";
        if (item)
          std::cout << unsigned(item->follow.status);
        else
          std::cout << "null";
        std::cout << ",\"position\":";
        Vector(actors[index].position);
        std::cout << ",\"velocity\":";
        Vector(actors[index].velocity);
        std::cout << ",\"ground\":" << unsigned(actors[index].ground)
                  << ",\"ground_body\":" << actors[index].ground_body;
        std::cout << ",\"requested\":";
        if (item && item->follow.movement)
          Vector(item->follow.movement->requested_motion);
        else
          std::cout << "null";
        std::cout << ",\"actual\":";
        if (item && item->follow.movement)
          Vector(item->follow.movement->actual_motion);
        else
          std::cout << "null";
        std::cout << ",\"dispatched\":" << frame->dispatched
                  << ",\"collected\":" << frame->collected
                  << ",\"retained\":" << frame->retained_queries
                  << ",\"frame_agents\":" << frame->agents.size();
        const auto &stats = owner.QueryStats();
        std::cout << ",\"stats\":";
        Array(std::array<std::uint64_t, 7>{stats.submitted, stats.completed, stats.cancelled,
                                           stats.stale, stats.deferred, stats.failed,
                                           stats.max_processed_per_tick},
              7);
        std::cout << ",\"root\":";
        TransformValue(d.world.FindEntity(root)->transform);
        std::cout << ",\"world_matrix\":";
        Array(*d.world.WorldMatrix(root), 16);
        std::cout << ",\"child_world\":";
        Array(*d.world.WorldMatrix(child), 16);
        std::cout << ",\"child_local\":";
        TransformValue(d.world.FindEntity(child)->transform);
        std::cout << ",\"sentinel\":";
        TransformValue(d.world.FindEntity(d.sentinel)->transform);
        std::cout << ",\"hierarchy\":[" << (d.world.FindEntity(root)->parent == 0) << ','
                  << (d.world.FindEntity(child)->parent == root) << ','
                  << (d.world.FindEntity(d.sentinel)->parent == 0) << ']';
        std::cout << ",\"sentinel_components\":[" << d.world.FindEntity(d.sentinel)->mesh_renderer
                  << ',' << d.world.FindEntity(d.sentinel)->mesh_data.mesh << ','
                  << d.world.FindEntity(d.sentinel)->mesh_data.material.shader << ']';
        std::cout << ",\"child_light\":" << d.world.FindEntity(child)->light_data.intensity
                  << ",\"scene_active\":" << (d.world.FindScene(scene)->state == SceneState::Active)
                  << "}\n";
      }
      if (frame->dispatched)
        Finish(f);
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
  } catch (const std::exception &error) {
    allocation_failure_after = -1;
    count_allocations = false;
    std::cerr << error.what() << '\n';
    return 1;
  }
}
