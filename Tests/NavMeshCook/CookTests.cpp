#include "Nexora/NavMeshCook/Cook.h"
#include <algorithm>
#include <fstream>
#include <future>
#include <iostream>
#include <limits>
#include <random>
#include <source_location>
#include <stdexcept>

using namespace nexora;
using namespace nexora::ai;
using namespace nexora::navmesh_cook;
namespace {
void Require(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}
struct Geometry final {
  std::vector<Vec3> vertices;
  std::vector<std::array<std::uint32_t, 3>> triangles;
  void Quad(Vec3 a, Vec3 b, Vec3 c, Vec3 d, bool reverse = false) {
    const auto offset = static_cast<std::uint32_t>(vertices.size());
    vertices.insert(vertices.end(), {a, b, c, d});
    triangles.push_back({offset, offset + 1, offset + 2});
    triangles.push_back({offset, offset + 2, offset + 3});
    if (reverse)
      for (std::size_t i = triangles.size() - 2; i < triangles.size(); ++i)
        std::swap(triangles[i][1], triangles[i][2]);
  }
};
Geometry Floor() {
  Geometry g;
  g.Quad({0, 0, 0}, {0, 0, 8}, {12, 0, 8}, {12, 0, 0}); // +Y source normal.
  return g;
}
NavMeshTile Success(const Geometry &g, const CookProfile &p = {},
                    const std::source_location location = std::source_location::current()) {
  auto result = Cook({1, 1}, g.vertices, g.triangles, p);
  if (result.error != CookError::None || !result.tile)
    throw std::runtime_error("native Recast cook failed at test line " +
                             std::to_string(location.line()) + ": " +
                             std::to_string(int(result.error)));
  return std::move(*result.tile);
}
bool Route(const NavMeshTile &tile, Vec3 start, Vec3 goal) {
  StreamedNavMesh mesh;
  Require(mesh.Publish(tile), "strict NXNM topology admits cooked surface");
  const auto from = mesh.Locate(start), to = mesh.Locate(goal);
  if (!from || !to)
    return false;
  const auto path = mesh.World().FindPath(*from, *to);
  return path && mesh.ResolveFunnel(*path, start, goal).has_value();
}
void ActualProfiles() {
  const auto floor = Floor();
  CookProfile zero;
  zero.agent_radius = 0;
  const auto small = Success(floor, zero);
  Require(Route(small, {2, 0, 2}, {10, 0, 6}), "actual rasterized surface path");
  StreamedNavMesh narrow;
  Require(narrow.Publish(small) && narrow.Locate({.5, 0, 4}), "zero-radius edge is admitted");
  auto wide = zero;
  wide.agent_radius = 1;
  StreamedNavMesh eroded;
  Require(eroded.Publish(Success(floor, wide)) && !eroded.Locate({.5, 0, 4}) &&
              eroded.Locate({6, 0, 4}),
          "actual radius erosion removes edge while retaining interior");
  wide.agent_radius = 5;
  const auto empty = Cook({1, 1}, floor.vertices, floor.triangles, wide);
  Require(empty.error == CookError::EmptySurface && !empty.tile,
          "oversized agent erodes all floor");
  auto room = floor;
  room.Quad({0, 1, 0}, {0, 1, 8}, {12, 1, 8}, {12, 1, 0}, true);
  const auto tall = Cook({1, 1}, room.vertices, room.triangles, zero);
  Require(tall.error == CookError::EmptySurface && !tall.tile,
          "actual low ceiling removes insufficient-height spans");
  auto short_profile = zero;
  short_profile.agent_height = .5F;
  Require(Route(Success(room, short_profile), {2, 0, 2}, {10, 0, 6}),
          "short agent fits actual same low-ceiling geometry");
  Geometry ramp;
  ramp.Quad({0, 0, 0}, {0, 0, 8}, {12, 6, 8}, {12, 6, 0});
  auto slope = zero;
  slope.maximum.y = 8;
  slope.maximum_slope = 20;
  const auto steep = Cook({1, 1}, ramp.vertices, ramp.triangles, slope);
  Require(steep.error == CookError::EmptySurface && !steep.tile,
          "native walkable normal cutoff removes steep source");
  slope.maximum_slope = 40;
  // Contour height quantization can steepen thin triangles beyond the unchanged NXNM limit.
  // Coarse SDK output must either pass the existing strict gate or refuse as incompatible.
  const auto coarse = Cook({1, 1}, ramp.vertices, ramp.triangles, slope);
  Require((coarse.error == CookError::None && coarse.tile &&
           Route(*coarse.tile, {3, 1.5, 4}, {9, 4.5, 4})) ||
              (coarse.error == CookError::IncompatibleSurface && !coarse.tile),
          "coarse voxel ramp never bypasses strict surface admission");
  slope.cell_height = .05F;
  slope.cell_size = .125F; // Resolve adjacent ramp heights within the unchanged .2 climb profile.
  Require(Route(Success(ramp, slope), {3, 1.5, 4}, {9, 4.5, 4}),
          "adequate voxel resolution retains actual ramp route under strict surface/climb limits");
  Geometry step;
  step.Quad({0, 0, 0}, {0, 0, 8}, {6, 0, 8}, {6, 0, 0});
  step.Quad({6, .1, 0}, {6, .1, 8}, {12, .1, 8}, {12, .1, 0});
  auto climb = zero;
  climb.cell_height = .05F;
  climb.maximum_climb = 0;
  Require(!Route(Success(step, climb), {3, 0, 4}, {9, .1, 4}), "zero climb separates step regions");
  climb.maximum_climb = .2F;
  Require(Route(Success(step, climb), {3, 0, 4}, {9, .1, 4}),
          "native climb profile admits the low step without an opaque teleport edge");
}
void BoundsAndOwnership() {
  auto g = Floor();
  const auto original = Success(g);
  const auto bytes = EncodeNavMeshTile(original);
  Require(!bytes.empty() && bytes == EncodeNavMeshTile(Success(g)),
          "same SDK/config/input produces deterministic canonical NXNM bytes");
  const auto decoded = DecodeNavMeshTile(bytes);
  Require(decoded && decoded->vertices == original.vertices &&
              decoded->triangles == original.triangles,
          "actual cooked output round trips strict format");
  auto bad = g;
  bad.vertices[0].x = std::numeric_limits<double>::quiet_NaN();
  Require(Cook({1, 1}, bad.vertices, bad.triangles).error == CookError::InvalidInput,
          "finite vertices");
  bad = g;
  bad.triangles[0][1] = 999;
  Require(Cook({1, 1}, bad.vertices, bad.triangles).error == CookError::InvalidInput,
          "bounded indices");
  bad = g;
  bad.triangles[0][1] = 0;
  Require(Cook({1, 1}, bad.vertices, bad.triangles).error == CookError::InvalidInput,
          "collapsed native triangles refused");
  Require(Cook({0, 1}, g.vertices, g.triangles).error == CookError::InvalidInput &&
              Cook({1, 0}, g.vertices, g.triangles).error == CookError::InvalidInput &&
              Cook({1U << 22U, 1}, g.vertices, g.triangles).error == CookError::InvalidInput &&
              Cook({1, 1}, {}, g.triangles).error == CookError::InvalidInput,
          "wire key and input quotas");
  bad = g;
  bad.vertices.resize(MaximumInputVertices + 1);
  Require(Cook({1, 1}, bad.vertices, bad.triangles).error == CookError::InvalidInput,
          "input vertex cap");
  bad = g;
  bad.triangles.resize(MaximumInputTriangles + 1);
  Require(Cook({1, 1}, bad.vertices, bad.triangles).error == CookError::InvalidInput,
          "input triangle cap");
  std::vector<CookProfile> invalid(9);
  invalid[0].cell_size = 0;
  invalid[1].cell_height = std::numeric_limits<float>::infinity();
  invalid[2].maximum.x = 1000;
  invalid[3].maximum.y = 1000;
  invalid[4].agent_height = .1F; // Fewer than three height cells.
  invalid[5].agent_radius = -1;
  invalid[6].maximum_climb = 2;
  invalid[7].maximum_slope = 46;
  invalid[8].minimum.z = invalid[8].maximum.z;
  for (const auto &p : invalid) {
    const auto result = Cook({1, 1}, g.vertices, g.triangles, p);
    Require(result.error == CookError::InvalidProfile && !result.tile,
            "invalid profile has no partial output");
  }
  CookProfile outside;
  outside.maximum.x = 8;
  Require(Cook({1, 1}, g.vertices, g.triangles, outside).error == CookError::InvalidInput,
          "geometry must belong to explicit cook domain");
  Geometry islands;
  for (unsigned x = 0; x < 17; ++x)
    for (unsigned z = 0; z < 17; ++z) {
      const double a = x * 1.5, b = z * 1.5;
      islands.Quad({a, 0, b}, {a, 0, b + 1}, {a + 1, 0, b + 1}, {a + 1, 0, b});
    }
  CookProfile many;
  many.agent_radius = 0;
  many.maximum.x = many.maximum.z = 32;
  const auto over = Cook({1, 1}, islands.vertices, islands.triangles, many);
  Require(over.error == CookError::Capacity && !over.tile,
          "overfull native output is never truncated");
  g.vertices.clear();
  g.triangles.clear();
  Require(EncodeNavMeshTile(original) == bytes,
          "output owns geometry after caller storage release");
}
struct Files final {
  std::filesystem::path root;
  Files() {
    std::random_device random;
    for (unsigned i = 0; i < 16; ++i) {
      root = std::filesystem::temp_directory_path() / ("nexora-recast-" + std::to_string(random()));
      std::error_code error;
      if (std::filesystem::create_directory(root, error))
        return;
    }
    throw std::runtime_error("temporary cook directory unavailable");
  }
  ~Files() {
    std::error_code error;
    std::filesystem::remove_all(root, error);
  }
};
void ActualJobsAndStream() {
  auto source = Floor();
  const auto expected = EncodeNavMeshTile(Success(source));
  core::JobSystem jobs(2);
  jobs.Start();
  std::promise<CookResult> publication;
  auto future = publication.get_future();
  core::JobDescriptor descriptor;
  descriptor.function = [vertices = source.vertices, triangles = source.triangles, &jobs,
                         &publication](const auto &) {
    Require(jobs.IsWorkerThread(), "cook executes on actual Core worker");
    publication.set_value(Cook({1, 1}, vertices, triangles));
  };
  const auto handle = jobs.Submit(std::move(descriptor));
  source = {}; // Worker owns all input, never a live cooker or source owner.
  jobs.Wait(handle);
  auto result = future.get();
  Require(result.error == CookError::None && result.tile &&
              EncodeNavMeshTile(*result.tile) == expected,
          "owning native Core cook matches synchronous canonical bytes");
  Files files;
  {
    std::ofstream output(files.root / "1_1.nxnav", std::ios::binary);
    output.write(reinterpret_cast<const char *>(expected.data()),
                 static_cast<std::streamsize>(expected.size()));
    Require(bool(output), "publish actual cooked file fixture");
  }
  NavMeshStreamer streamer(CreateDirectoryNavMeshSource(files.root));
  Require(streamer.Request({1, 1}) && streamer.Dispatch(jobs, 1) == 1,
          "actual cooked tile source job");
  jobs.Stop();
  Require(streamer.Collect() == 1 && streamer.Mesh().ResidentCount() == 1,
          "caller publishes cooked tile");
  const auto loads = streamer.DrainResults();
  Require(loads.size() == 1 && loads[0].status == NavMeshLoadStatus::Loaded, "cooked file loaded");
  const Vec3 start{2, 0, 2}, goal{10, 0, 6};
  const auto from = streamer.Mesh().Locate(start), to = streamer.Mesh().Locate(goal);
  Require(from && to, "actual cooked query endpoints");
  NavigationQueryScheduler scheduler(1);
  Require(scheduler.Submit(77, *from, *to, 0, 1, streamer.Mesh().World().Generation()) != 0,
          "budgeted cooked route request");
  jobs.Start();
  Require(scheduler.Dispatch(jobs, streamer.Mesh().World(), 1) == 1,
          "actual cooked query Core job");
  jobs.Stop();
  Require(scheduler.Collect(streamer.Mesh().World().Generation()) == 1,
          "collect actual cooked query");
  const auto routes = scheduler.DrainResults();
  Require(routes.size() == 1 && routes[0].status == NavigationResultStatus::Completed &&
              routes[0].path && streamer.Mesh().ResolveFunnel(*routes[0].path, start, goal),
          "same native cook survives wire/file/worker/publication/query/surface funnel");
}
} // namespace
int main() {
  try {
    ActualProfiles();
    BoundsAndOwnership();
    ActualJobsAndStream();
    std::cout
        << "RECAST_COOK raster=1 radius=1 height=1 climb=1 nxnm=1 core_jobs=1 streamed_query=1\n";
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
