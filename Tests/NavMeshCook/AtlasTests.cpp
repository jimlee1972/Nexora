#include "Nexora/NavMeshCook/Cook.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <fstream>
#include <future>
#include <iostream>
#include <map>
#include <numeric>
#include <random>
#include <stdexcept>
#include <tuple>

using namespace nexora;
using namespace nexora::ai;
using namespace nexora::navmesh_cook;
namespace {
void Require(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}
struct Source final {
  std::vector<Vec3> vertices;
  std::vector<std::array<std::uint32_t, 3>> triangles{{0, 1, 2}, {0, 2, 3}};
  CookProfile profile;
};
Source Flat(double depth = 16) {
  return {{{0, 0, 0}, {0, 0, depth}, {16, 0, depth}, {16, 0, 0}}, {{0, 1, 2}, {0, 2, 3}}, {}};
}
Source Ramp() {
  auto source = Flat();
  source.profile.minimum = {-4, -.25, -2};
  source.profile.maximum = {20, 5.75, 14};
  source.profile.cell_height = .025F;
  source.vertices = {{-3, 0, -1}, {-3, 0, 13}, {19, 2.75, 13}, {19, 2.75, -1}};
  return source;
}
std::vector<NavMeshTileKey> Keys(unsigned count) {
  std::vector<NavMeshTileKey> keys;
  for (unsigned i = 0; i < count; ++i)
    keys.push_back(
        {101 + (count - i) * 3, 7 + i}); // Row-major order deliberately differs from IDs.
  return keys;
}
CookAtlasResult Bake(const Source &s, unsigned columns, unsigned rows) {
  auto result = CookAtlas(Keys(columns * rows), columns, rows, s.vertices, s.triangles, s.profile);
  if (result.error != CookError::None)
    throw std::runtime_error("atlas cook failed: " + std::to_string(int(result.error)));
  return result;
}
using Bits = std::array<std::uint64_t, 3>;
Bits Vertex(Vec3 p) {
  return {std::bit_cast<std::uint64_t>(p.x), std::bit_cast<std::uint64_t>(p.y),
          std::bit_cast<std::uint64_t>(p.z)};
}
struct Edge final {
  Bits a, b;
  bool operator<(const Edge &other) const { return std::tie(a, b) < std::tie(other.a, other.b); }
};
struct Incident final {
  NavMeshTileId tile;
  bool forward;
  double length;
};
using Edges = std::map<Edge, std::vector<Incident>>;
Edges Boundary(std::span<const NavMeshTile> tiles) {
  Edges edges;
  for (const auto &tile : tiles)
    for (const auto triangle : tile.triangles)
      for (unsigned i = 0; i < 3; ++i) {
        const auto a = tile.vertices[triangle[i]], b = tile.vertices[triangle[(i + 1) % 3]];
        const auto first = Vertex(a), last = Vertex(b);
        const bool forward = first < last;
        edges[{forward ? first : last, forward ? last : first}].push_back(
            {tile.key.id, forward, std::hypot(a.x - b.x, a.y - b.y, a.z - b.z)});
      }
  return edges;
}
double Area(std::span<const NavMeshTile> tiles) {
  double sum = 0;
  for (const auto &tile : tiles)
    for (const auto t : tile.triangles) {
      const auto a = tile.vertices[t[0]], b = tile.vertices[t[1]], c = tile.vertices[t[2]];
      const auto twice = (b.x - a.x) * (c.z - a.z) - (b.z - a.z) * (c.x - a.x);
      Require(twice > 1e-8, "every emitted face retains unchanged NXNM area threshold");
      sum += twice * .5;
    }
  return sum;
}
double Perimeter(const Edges &edges) {
  double sum = 0;
  for (const auto &[edge, incident] : edges) {
    (void)edge;
    Require(incident.size() <= 2, "atlas has no nonmanifold edges");
    if (incident.size() == 1)
      sum += incident[0].length;
    else
      Require(incident[0].forward != incident[1].forward,
              "exact shared edge has opposite orientation");
  }
  return sum;
}
void GeometryProof(const Source &source, const CookAtlasResult &atlas, bool fractional) {
  const auto whole = Cook(Keys(1)[0], source.vertices, source.triangles, source.profile);
  Require(whole.error == CookError::None && whole.tile, "independent original native cook");
  const std::array original{*whole.tile};
  Require(std::abs(Area(atlas.tiles) - Area(original)) < 1e-9,
          "independent world-space area agrees with original bake");
  const auto edges = Boundary(atlas.tiles);
  Require(std::abs(Perimeter(edges) - Perimeter(Boundary(original))) < 1e-8,
          "partition adds no unmatched interior edge, crack or T-junction perimeter");
  unsigned seams = 0, fractional_points = 0;
  for (const auto &[edge, incident] : edges) {
    if (incident.size() != 2 || incident[0].tile == incident[1].tile)
      continue;
    ++seams;
    for (const auto point : {edge.a, edge.b}) {
      const auto z = std::bit_cast<double>(point[2]);
      const auto voxel = (z - double(float(source.profile.minimum.z))) / source.profile.cell_size;
      if (std::abs(voxel - std::round(voxel)) > 1e-6)
        ++fractional_points;
    }
  }
  Require(seams > 0 && (!fractional || fractional_points > 0),
          "bit-identical shared 3D edges include actual fractional lattice intersections");
}
bool Route(const StreamedNavMesh &mesh, Vec3 start, Vec3 goal) {
  const auto a = mesh.Locate(start), b = mesh.Locate(goal);
  if (!a || !b)
    return false;
  const auto path = mesh.World().FindPath(*a, *b);
  return path && mesh.ResolveFunnel(*path, start, goal).has_value();
}
void OrdersAndCorners() {
  const auto source = Flat();
  const auto atlas = Bake(source, 2, 2);
  Require(atlas.tiles.size() == 4 && atlas.empty_cells.empty(), "four full atlas cells");
  GeometryProof(source, atlas, false);
  std::array<unsigned, 4> order{0, 1, 2, 3};
  do {
    StreamedNavMesh mesh;
    for (const auto i : order)
      Require(mesh.Publish(atlas.tiles[i]), "every load permutation admits exact seam topology");
    Require(Route(mesh, {2, 0, 3}, {14, 0, 12}) && Route(mesh, {14, 0, 12}, {2, 0, 3}) &&
                Route(mesh, {2, 0, 2}, {14, 0, 14}),
            "all load orders retain forward/reverse and four-cell-corner routes");
  } while (std::next_permutation(order.begin(), order.end()));
  const auto repeated = Bake(source, 2, 2);
  for (std::size_t i = 0; i < atlas.tiles.size(); ++i)
    Require(EncodeNavMeshTile(atlas.tiles[i]) == EncodeNavMeshTile(repeated.tiles[i]),
            "repeat native cook and partition has identical canonical bytes and IDs");
  const auto one = Bake(source, 1, 1);
  const auto direct = Cook(Keys(1)[0], source.vertices, source.triangles, source.profile);
  Require(direct.tile && one.tiles.size() == 1 &&
              EncodeNavMeshTile(one.tiles[0]) == EncodeNavMeshTile(*direct.tile),
          "one-cell atlas preserves exact legacy Cook bytes");
}
void FractionsEmptyAndBounds() {
  const auto source = Ramp();
  const auto atlas = Bake(source, 3, 2);
  Require(atlas.tiles.size() == 6, "asymmetric ramp occupies all cells");
  GeometryProof(source, atlas, true);
  StreamedNavMesh mesh;
  for (auto it = atlas.tiles.rbegin(); it != atlas.tiles.rend(); ++it)
    Require(mesh.Publish(*it), "fractional 3D ramp admits reverse publication order");
  Require(Route(mesh, {-1, .25, 1}, {17, 2.5, 11}) && Route(mesh, {17, 2.5, 11}, {-1, .25, 1}),
          "fractional seams retain actual sloped surface routes both directions");
  const auto partial = Bake(Flat(7), 2, 2);
  const auto keys = Keys(4);
  Require(partial.tiles.size() == 2 &&
              partial.empty_cells == std::vector<NavMeshTileKey>{keys[2], keys[3]},
          "empty cells are identified explicitly, never fake NXNM geometry");
  const auto full = Bake(Flat(), 8, 4);
  Require(full.tiles.size() == MaximumAtlasTiles, "32-cell quota is inclusive");
  GeometryProof(Flat(), full, false);
  StreamedNavMesh all;
  for (const auto &tile : full.tiles)
    Require(all.Publish(tile), "all32 cells fit existing resident quota");
  Require(Route(all, {1, 0, 1}, {15, 0, 15}), "actual route crosses the maximum atlas");
  auto layered = Flat();
  layered.vertices.insert(layered.vertices.end(), {{0, 3, 0}, {0, 3, 16}, {16, 3, 16}, {16, 3, 0}});
  layered.triangles.insert(layered.triangles.end(), {{4, 5, 6}, {4, 6, 7}});
  const auto layers = Bake(layered, 2, 2);
  GeometryProof(layered, layers, false);
  StreamedNavMesh stacked;
  for (const auto &tile : layers.tiles)
    Require(stacked.Publish(tile), "exact XYZ keys retain distinct stacked surfaces");
  Require(Route(stacked, {2, 0, 3}, {14, 0, 12}) && Route(stacked, {2, 3, 3}, {14, 3, 12}) &&
              !Route(stacked, {2, 0, 3}, {14, 3, 12}),
          "layer seams connect within each height without inventing a vertical path");
  const auto rejected = [&](const std::vector<NavMeshTileKey> &catalog, unsigned columns,
                            unsigned rows, const Source &input, CookError error) {
    const auto r =
        CookAtlas(catalog, columns, rows, input.vertices, input.triangles, input.profile);
    Require(r.error == error && r.tiles.empty() && r.empty_cells.empty(),
            "failed atlas has no partial batch");
  };
  rejected({}, 0, 1, source, CookError::InvalidInput);
  rejected(Keys(64), 8, 8, source, CookError::InvalidInput);
  rejected(Keys(4), 1, 2, source, CookError::InvalidInput);
  auto invalid = Keys(4);
  invalid[1].id = invalid[0].id;
  rejected(invalid, 2, 2, source, CookError::InvalidInput);
  invalid = Keys(4);
  invalid[0].revision = 0;
  rejected(invalid, 2, 2, source, CookError::InvalidInput);
  rejected(Keys(3), 3, 1, Flat(), CookError::InvalidProfile); // 64 X voxels do not divide by3.
  auto bad = Flat();
  bad.profile.cell_size = 0;
  rejected(Keys(4), 2, 2, bad, CookError::InvalidProfile);
  bad = Flat();
  bad.triangles[0][0] = 999;
  rejected(Keys(4), 2, 2, bad, CookError::InvalidInput);
  bad = Flat();
  bad.profile.agent_radius = 5;
  bad.vertices = {{0, 0, 0}, {0, 0, 4}, {16, 0, 4}, {16, 0, 0}};
  rejected(Keys(4), 2, 2, bad, CookError::EmptySurface);
  Require(EncodeNavMeshTile(atlas.tiles[0]) == EncodeNavMeshTile(Bake(source, 3, 2).tiles[0]),
          "rejections cannot mutate older owning output");
}
struct Files final {
  std::filesystem::path root;
  Files() {
    std::random_device random;
    for (unsigned i = 0; i < 16; ++i) {
      root = std::filesystem::temp_directory_path() / ("nexora-atlas-" + std::to_string(random()));
      std::error_code error;
      if (std::filesystem::create_directory(root, error))
        return;
    }
    throw std::runtime_error("temporary atlas directory unavailable");
  }
  ~Files() {
    std::error_code error;
    std::filesystem::remove_all(root, error);
  }
};
void JobsFilesAndEpochs() {
  auto source = Ramp();
  auto keys = Keys(6);
  core::JobSystem jobs(2);
  jobs.Start();
  std::promise<CookAtlasResult> publication;
  auto future = publication.get_future();
  core::JobDescriptor descriptor;
  descriptor.function = [source, keys, &publication, &jobs](const auto &) {
    Require(jobs.IsWorkerThread(), "actual atlas cook Core worker");
    publication.set_value(CookAtlas(keys, 3, 2, source.vertices, source.triangles, source.profile));
  };
  const auto handle = jobs.Submit(std::move(descriptor));
  source = {};
  keys.clear();
  jobs.Wait(handle);
  auto atlas = future.get();
  Require(atlas.error == CookError::None && atlas.tiles.size() == 6,
          "owning worker atlas survives host release");
  Files files;
  for (const auto &tile : atlas.tiles) {
    const auto bytes = EncodeNavMeshTile(tile);
    const auto path = files.root / (std::to_string(tile.key.id) + "_" +
                                    std::to_string(tile.key.revision) + ".nxnav");
    std::ofstream output(path, std::ios::binary);
    output.write(reinterpret_cast<const char *>(bytes.data()),
                 static_cast<std::streamsize>(bytes.size()));
    Require(bool(output), "actual atlas tile file");
  }
  NavMeshStreamer streamer(CreateDirectoryNavMeshSource(files.root));
  for (auto it = atlas.tiles.rbegin(); it != atlas.tiles.rend(); ++it)
    Require(streamer.Request(it->key) != 0, "request actual atlas tile");
  for (std::uint64_t tick = 1; tick <= 3; ++tick)
    Require(streamer.Dispatch(jobs, tick) == 2, "existing two-load dispatch budget");
  jobs.Stop();
  for (unsigned i = 0; i < 3; ++i)
    Require(streamer.Collect() == 2, "existing two-publication collection budget");
  const auto loads = streamer.DrainResults();
  Require(
      loads.size() == 6 &&
          std::ranges::all_of(loads, [](auto r) { return r.status == NavMeshLoadStatus::Loaded; }),
      "all streamed atlas files admitted");
  const Vec3 start{-1, .25, 1}, goal{17, 2.5, 11};
  const auto a = streamer.Mesh().Locate(start), b = streamer.Mesh().Locate(goal);
  Require(a && b, "streamed sloped atlas endpoints");
  NavigationQueryScheduler scheduler(1);
  Require(scheduler.Submit(7, *a, *b, 0, 1, streamer.Mesh().World().Generation()),
          "actual atlas query request");
  jobs.Start();
  Require(scheduler.Dispatch(jobs, streamer.Mesh().World(), 1) == 1, "actual atlas query worker");
  jobs.Stop();
  Require(scheduler.Collect(streamer.Mesh().World().Generation()) == 1, "collect atlas route");
  const auto routes = scheduler.DrainResults();
  Require(routes.size() == 1 && routes[0].path &&
              streamer.Mesh().ResolveFunnel(*routes[0].path, start, goal),
          "actual Recast/Core/file/streamer/scheduler/funnel atlas route");
  const auto removed = atlas.tiles.front();
  Require(streamer.Unload(removed.key.id) &&
              !streamer.Mesh().ResolveFunnel(*routes[0].path, start, goal),
          "unload invalidates old cross-tile route generation");
  Require(streamer.Request(removed.key), "reload exact same atlas bytes");
  jobs.Start();
  Require(streamer.Dispatch(jobs, 4) == 1, "actual tile reload worker");
  jobs.Stop();
  Require(streamer.Collect() == 1 && Route(streamer.Mesh(), start, goal),
          "reloaded atlas restores seam connectivity");
}
} // namespace
int main() {
  try {
    OrdersAndCorners();
    FractionsEmptyAndBounds();
    JobsFilesAndEpochs();
    std::cout
        << "RECAST_ATLAS exact_seams=1 fractions=1 layers=1 area_boundary=1 order=1 quota32=1 "
           "core_stream=1 epochs=1\n";
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
