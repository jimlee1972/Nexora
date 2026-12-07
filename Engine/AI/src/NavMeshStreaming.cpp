#include "Nexora/AI/NavMeshStreaming.h"
#include "NavMeshBlockers.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <fstream>
#include <limits>
#include <set>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace nexora::ai {
namespace {
constexpr std::uint32_t kMaximumTileId = (1U << 22U) - 1;
constexpr std::size_t kHeader = 28;
bool ValidKey(NavMeshTileKey key) {
  return key.id > 0 && key.id <= kMaximumTileId && key.revision > 0;
}
bool Finite(Vec3 v) {
  return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z) &&
         std::abs(v.x) <= 1000000 && std::abs(v.y) <= 1000000 && std::abs(v.z) <= 1000000;
}
double Area(Vec3 a, Vec3 b, Vec3 c) {
  return (b.x - a.x) * (c.z - a.z) - (b.z - a.z) * (c.x - a.x);
}
Vec3 Centre(Vec3 a, Vec3 b, Vec3 c) {
  return {(a.x + b.x + c.x) / 3, (a.y + b.y + c.y) / 3, (a.z + b.z + c.z) / 3};
}
bool Less(Vec3 a, Vec3 b) { return std::tie(a.x, a.y, a.z) < std::tie(b.x, b.y, b.z); }
struct Edge final {
  Vec3 a, b;
  bool operator<(const Edge &other) const {
    return Less(a, other.a) || (a == other.a && Less(b, other.b));
  }
};
Edge Ordered(Vec3 a, Vec3 b) { return Less(a, b) ? Edge{a, b} : Edge{b, a}; }
NavNodeId Node(NavMeshTileId tile, std::size_t triangle) {
  return (tile << 10U) | static_cast<std::uint32_t>(triangle + 1);
}
std::optional<Vec3> ProjectTriangle(const NavMeshTile &tile, std::size_t slot, Vec3 point) {
  if (!Finite(point))
    return {};
  if (slot == 0 || slot > tile.triangles.size())
    return {};
  const auto &indices = tile.triangles[slot - 1];
  const auto a = tile.vertices[indices[0]], b = tile.vertices[indices[1]],
             c = tile.vertices[indices[2]];
  const auto area = Area(a, b, c);
  auto wa = Area(point, b, c) / area, wb = Area(point, c, a) / area;
  auto wc = 1 - wa - wb;
  if (wa < -1e-12 || wb < -1e-12 || wc < -1e-12)
    return {};
  wa = (std::max)(0.0, wa);
  wb = (std::max)(0.0, wb);
  wc = (std::max)(0.0, wc);
  const auto sum = wa + wb + wc;
  const Vec3 projected{(wa * a.x + wb * b.x + wc * c.x) / sum,
                       (wa * a.y + wb * b.y + wc * c.y) / sum,
                       (wa * a.z + wb * b.z + wc * c.z) / sum};
  return std::abs(projected.y - point.y) <= 0.5 ? std::optional<Vec3>{projected} : std::nullopt;
}
bool ValidTile(const NavMeshTile &tile) {
  if (!ValidKey(tile.key) || tile.vertices.empty() ||
      tile.vertices.size() > MaximumNavTileVertices || tile.triangles.empty() ||
      tile.triangles.size() > MaximumNavTileTriangles ||
      !std::ranges::all_of(tile.vertices, Finite))
    return false;
  std::set<std::array<std::uint16_t, 3>> seen;
  for (auto indices : tile.triangles) {
    if (std::ranges::any_of(indices, [&](auto i) { return i >= tile.vertices.size(); }))
      return false;
    const auto a = tile.vertices[indices[0]], b = tile.vertices[indices[1]],
               c = tile.vertices[indices[2]];
    const auto area = Area(a, b, c);
    if (area <= 1e-8)
      return false;
    const double dx = ((b.y - a.y) * (c.z - a.z) - (c.y - a.y) * (b.z - a.z)) / area;
    const double dz = ((b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y)) / area;
    if (dx * dx + dz * dz > 1.0 + 1e-12)
      return false; // Explicit 45-degree walkable-surface profile.
    std::ranges::sort(indices);
    if (!seen.insert(indices).second)
      return false;
  }
  return true;
}
void Append(std::vector<std::byte> &bytes, std::uint64_t value, unsigned count) {
  for (unsigned i = 0; i < count; ++i)
    bytes.push_back(static_cast<std::byte>((value >> (8U * i)) & 255U));
}
std::uint64_t Read(std::span<const std::byte> bytes, std::size_t offset, unsigned count) {
  std::uint64_t result = 0;
  for (unsigned i = 0; i < count; ++i)
    result |= std::to_integer<std::uint64_t>(bytes[offset + i]) << (8U * i);
  return result;
}
class DirectorySource final : public INavMeshTileSource {
public:
  explicit DirectorySource(std::filesystem::path root) : root_(std::move(root)) {}
  std::vector<std::byte> Read(NavMeshTileKey key,
                              const core::CancellationToken &token) const override {
    if (!ValidKey(key) || token.IsCancellationRequested())
      return {};
    const auto file =
        root_ / (std::to_string(key.id) + "_" + std::to_string(key.revision) + ".nxnav");
    std::error_code error;
    if (!std::filesystem::is_regular_file(std::filesystem::symlink_status(file, error)) || error)
      return {};
    std::ifstream input(file, std::ios::binary | std::ios::ate);
    if (!input)
      return {};
    const auto size = input.tellg();
    if (size < static_cast<std::streamoff>(kHeader) ||
        size > static_cast<std::streamoff>(MaximumNavTileBytes))
      return {};
    std::vector<std::byte> bytes(static_cast<std::size_t>(size));
    input.seekg(0);
    for (std::size_t offset = 0; offset < bytes.size();) {
      if (token.IsCancellationRequested())
        return {};
      const auto count = (std::min)(std::size_t{4096}, bytes.size() - offset);
      if (!input.read(reinterpret_cast<char *>(bytes.data() + offset),
                      static_cast<std::streamsize>(count)))
        return {};
      offset += count;
    }
    char extra{};
    if (input.get(extra) || !input.eof() || token.IsCancellationRequested())
      return {};
    return bytes;
  }

private:
  const std::filesystem::path root_;
};
} // namespace

std::vector<std::byte> EncodeNavMeshTile(const NavMeshTile &tile) {
  if (!ValidTile(tile))
    return {};
  static_assert(sizeof(double) == 8 && std::numeric_limits<double>::is_iec559);
  std::vector<std::byte> bytes{std::byte{'N'}, std::byte{'X'}, std::byte{'N'}, std::byte{'M'}};
  Append(bytes, 1, 2);
  Append(bytes, 0, 2);
  Append(bytes, tile.key.id, 4);
  Append(bytes, tile.key.revision, 8);
  Append(bytes, tile.vertices.size(), 4);
  Append(bytes, tile.triangles.size(), 4);
  for (const auto v : tile.vertices)
    for (const auto value : {v.x, v.y, v.z})
      Append(bytes, std::bit_cast<std::uint64_t>(value), 8);
  for (const auto indices : tile.triangles)
    for (const auto index : indices)
      Append(bytes, index, 2);
  return bytes;
}
std::optional<NavMeshTile> DecodeNavMeshTile(std::span<const std::byte> bytes) {
  if (bytes.size() < kHeader || bytes.size() > MaximumNavTileBytes || bytes[0] != std::byte{'N'} ||
      bytes[1] != std::byte{'X'} || bytes[2] != std::byte{'N'} || bytes[3] != std::byte{'M'} ||
      Read(bytes, 4, 2) != 1 || Read(bytes, 6, 2) != 0)
    return {};
  const auto vertices = Read(bytes, 20, 4), triangles = Read(bytes, 24, 4);
  NavMeshTile tile{{static_cast<NavMeshTileId>(Read(bytes, 8, 4)), Read(bytes, 12, 8)}, {}, {}};
  if (!ValidKey(tile.key) || vertices == 0 || vertices > MaximumNavTileVertices || triangles == 0 ||
      triangles > MaximumNavTileTriangles ||
      kHeader + vertices * 24 + triangles * 6 != bytes.size())
    return {};
  std::size_t offset = kHeader;
  tile.vertices.reserve(static_cast<std::size_t>(vertices));
  tile.triangles.reserve(static_cast<std::size_t>(triangles));
  for (std::uint64_t i = 0; i < vertices; ++i) {
    tile.vertices.push_back({std::bit_cast<double>(Read(bytes, offset, 8)),
                             std::bit_cast<double>(Read(bytes, offset + 8, 8)),
                             std::bit_cast<double>(Read(bytes, offset + 16, 8))});
    offset += 24;
  }
  for (std::uint64_t i = 0; i < triangles; ++i) {
    tile.triangles.push_back({static_cast<std::uint16_t>(Read(bytes, offset, 2)),
                              static_cast<std::uint16_t>(Read(bytes, offset + 2, 2)),
                              static_cast<std::uint16_t>(Read(bytes, offset + 4, 2))});
    offset += 6;
  }
  return ValidTile(tile) ? std::optional<NavMeshTile>{std::move(tile)} : std::nullopt;
}

bool StreamedNavMesh::Publish(NavMeshTile tile) {
  if (!ValidTile(tile))
    return false;
  const auto old = tiles_.find(tile.key.id);
  if ((old == tiles_.end() && tiles_.size() >= MaximumResidentNavTiles) ||
      (old != tiles_.end() && old->second.key.revision >= tile.key.revision))
    return false;
  auto replacement = tiles_;
  const auto id = tile.key.id;
  replacement.insert_or_assign(id, std::move(tile));
  return Replace(std::move(replacement), links_, blockers_);
}
bool StreamedNavMesh::Unload(NavMeshTileId tile) {
  if (!tiles_.contains(tile))
    return false;
  auto replacement = tiles_;
  replacement.erase(tile);
  return Replace(std::move(replacement), links_, blockers_);
}
bool StreamedNavMesh::ApplyTiles(std::span<const NavMeshTile> updates,
                                 std::span<const NavMeshTileId> removals) {
  if ((updates.empty() && removals.empty()) || updates.size() > MaximumResidentNavTiles ||
      removals.size() > MaximumResidentNavTiles)
    return false;
  for (std::size_t i = 0; i < removals.size(); ++i) {
    if (!tiles_.contains(removals[i]))
      return false;
    for (std::size_t j = 0; j < i; ++j)
      if (removals[j] == removals[i])
        return false;
  }
  auto count = tiles_.size() - removals.size();
  for (std::size_t i = 0; i < updates.size(); ++i) {
    const auto key = updates[i].key;
    const auto old = tiles_.find(key.id);
    if (!ValidKey(key) || (old != tiles_.end() && old->second.key.revision >= key.revision) ||
        std::ranges::find(removals, key.id) != removals.end())
      return false;
    for (std::size_t j = 0; j < i; ++j)
      if (updates[j].key.id == key.id)
        return false;
    count += old == tiles_.end() ? 1U : 0U;
  }
  if (count > MaximumResidentNavTiles)
    return false;
  for (const auto &tile : updates)
    if (!ValidTile(tile))
      return false;
  // Build the final resident set without exposing intermediate seams or transient over-capacity.
  auto replacement = tiles_;
  for (const auto id : removals)
    replacement.erase(id);
  for (const auto &tile : updates)
    replacement.insert_or_assign(tile.key.id, tile);
  return Replace(std::move(replacement), links_, blockers_);
}
bool StreamedNavMesh::SetOffMeshLinks(std::span<const NavMeshOffMeshLink> links) {
  if (links.size() > MaximumOffMeshLinks)
    return false;
  std::map<NavMeshLinkId, NavMeshOffMeshLink> catalog;
  for (const auto &link : links)
    if (!link.id || link.id > MaximumOffMeshLinks || !link.action ||
        !ValidKey({link.from_tile, 1}) || !ValidKey({link.to_tile, 1}) || !Finite(link.from) ||
        !Finite(link.to) || !std::isfinite(link.traversal_cost) || link.traversal_cost < 0 ||
        link.traversal_cost > MaximumNavigationAdditionalCost ||
        !catalog.emplace(link.id, link).second)
      return false;
  return catalog == links_ || Replace(tiles_, std::move(catalog), blockers_);
}
bool StreamedNavMesh::SetBlockers(std::span<const NavMeshBlocker> blockers) {
  if (blockers.size() > MaximumNavMeshBlockers)
    return false;
  std::map<std::uint32_t, NavMeshBlocker> catalog;
  for (const auto &box : blockers)
    if (!box.id || !Finite(box.minimum) || !Finite(box.maximum) || box.minimum.x > box.maximum.x ||
        box.minimum.y > box.maximum.y || box.minimum.z > box.maximum.z ||
        !catalog.emplace(box.id, box).second)
      return false;
  return catalog == blockers_ || Replace(tiles_, links_, std::move(catalog));
}
bool StreamedNavMesh::Replace(std::map<NavMeshTileId, NavMeshTile> replacement,
                              std::map<NavMeshLinkId, NavMeshOffMeshLink> links,
                              std::map<std::uint32_t, NavMeshBlocker> blockers) {
  struct Side final {
    NavNodeId node;
    NavMeshTileId tile;
    bool forward;
  };
  std::map<Edge, std::vector<Side>> edges;
  std::map<NavNodeId, NavNode> nodes;
  std::map<NavRegionId, std::set<NavRegionId>> regions;
  std::map<std::pair<NavNodeId, NavNodeId>, std::array<Vec3, 2>> portals;
  std::map<std::pair<NavNodeId, NavNodeId>, ActiveLink> active;
  std::vector<NavigationActionEdge> action_edges;
  const auto blocked = [&](Vec3 a, Vec3 b, Vec3 c) {
    return std::ranges::any_of(blockers, [&](const auto &item) {
      return detail::NavMeshBlockerIntersects(item.second, a, b, c);
    });
  };
  for (const auto &[id, tile] : replacement) {
    regions[id];
    for (std::size_t i = 0; i < tile.triangles.size(); ++i) {
      const auto &indices = tile.triangles[i];
      const auto a = tile.vertices[indices[0]], b = tile.vertices[indices[1]],
                 c = tile.vertices[indices[2]];
      const auto node = Node(id, i);
      if (!blocked(a, b, c))
        nodes.emplace(node, NavNode{node, id, Centre(a, b, c), {}});
      for (const auto [left, right] : {std::pair{a, b}, std::pair{b, c}, std::pair{c, a}}) {
        auto &sides = edges[Ordered(left, right)];
        if (sides.size() == 2 || (!sides.empty() && sides.front().forward == Less(left, right)))
          return false; // Nonmanifold or coincident/same-facing faces do not create portals.
        sides.push_back({node, id, Less(left, right)});
      }
    }
  }
  for (const auto &[edge, sides] : edges) {
    if (sides.size() != 2)
      continue; // An unloaded neighbour is a closed boundary, never a dangling graph edge.
    const auto &a = sides[0], &b = sides[1];
    if (!nodes.contains(a.node) || !nodes.contains(b.node))
      continue;
    nodes.at(a.node).neighbours.push_back(b.node);
    nodes.at(b.node).neighbours.push_back(a.node);
    if (a.tile != b.tile) {
      regions[a.tile].insert(b.tile);
      regions[b.tile].insert(a.tile);
    }
    const std::array<Vec3, 2> portal =
        a.forward ? std::array{edge.b, edge.a} : std::array{edge.a, edge.b};
    portals.emplace(std::pair{a.node, b.node}, portal);
    portals.emplace(std::pair{b.node, a.node}, std::array{portal[1], portal[0]});
  }
  const auto endpoint = [&](NavMeshTileId id,
                            Vec3 point) -> std::optional<std::pair<NavNodeId, Vec3>> {
    const auto &tile = replacement.at(id);
    std::optional<std::pair<NavNodeId, Vec3>> result;
    double nearest = std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < tile.triangles.size(); ++i) {
      const auto projected = ProjectTriangle(tile, i + 1, point);
      if (projected && std::abs(projected->y - point.y) < nearest) {
        result = std::pair{Node(id, i), *projected};
        nearest = std::abs(projected->y - point.y);
      }
    }
    return result;
  };
  for (const auto &[id, link] : links) {
    if (!replacement.contains(link.from_tile) || !replacement.contains(link.to_tile))
      continue;
    const auto from = endpoint(link.from_tile, link.from), to = endpoint(link.to_tile, link.to);
    if (!from || !to || from->first == to->first)
      return false;
    if (!nodes.contains(from->first) || !nodes.contains(to->first) ||
        blocked(from->second, to->second, to->second))
      continue; // Keep validated authored links dormant while their surface/chord is blocked.
    // Reserve slots513..1022 for two stable endpoint anchors per globally unique link ID.
    const auto slot = static_cast<NavNodeId>(513 + 2 * (id - 1));
    const auto a = (link.from_tile << 10U) | slot;
    const auto b = (link.to_tile << 10U) | (slot + 1);
    nodes.emplace(a, NavNode{a, link.from_tile, from->second, {b}});
    nodes.emplace(b, NavNode{b, link.to_tile, to->second, {to->first}});
    nodes.at(from->first).neighbours.push_back(a);
    action_edges.push_back({a, b, link.action, link.traversal_cost});
    if (link.from_tile != link.to_tile)
      regions[link.from_tile].insert(link.to_tile);
    active.emplace(std::pair{a, b},
                   ActiveLink{from->first,
                              to->first,
                              {id, link.action, false, link.from_tile, link.to_tile, from->second,
                               to->second, link.traversal_cost}});
    if (link.bidirectional) {
      nodes.at(to->first).neighbours.push_back(b);
      nodes.at(b).neighbours.push_back(a);
      nodes.at(a).neighbours.push_back(from->first);
      action_edges.push_back({b, a, link.action, link.traversal_cost});
      if (link.from_tile != link.to_tile)
        regions[link.to_tile].insert(link.from_tile);
      active.emplace(std::pair{b, a},
                     ActiveLink{to->first,
                                from->first,
                                {id, link.action, true, link.to_tile, link.from_tile, to->second,
                                 from->second, link.traversal_cost}});
    }
  }
  std::vector<NavRegion> graph_regions;
  std::vector<NavNode> graph_nodes;
  for (const auto &[id, neighbours] : regions)
    graph_regions.push_back({id, {neighbours.begin(), neighbours.end()}});
  for (auto &[id, node] : nodes) {
    (void)id;
    std::ranges::sort(node.neighbours);
    graph_nodes.push_back(std::move(node));
  }
  if (!world_.ReplaceTopology(std::move(graph_regions), std::move(graph_nodes), true,
                              std::move(action_edges)))
    return false;
  tiles_.swap(replacement);
  portals_.swap(portals);
  links_.swap(links);
  active_links_.swap(active);
  blockers_.swap(blockers);
  return true;
}
std::optional<NavMeshTileKey> StreamedNavMesh::Resident(NavMeshTileId tile) const {
  const auto at = tiles_.find(tile);
  return at == tiles_.end() ? std::optional<NavMeshTileKey>{} : at->second.key;
}
std::optional<Vec3> StreamedNavMesh::Project(NavNodeId node, Vec3 point) const {
  if (!world_.FindNode(node))
    return std::nullopt;
  const auto tile = tiles_.find(node >> 10U);
  return tile == tiles_.end() ? std::nullopt : ProjectTriangle(tile->second, node & 1023U, point);
}
std::optional<NavNodeId> StreamedNavMesh::Locate(Vec3 point) const {
  std::optional<NavNodeId> result;
  double nearest = std::numeric_limits<double>::infinity();
  for (const auto &[id, tile] : tiles_)
    for (std::size_t i = 0; i < tile.triangles.size(); ++i) {
      const auto node = Node(id, i);
      const auto projection = Project(node, point);
      if (projection && std::abs(projection->y - point.y) < nearest) {
        result = node;
        nearest = std::abs(projection->y - point.y);
      }
    }
  return result;
}
std::optional<NavNodeId> StreamedNavMesh::Locate(Vec3 point,
                                                 std::span<const NavNodeId> candidates) const {
  if (!Finite(point) || candidates.size() > MaximumResidentNavTiles * MaximumNavTileTriangles)
    return {};
  std::optional<NavNodeId> result;
  double nearest = std::numeric_limits<double>::infinity();
  for (const auto node : candidates) {
    const auto projection = Project(node, point);
    if (!projection)
      continue;
    const auto distance = std::abs(projection->y - point.y);
    if (distance < nearest || (distance == nearest && (!result || node < *result))) {
      result = node;
      nearest = distance;
    }
  }
  return result;
}
std::optional<NavMeshSurfacePath> StreamedNavMesh::Resolve(const NavigationPath &path, Vec3 start,
                                                           Vec3 goal) const {
  if (path.traversal_policy || path.generation != world_.Generation() || path.nodes.empty() ||
      path.nodes.size() > MaximumResidentNavTiles * MaximumNavTileTriangles)
    return {};
  auto first = Project(path.nodes.front(), start), last = Project(path.nodes.back(), goal);
  if (!first || !last)
    return {};
  NavMeshSurfacePath result{path.generation, {*first}};
  for (std::size_t i = 0; i < path.nodes.size(); ++i) {
    const auto node = world_.FindNode(path.nodes[i]);
    if (!node)
      return {};
    result.waypoints.push_back(node->position);
    if (i + 1 != path.nodes.size()) {
      const auto portal = portals_.find({path.nodes[i], path.nodes[i + 1]});
      if (portal == portals_.end())
        return {};
      const auto &edge = portal->second;
      result.waypoints.push_back(
          {(edge[0].x + edge[1].x) / 2, (edge[0].y + edge[1].y) / 2, (edge[0].z + edge[1].z) / 2});
    }
  }
  result.waypoints.push_back(*last);
  return result;
}
std::shared_ptr<const INavMeshTileSource>
CreateDirectoryNavMeshSource(const std::filesystem::path &directory) {
  std::error_code error;
  const auto root = std::filesystem::canonical(directory, error);
  if (error || !std::filesystem::is_directory(root, error) || error)
    return {};
  return std::make_shared<DirectorySource>(root);
}

struct NavMeshStreamer::Work final {
  NavMeshLoadId id;
  NavMeshTileKey key;
  std::shared_ptr<std::optional<NavMeshTile>> decoded;
  core::JobHandle job;
  core::CancellationSource cancellation;
  bool cancelled{};
};
NavMeshStreamer::NavMeshStreamer(std::shared_ptr<const INavMeshTileSource> source)
    : source_(std::move(source)) {
  if (!source_)
    throw std::invalid_argument("NavMesh source is required");
  work_.reserve(MaximumNavLoads);
  results_.reserve(MaximumNavLoadResults);
}
NavMeshStreamer::~NavMeshStreamer() {
  for (const auto &work : work_)
    work->cancellation.Cancel();
}
NavMeshLoadId NavMeshStreamer::Request(NavMeshTileKey key) {
  if (!ValidKey(key) || work_.size() >= MaximumNavLoads ||
      results_.size() + work_.size() >= MaximumNavLoadResults ||
      next_id_ == std::numeric_limits<NavMeshLoadId>::max())
    return 0;
  auto work = std::make_unique<Work>(
      Work{next_id_, key, std::make_shared<std::optional<NavMeshTile>>(), {}, {}, false});
  // Allocate before cancellation: a rejected admission must not cancel an existing request.
  work_.reserve(work_.size() + 1);
  for (const auto &old : work_)
    if (old->key.id == key.id) {
      old->cancelled = true;
      old->cancellation.Cancel();
    }
  work_.push_back(std::move(work));
  return next_id_++;
}
bool NavMeshStreamer::Cancel(NavMeshLoadId id) {
  for (const auto &work : work_)
    if (work->id == id && !work->cancelled) {
      work->cancelled = true;
      work->cancellation.Cancel();
      return true;
    }
  return false;
}
bool NavMeshStreamer::Unload(NavMeshTileId tile) {
  const bool resident = mesh_.Resident(tile).has_value();
  if (resident && !mesh_.Unload(tile))
    return false;
  bool cancelled = false;
  for (const auto &work : work_)
    if (work->key.id == tile && !work->cancelled) {
      work->cancelled = true;
      work->cancellation.Cancel();
      cancelled = true;
    }
  return resident || cancelled;
}
bool NavMeshStreamer::ApplyTiles(std::span<const NavMeshTile> updates,
                                 std::span<const NavMeshTileId> removals) {
  if (!mesh_.ApplyTiles(updates, removals))
    return false;
  // Cancellation is nonthrowing and begins only after complete mesh publication. Keep every
  // tracking/charge slot until ordinary terminal collection; historical results remain owning.
  for (const auto &work : work_)
    if (!work->cancelled &&
        (std::ranges::any_of(updates,
                             [&](const auto &tile) { return tile.key.id == work->key.id; }) ||
         std::ranges::find(removals, work->key.id) != removals.end())) {
      work->cancelled = true;
      work->cancellation.Cancel();
    }
  return true;
}
std::size_t NavMeshStreamer::Dispatch(core::JobSystem &jobs, std::uint64_t tick) {
  if (dispatch_tick_ && tick < *dispatch_tick_)
    throw std::invalid_argument("NavMesh dispatch ticks must be monotonic");
  if (!dispatch_tick_ || tick != *dispatch_tick_) {
    dispatch_tick_ = tick;
    dispatched_this_tick_ = 0;
  }
  std::size_t dispatched = 0;
  for (const auto &work : work_) {
    if (dispatched_this_tick_ >= 2)
      break;
    if (work->cancelled || work->job.IsValid())
      continue;
    core::JobDescriptor job;
    job.cancellation = work->cancellation.Token();
    job.debug_name = "NavMesh.ReadDecode";
    job.function = [source = source_, key = work->key, decoded = work->decoded](const auto &token) {
      if (token.IsCancellationRequested())
        return;
      auto bytes = source->Read(key, token);
      if (token.IsCancellationRequested() || bytes.size() > MaximumNavTileBytes)
        return;
      auto tile = DecodeNavMeshTile(bytes);
      if (tile && tile->key == key && !token.IsCancellationRequested())
        *decoded = std::move(tile);
    };
    work->job = jobs.Submit(std::move(job));
    ++dispatched;
    ++dispatched_this_tick_;
  }
  return dispatched;
}
std::size_t NavMeshStreamer::Collect() {
  std::size_t collected = 0;
  for (auto at = work_.begin(); at != work_.end() && collected < 2;) {
    const auto &work = *at;
    const auto status = work->job.Status();
    if ((!work->job.IsValid() && !work->cancelled) ||
        (work->job.IsValid() &&
         (status == core::JobStatus::Queued || status == core::JobStatus::Running))) {
      ++at;
      continue;
    }
    NavMeshLoadStatus result = NavMeshLoadStatus::Failed;
    if (work->cancelled || status == core::JobStatus::Cancelled) {
      result = NavMeshLoadStatus::Cancelled;
    } else if (status == core::JobStatus::Completed && *work->decoded) {
      result = mesh_.Publish(std::move(**work->decoded)) ? NavMeshLoadStatus::Loaded
                                                         : NavMeshLoadStatus::Rejected;
    }
    results_.push_back({work->id, work->key, result});
    at = work_.erase(at);
    ++collected;
  }
  return collected;
}
std::vector<NavMeshLoadResult> NavMeshStreamer::DrainResults() {
  // Keep reserved bounded storage so terminal collection cannot lose a tracking slot to
  // reallocation.
  auto result = results_;
  results_.clear();
  return result;
}
std::size_t NavMeshStreamer::PendingCount() const noexcept { return work_.size(); }
} // namespace nexora::ai
