#include "Nexora/AIIntegration/NavMeshCellStreamer.h"

#include <algorithm>
#include <array>
#include <limits>
#include <set>
#include <utility>

namespace nexora::ai::integration {

NavMeshCellStreamer::NavMeshCellStreamer(std::shared_ptr<const INavMeshTileSource> source)
    : streamer_(std::move(source)) {}

bool NavMeshCellStreamer::BindCells(std::span<const NavMeshCellBinding> bindings) {
  if (!cells_.empty() || bindings.empty() || bindings.size() > MaximumBindings)
    return false;
  decltype(cells_) cells;
  decltype(tile_cells_) tiles;
  for (const auto &binding : bindings) {
    // NXNM's node IDs reserve ten low bits for a triangle slot.
    if (!binding.cell || !binding.tile.id || binding.tile.id >= (1U << 22U) ||
        !binding.tile.revision || !cells.emplace(binding.cell, Cell{binding.tile}).second ||
        !tiles.emplace(binding.tile.id, binding.cell).second)
      return false;
  }
  cells_.swap(cells);
  tile_cells_.swap(tiles);
  return true;
}

bool NavMeshCellStreamer::UpdateRevisions(std::span<const NavMeshCellBinding> replacements) {
  if (cells_.empty() || replacements.empty() || replacements.size() > MaximumBindings)
    return false;
  std::array<Cell *, MaximumBindings> targets{};
  for (std::size_t i = 0; i < replacements.size(); ++i) {
    const auto found = cells_.find(replacements[i].cell);
    if (found == cells_.end() || replacements[i].tile.id != found->second.tile.id ||
        replacements[i].tile.revision <= found->second.tile.revision)
      return false;
    targets[i] = &found->second;
    for (std::size_t j = 0; j < i; ++j)
      if (targets[j] == targets[i])
        return false;
  }
  // Only scalar metadata changes after complete validation. Pending keys remain immutable so
  // Synchronize can cancel/discard old work without losing its charged retirement slot.
  for (std::size_t i = 0; i < replacements.size(); ++i) {
    targets[i]->tile = replacements[i].tile;
    targets[i]->failed = false;
  }
  return true;
}
bool NavMeshCellStreamer::ApplyPreparedTiles(std::span<const NavMeshTile> updates) {
  if (updates.empty() || updates.size() > MaximumResidentNavTiles)
    return false;
  std::array<Cell *, MaximumResidentNavTiles> targets{};
  std::size_t reserved = Mesh().ResidentCount();
  for (const auto &[id, cell] : cells_) {
    (void)id;
    if (cell.selected && cell.pending && cell.requested == cell.tile &&
        !Mesh().Resident(cell.tile.id))
      ++reserved;
  }
  for (std::size_t i = 0; i < updates.size(); ++i) {
    const auto binding = tile_cells_.find(updates[i].key.id);
    if (binding == tile_cells_.end())
      return false;
    auto &cell = cells_.at(binding->second);
    if (!cell.selected || updates[i].key != cell.tile)
      return false;
    targets[i] = &cell;
    for (std::size_t j = 0; j < i; ++j)
      if (targets[j] == targets[i])
        return false;
    if (!Mesh().Resident(cell.tile.id) && !(cell.pending && cell.requested == cell.tile))
      ++reserved;
  }
  if (reserved > MaximumResidentNavTiles || !streamer_.ApplyTiles(updates, {}))
    return false;
  // Publication and affected-read cancellation have succeeded. Scalar changes cannot throw.
  // Keep pending/requested identities until bounded Collect drains even uncooperative workers.
  for (std::size_t i = 0; i < updates.size(); ++i)
    targets[i]->failed = false;
  return true;
}
std::optional<NavMeshTileKey> NavMeshCellStreamer::DesiredTile(runtime::large_world::Id id) const {
  const auto cell = cells_.find(id);
  return cell == cells_.end() ? std::nullopt : std::optional{cell->second.tile};
}

bool NavMeshCellStreamer::Synchronize(const runtime::large_world::StreamingManager &manager,
                                      core::JobSystem &jobs, std::uint64_t tick) {
  using runtime::large_world::Residency;
  if (cells_.empty() || jobs.WorkerCount() == 0 || (metrics_.tick && tick <= *metrics_.tick))
    return false;
  struct Demand {
    runtime::large_world::Id cell;
    runtime::large_world::CellStatus status;
    double distance{};
  };
  std::vector<Demand> desired;
  desired.reserve(cells_.size());
  std::vector<runtime::large_world::Vec3d> occupied_centres;
  occupied_centres.reserve(MaximumResidentNavTiles);
  std::size_t occupied = 0;
  for (const auto &[id, cell] : cells_) {
    (void)cell;
    const auto status = manager.Status(id);
    if (!status)
      return false;
    if (status->occupied || status->residency != Residency::Unloaded) {
      desired.push_back({id, *status});
      occupied += status->occupied ? 1U : 0U;
      if (occupied > MaximumResidentNavTiles)
        return false;
      if (status->occupied) {
        const auto &bounds = manager.FindCell(id)->bounds;
        occupied_centres.push_back({bounds.minimum.x / 2 + bounds.maximum.x / 2,
                                    bounds.minimum.y / 2 + bounds.maximum.y / 2,
                                    bounds.minimum.z / 2 + bounds.maximum.z / 2});
      }
    }
  }
  for (auto &demand : desired) {
    if (occupied_centres.empty())
      break;
    demand.distance = std::numeric_limits<double>::infinity();
    for (const auto point : occupied_centres)
      demand.distance =
          std::min(demand.distance, manager.FindCell(demand.cell)->bounds.DistanceSquared(point));
  }
  std::ranges::sort(desired, [](const Demand &a, const Demand &b) {
    if (a.status.occupied != b.status.occupied)
      return a.status.occupied > b.status.occupied;
    if (a.status.residency != b.status.residency)
      return a.status.residency > b.status.residency;
    if (a.status.priority != b.status.priority)
      return a.status.priority > b.status.priority;
    if (a.distance != b.distance)
      return a.distance < b.distance;
    return a.cell < b.cell;
  });
  std::set<runtime::large_world::Id> selected;
  for (std::size_t i = 0; i < std::min(desired.size(), MaximumResidentNavTiles); ++i)
    selected.insert(desired[i].cell);
  // Complete all validation and selection allocations before changing cancellation/topology.
  metrics_ = {};
  metrics_.tick = tick;
  metrics_.desired = desired.size();
  metrics_.selected = selected.size();
  metrics_.deferred = desired.size() - selected.size();
  for (auto &[id, cell] : cells_) {
    cell.selected = selected.contains(id);
    if (cell.pending && (!cell.selected || cell.requested != cell.tile) &&
        streamer_.Cancel(cell.pending))
      ++metrics_.cancelled;
  }
  for (const auto &[id, cell] : cells_) {
    (void)id;
    if (metrics_.unloaded == 2)
      break;
    const auto resident = Mesh().Resident(cell.tile.id);
    if (resident && (!cell.selected || *resident != cell.tile) && streamer_.Unload(cell.tile.id))
      ++metrics_.unloaded;
  }
  streamer_.Collect();
  for (const auto &result : streamer_.DrainResults()) {
    auto &cell = cells_.at(tile_cells_.at(result.tile.id));
    if (cell.pending != result.id)
      continue;
    cell.pending = 0;
    cell.requested = {};
    if (result.tile != cell.tile)
      continue; // Obsolete cancellation/failure cannot poison the newer desired revision.
    cell.failed =
        result.status == NavMeshLoadStatus::Failed || result.status == NavMeshLoadStatus::Rejected;
    if (result.status == NavMeshLoadStatus::Loaded)
      ++metrics_.published;
  }
  // Obsolete/cancelled jobs still charge the work bound. Conservatively reserve new mesh slots
  // for selected current-key pending demand; physical old residents charge until bounded unload.
  std::size_t reserved = Mesh().ResidentCount();
  for (const auto &[id, cell] : cells_) {
    (void)id;
    if (cell.selected && cell.pending && cell.requested == cell.tile &&
        !Mesh().Resident(cell.tile.id))
      ++reserved;
  }
  for (const auto &demand : desired) {
    auto &cell = cells_.at(demand.cell);
    if (!cell.selected || cell.failed || cell.pending || IsReady(demand.cell))
      continue;
    // Do not overlap a replacement request with a same-ID resident still awaiting its bounded
    // retirement. This also prevents unloading that resident from cancelling the new request.
    if (Mesh().Resident(cell.tile.id))
      continue;
    if (metrics_.requested == 2 || reserved >= MaximumResidentNavTiles)
      break;
    const auto id = streamer_.Request(cell.tile);
    if (!id)
      break;
    cell.pending = id;
    cell.requested = cell.tile;
    ++metrics_.requested;
    ++reserved;
  }
  streamer_.Dispatch(jobs, tick);
  metrics_.pending = streamer_.PendingCount();
  for (const auto &[id, cell] : cells_) {
    metrics_.ready += IsReady(id) ? 1U : 0U;
    metrics_.failed += cell.selected && cell.failed ? 1U : 0U;
  }
  return true;
}

bool NavMeshCellStreamer::RetryFailed(runtime::large_world::Id id) {
  const auto cell = cells_.find(id);
  if (cell == cells_.end() || !cell->second.failed || cell->second.pending)
    return false;
  cell->second.failed = false;
  return true;
}
bool NavMeshCellStreamer::IsReady(runtime::large_world::Id id) const {
  const auto cell = cells_.find(id);
  return cell != cells_.end() && cell->second.selected &&
         Mesh().Resident(cell->second.tile.id) == cell->second.tile;
}
bool NavMeshCellStreamer::IsFailed(runtime::large_world::Id id) const {
  const auto cell = cells_.find(id);
  return cell != cells_.end() && cell->second.failed;
}
bool NavMeshCellStreamer::TileReady(NavMeshTileId tile) const {
  const auto cell = tile_cells_.find(tile);
  return cell != tile_cells_.end() && IsReady(cell->second);
}
std::optional<NavNodeId> NavMeshCellStreamer::Locate(Vec3 point) const {
  const auto node = Mesh().Locate(point);
  if (node) {
    const auto *value = Mesh().World().FindNode(*node);
    if (value && TileReady(value->region))
      return node;
  }
  return std::nullopt;
}
std::optional<NavMeshSurfacePath> NavMeshCellStreamer::Resolve(const NavigationPath &path,
                                                               Vec3 start, Vec3 goal) const {
  if (path.nodes.empty() || path.nodes.size() > MaximumResidentNavTiles * MaximumNavTileTriangles ||
      path.generation != Mesh().World().Generation())
    return std::nullopt;
  for (const auto id : path.nodes) {
    const auto *node = Mesh().World().FindNode(id);
    if (!node || !TileReady(node->region))
      return std::nullopt;
  }
  return Mesh().ResolveFunnel(path, start, goal);
}
bool NavMeshCellStreamer::SetOffMeshLinks(std::span<const NavMeshOffMeshLink> links) {
  if (cells_.empty() || links.size() > MaximumOffMeshLinks)
    return false;
  for (const auto &link : links)
    if (!tile_cells_.contains(link.from_tile) || !tile_cells_.contains(link.to_tile))
      return false;
  return streamer_.SetOffMeshLinks(links);
}
bool NavMeshCellStreamer::SetBlockers(std::span<const NavMeshBlocker> blockers) {
  return !cells_.empty() && streamer_.SetBlockers(blockers);
}
std::optional<NavMeshRoute> NavMeshCellStreamer::ResolveRoute(const NavigationPath &path,
                                                              Vec3 start, Vec3 goal) const {
  if (path.nodes.empty() || path.nodes.size() > MaximumNavRouteNodes ||
      path.generation != Mesh().World().Generation())
    return {};
  for (const auto id : path.nodes) {
    const auto *node = Mesh().World().FindNode(id);
    if (!node || !TileReady(node->region))
      return {};
  }
  return Mesh().ResolveRoute(path, start, goal);
}
std::optional<NavMeshRoute>
NavMeshCellStreamer::ResolveRoute(const NavigationPath &path, Vec3 start, Vec3 goal,
                                  const NavigationTraversalPolicy &policy) const {
  if (path.nodes.empty() || path.nodes.size() > MaximumNavRouteNodes ||
      path.generation != Mesh().World().Generation())
    return {};
  for (const auto id : path.nodes) {
    const auto *node = Mesh().World().FindNode(id);
    if (!node || !TileReady(node->region))
      return {};
  }
  return Mesh().ResolveRoute(path, start, goal, policy);
}
} // namespace nexora::ai::integration
