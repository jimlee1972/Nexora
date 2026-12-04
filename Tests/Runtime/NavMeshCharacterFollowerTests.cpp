#include "Nexora/AIIntegration/NavMeshCharacterFollower.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>
#include <thread>

using namespace nexora;
using namespace nexora::ai;
using namespace nexora::ai::integration;
using namespace nexora::runtime::large_world;
using namespace std::chrono_literals;
namespace {
void Require(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}
NavMeshTile Square(std::uint32_t id, double x, double z = 0) {
  return {{id, 1},
          {{x, 0, z}, {x + 1, 0, z}, {x + 1, 0, z + 1}, {x, 0, z + 1}},
          {{0, 1, 2}, {0, 2, 3}}};
}
Vec3 Position(const runtime::CharacterState &s) {
  return {s.position.x, s.position.y, s.position.z};
}
bool Near(Vec3 a, Vec3 b, double distance = 1e-10) {
  return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z) <= distance;
}
struct Files final {
  std::filesystem::path root;
  Files() {
    std::random_device random;
    for (unsigned i = 0; i < 16; ++i) {
      root = std::filesystem::temp_directory_path() / ("nexora-follow-" + std::to_string(random()));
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
struct World final {
  Files files;
  StreamingManager manager{{100000, 0}, 0};
  NavMeshCellStreamer nav{CreateDirectoryNavMeshSource(files.root)};
  runtime::PhysicsWorld physics;
  runtime::CharacterController controller{{.05, 1.8, 1, 50, .4, .25}};
  core::JobSystem jobs{2};
  std::uint64_t tick{1};
  explicit World(std::vector<NavMeshTile> tiles) {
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
  ~World() { jobs.Stop(); }
  NavigationPath Query(Vec3 from, Vec3 to) {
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
std::vector<NavMeshTile> Strip() {
  return {Square(1, 0), Square(2, 1), Square(3, 2), Square(4, 3)};
}
runtime::CharacterState Actor(Vec3 point) {
  runtime::CharacterState actor;
  actor.position = {point.x, point.y, point.z};
  actor.ground = runtime::CharacterGroundState::OnGround;
  return actor;
}
NavMeshFollowFrame Step(World &w, NavMeshCharacterFollower &f, runtime::CharacterState &actor,
                        NavMeshFollowSettings settings = {3, .02}, bool collision_ready = true) {
  const auto frame =
      f.Tick(actor, .2, w.physics, w.controller, w.tick++, settings, collision_ready);
  Require(frame.has_value(), "valid native follower tick");
  return *frame;
}
void CornerAndOwnership() {
  World w({Square(1, 0), Square(2, 1), Square(3, 1, 1)});
  const Vec3 start{.2, 0, .5}, goal{1.5, 0, 1.8};
  auto path = w.Query(start, goal);
  const auto original = path;
  NavMeshCharacterFollower follower(w.nav);
  Require(follower.Adopt(path, start, goal), "actual surface corridor adoption");
  path.nodes.clear();
  auto actor = Actor(start);
  bool corner = false, arrived = false;
  for (unsigned i = 0; i < 80; ++i) {
    const auto before = Position(actor);
    const auto frame = Step(w, follower, actor, {5, .02});
    Require(Near(before, Position(actor), 1.0000000001) &&
                w.nav.Mesh().Locate(Position(actor), original.nodes).has_value(),
            "bounded actual displacement stays on real admitted surface corridor");
    if (actor.position.z > 1 + 1e-10)
      Require(actor.position.x >= 1 - 1e-10,
              "actual movement never cuts through missing L-shaped geometry");
    corner |= Near(Position(actor), {1, 0, 1}, 1e-8);
    Require(frame.status != NavMeshFollowStatus::NeedsPath &&
                frame.status != NavMeshFollowStatus::Blocked,
            "seam/corner ambiguity must not strand the actual character");
    if (frame.status == NavMeshFollowStatus::Arrived) {
      arrived = true;
      break;
    }
  }
  Require(arrived && corner && Near(Position(actor), goal, .02) &&
              actor.velocity == runtime::SimulationVector{},
          "owning corridor follows exact corner and terminates without overshoot or drift");
}
void ActualCollisionAndReadiness() {
  World w(Strip());
  const Vec3 start{.2, 0, .5}, goal{3.8, 0, .5};
  const auto path = w.Query(start, goal);
  NavMeshCharacterFollower follower(w.nav);
  Require(follower.Adopt(path, start, goal), "strip path");
  auto actor = Actor(start);
  actor.velocity = {40, -20, 30};
  const auto waiting = Step(w, follower, actor, {4, .02}, false);
  Require(waiting.status == NavMeshFollowStatus::WaitingForCollision && !waiting.movement &&
              Position(actor) == start && actor.velocity == runtime::SimulationVector{} &&
              actor.ground == runtime::CharacterGroundState::StreamingPending && w.nav.IsReady(1),
          "actual collision readiness holds despite ready navigation and removes momentum/gravity");
  Require(w.physics.AddBody({10, {.8, 0, -5}, {1, 3, 5}}),
          "real collision wall absent from nav geometry");
  for (unsigned i = 0; i < 8; ++i) {
    const auto frame = Step(w, follower, actor, {4, .02});
    Require(frame.status == NavMeshFollowStatus::Blocked && frame.movement &&
                frame.movement->requested_motion.x > 0 && frame.movement->actual_motion.x == 0 &&
                Position(actor) == start,
            "wall resolution never advances planned-distance progress");
  }
  Require(w.physics.RemoveBody(10), "release actual collision obstruction");
  bool arrived = false;
  for (unsigned i = 0; i < 80; ++i) {
    const auto frame = Step(w, follower, actor, {4, .02});
    if (frame.status == NavMeshFollowStatus::Arrived) {
      arrived = true;
      break;
    }
  }
  Require(arrived && Near(Position(actor), goal, .02),
          "cleared actual wall resumes from actual actor position");
  const auto position = Position(actor);
  Require(Step(w, follower, actor).status == NavMeshFollowStatus::Arrived &&
              Position(actor) == position,
          "arrived owner never creates release drift");
}
void EpochRetirementAndTeleport() {
  World w(Strip());
  const Vec3 start{2.2, 0, .2}, goal{3.8, 0, .8};
  auto path = w.Query(start, goal);
  NavMeshCharacterFollower follower(w.nav);
  auto actor = Actor(start);
  Require(follower.Adopt(path, start, goal), "epoch path");
  const NavMeshBlocker far{1, {100, 0, 100}, {101, 1, 101}};
  Require(w.nav.SetBlockers(std::span(&far, 1)),
          "changed catalog advances generation without blocking this corridor");
  Require(Step(w, follower, actor).status == NavMeshFollowStatus::NeedsPath &&
              Position(actor) == start && !follower.Adopt(path, start, goal),
          "old generation cannot move even through currently free faces");
  path = w.Query(start, goal);
  Require(follower.Adopt(path, start, goal), "fresh actual query replacement");
  actor.position = {.2, 0, .5};
  Require(Step(w, follower, actor).status == NavMeshFollowStatus::NeedsPath &&
              actor.position.x == .2,
          "off-corridor teleport holds instead of inventing a shortcut");
  actor = Actor(start);
  Require(follower.Adopt(path, start, goal) && w.manager.RemoveSource(90) && w.manager.Update() &&
              w.nav.Synchronize(w.manager, w.jobs, w.tick++),
          "begin demand retirement");
  Require(w.nav.Mesh().Resident(3) && w.nav.Mesh().Resident(4),
          "last two surfaces remain physically resident");
  const auto current = w.nav.Mesh().World().FindPath(path.nodes.front(), path.nodes.back());
  Require(current && w.nav.Mesh().ResolveFunnel(*current, start, goal) &&
              !follower.Adopt(*current, start, goal) &&
              Step(w, follower, actor).status == NavMeshFollowStatus::NeedsPath &&
              Position(actor) == start,
          "fresh physically valid corridor cannot bypass immediate Runtime demand retirement");
}
void ValidationAndActions() {
  World w({Square(1, 0), Square(2, 3)});
  const NavMeshOffMeshLink link{1, 1, 2, {.8, 0, .3}, {3.2, 0, .7}, 7, true, 0};
  Require(w.nav.SetOffMeshLinks(std::span(&link, 1)), "real typed action connector");
  const Vec3 start{.2, 0, .2}, goal{.7, 0, .2};
  const auto path = w.Query(start, goal);
  const auto action = w.Query(start, {3.8, 0, .8});
  NavMeshCharacterFollower follower(w.nav);
  auto actor = Actor(start);
  Require(follower.Adopt(path, start, goal) && !follower.Adopt(action, start, {3.8, 0, .8}),
          "surface-only adoption refuses action path atomically");
  auto filtered = path;
  filtered.traversal_policy.emplace();
  Require(!follower.Adopt(filtered, start, goal),
          "policy-bearing route requires explicit higher gameplay action owner");
  const auto before = actor;
  const auto t = w.tick++;
  const auto nan = std::numeric_limits<double>::quiet_NaN();
  Require(!follower.Tick(actor, nan, w.physics, w.controller, t) &&
              !follower.Tick(actor, .3, w.physics, w.controller, t) &&
              !follower.Tick(actor, .2, w.physics, w.controller, t, {-1, .02}) &&
              !follower.Tick(actor, .2, w.physics, w.controller, t, {6, .02}) &&
              !follower.Tick(actor, .2, w.physics, w.controller, t, {1, 0}) &&
              !follower.LastTick() && actor.position == before.position &&
              actor.velocity == before.velocity,
          "invalid math/settings preserve actor, accepted clock and copied old corridor");
  actor.velocity = {2, 3, 4};
  const auto paused = follower.Tick(actor, .2, w.physics, w.controller, t, {0, .02});
  Require(paused && paused->status == NavMeshFollowStatus::Paused && Position(actor) == start &&
              actor.velocity == runtime::SimulationVector{},
          "accepted zero-speed hold clears previous momentum");
  Require(!follower.Tick(actor, .2, w.physics, w.controller, t) &&
              !follower.Tick(actor, .2, w.physics, w.controller, t - 1),
          "repeat/backward ticks refuse");
  follower.Cancel();
  Require(follower.LastTick() == t &&
              Step(w, follower, actor).status == NavMeshFollowStatus::Idle &&
              Position(actor) == start,
          "cancel holds without resetting accepted clock");
  Require(follower.Adopt(path, start, goal), "readopt keeps original live world lifetime");
  const auto frame = Step(w, follower, actor);
  Require(frame.status == NavMeshFollowStatus::Arrived && Near(Position(actor), goal, .02),
          "invalid action/parameter replacement never destroys valid original walking corridor");
}
} // namespace
int main() {
  try {
    CornerAndOwnership();
    ActualCollisionAndReadiness();
    EpochRetirementAndTeleport();
    ValidationAndActions();
    std::cout << "NAVMESH_FOLLOWER core_files=1 corner=1 actual_collision=1 readiness=1 epochs=1 "
                 "retirement=1 owning=1 atomic=1\n";
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
