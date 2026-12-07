#pragma once

#include "Nexora/AI/NavMeshStreaming.h"
#include "Nexora/AIIntegration/Api.h"
#include "Nexora/Runtime/LargeWorld.h"

namespace nexora::ai::integration {

struct NavMeshCellBinding final {
  runtime::large_world::Id cell{};
  NavMeshTileKey tile;
};
struct NavMeshCellStreamingMetrics final {
  std::optional<std::uint64_t> tick;
  std::size_t desired{}, selected{}, deferred{}, ready{}, failed{}, pending{};
  std::size_t requested{}, cancelled{}, unloaded{}, published{};
};

// Optional Runtime+AI owner; available with AI_RUNTIME_BRIDGE and LARGE_WORLD enabled.
// Caller-thread, non-reentrant. Does not update StreamingManager or move characters.
class NEXORA_AI_INTEGRATION_API NavMeshCellStreamer final {
public:
  static constexpr std::size_t MaximumBindings = 256;
  explicit NavMeshCellStreamer(std::shared_ptr<const INavMeshTileSource> source);
  // One cell/tile-ID mapping per lifetime. Nonzero unique cells and tile IDs, valid cooked keys.
  bool BindCells(std::span<const NavMeshCellBinding> bindings);
  // Whole-batch admission: known unique cells, unchanged tile IDs, strictly newer revisions.
  // Immediately masks obsolete resident geometry; cancellation/retirement/loading stays budgeted
  // by the next Synchronize. No I/O/jobs/topology rebuild/tick advancement here.
  bool UpdateRevisions(std::span<const NavMeshCellBinding> replacements);
  // Explicit caller-budgeted atomic publication of 1..32 prepared current desired tiles.
  // Every tile must be mapped and selected by the last accepted Synchronize. Other current
  // pending tiles retain their capacity reservations. Failure/exception preserves all state;
  // already resident equal/newer revisions refuse as in the raw transaction.
  // success cancels affected reads but retains their charges until ordinary collection.
  // Does not advance desired revisions, tick or Metrics, or assert collision readiness.
  bool ApplyPreparedTiles(std::span<const NavMeshTile> updates);
  [[nodiscard]] std::optional<NavMeshTileKey> DesiredTile(runtime::large_world::Id cell) const;
  // Endpoint tiles must belong to the bound Runtime catalog. Explicit caller-budgeted rebuild.
  bool SetOffMeshLinks(std::span<const NavMeshOffMeshLink> links);
  // Bound-world, caller-budgeted overlay replacement outside Synchronize work-count limits.
  // Geometry readiness/residency metrics are unchanged even if every face is blocked.
  bool SetBlockers(std::span<const NavMeshBlocker> blockers);
  // Call after StreamingManager::Update, once per strictly increasing tick. Validation refusal
  // leaves the previous frame intact. Success can still mean pending/failed/over-quota demand.
  // A running pool is required; Start/Stop must not overlap any call to this owner.
  // Up to two unloads, two terminal publications, two new requests/dispatches per call.
  bool Synchronize(const runtime::large_world::StreamingManager &manager, core::JobSystem &jobs,
                   std::uint64_t tick);
  bool RetryFailed(runtime::large_world::Id cell);
  [[nodiscard]] bool IsReady(runtime::large_world::Id cell) const;
  [[nodiscard]] bool IsFailed(runtime::large_world::Id cell) const;
  [[nodiscard]] std::optional<NavNodeId> Locate(Vec3 point) const;
  // Demand-aware surface funnel; also rejects tiles awaiting bounded retirement.
  [[nodiscard]] std::optional<NavMeshSurfacePath> Resolve(const NavigationPath &path, Vec3 start,
                                                          Vec3 goal) const;
  [[nodiscard]] const StreamedNavMesh &Mesh() const noexcept { return streamer_.Mesh(); }
  [[nodiscard]] std::optional<NavMeshRoute> ResolveRoute(const NavigationPath &path, Vec3 start,
                                                         Vec3 goal) const;
  [[nodiscard]] const NavMeshCellStreamingMetrics &Metrics() const noexcept { return metrics_; }
  [[nodiscard]] std::optional<NavMeshRoute>
  ResolveRoute(const NavigationPath &path, Vec3 start, Vec3 goal,
               const NavigationTraversalPolicy &policy) const;

private:
  struct Cell final {
    NavMeshTileKey tile;
    NavMeshLoadId pending{};
    bool selected{}, failed{};
    NavMeshTileKey requested{};
  };
  [[nodiscard]] bool TileReady(NavMeshTileId tile) const;
  NavMeshStreamer streamer_;
  std::map<runtime::large_world::Id, Cell> cells_;
  std::map<NavMeshTileId, runtime::large_world::Id> tile_cells_;
  NavMeshCellStreamingMetrics metrics_;
};
} // namespace nexora::ai::integration
