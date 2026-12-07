#pragma once

#include "Nexora/AI/AI.h"

#include <array>
#include <filesystem>
#include <map>

namespace nexora::ai {
using NavMeshTileId = std::uint32_t;
using NavMeshLoadId = std::uint64_t;
inline constexpr std::size_t MaximumNavTileVertices = 1024;
inline constexpr std::size_t MaximumNavTileTriangles = 512;
inline constexpr std::size_t MaximumNavTileBytes = 32 * 1024;
inline constexpr std::size_t MaximumResidentNavTiles = 32;
inline constexpr std::size_t MaximumNavLoads = 8;
inline constexpr std::size_t MaximumNavLoadResults = 64;
inline constexpr std::size_t MaximumOffMeshLinks = 255;
inline constexpr std::size_t MaximumNavMeshBlockers = 64;
inline constexpr std::size_t MaximumNavRouteNodes =
    MaximumResidentNavTiles * MaximumNavTileTriangles + 2 * MaximumOffMeshLinks;
using NavMeshLinkId = std::uint16_t;

struct NavMeshTileKey final {
  NavMeshTileId id{};
  std::uint64_t revision{};
  bool operator==(const NavMeshTileKey &) const = default;
};
struct NavMeshTile final {
  NavMeshTileKey key;
  std::vector<Vec3> vertices;
  std::vector<std::array<std::uint16_t, 3>> triangles;
};
// Closed world-space AABB. Intersecting whole faces and off-mesh chords become unavailable;
// caller supplies any agent-radius expansion. No carving or collision/movement authority.
struct NavMeshBlocker final {
  std::uint32_t id{};
  Vec3 minimum{}, maximum{};
  bool operator==(const NavMeshBlocker &) const = default;
};
// Versioned LE IEEE754 cooked triangles, bounded and strict. No pointers or native struct packing.
[[nodiscard]] NEXORA_AI_API std::vector<std::byte> EncodeNavMeshTile(const NavMeshTile &tile);
[[nodiscard]] NEXORA_AI_API std::optional<NavMeshTile>
DecodeNavMeshTile(std::span<const std::byte> bytes);

struct NavMeshSurfacePath final {
  std::uint64_t generation{};
  std::vector<Vec3> waypoints;
};
// Host-admitted traversal catalog, copied independently of NXNM v1 geometry. Action0 is invalid.
struct NavMeshOffMeshLink final {
  NavMeshLinkId id{};
  NavMeshTileId from_tile{}, to_tile{};
  Vec3 from, to;
  std::uint32_t action{};
  bool bidirectional{};
  double traversal_cost{};
  bool operator==(const NavMeshOffMeshLink &) const = default;
};
struct NavMeshLinkTraversal final {
  NavMeshLinkId id{};
  std::uint32_t action{};
  bool reverse{};
  NavMeshTileId from_tile{}, to_tile{};
  Vec3 from, to;
  double additional_cost{};
};
struct NavMeshRouteLeg final {
  NavMeshSurfacePath surface;
  // Gameplay must explicitly handle the transition; never interpolate across it as a walk.
  std::optional<NavMeshLinkTraversal> next;
};
struct NavMeshRoute final {
  std::uint64_t generation{};
  std::vector<NavMeshRouteLeg> legs;
};
class NEXORA_AI_API StreamedNavMesh final {
public:
  StreamedNavMesh() = default;
  StreamedNavMesh(const StreamedNavMesh &) = delete;
  StreamedNavMesh &operator=(const StreamedNavMesh &) = delete;
  // Synchronous bounded rebuild on the caller, atomic publication. No automatic eviction.
  bool Publish(NavMeshTile tile);
  bool Unload(NavMeshTileId tile);
  // Explicit synchronous transaction: at most32 updates and32 resident removals, disjoint unique
  // IDs, strictly newer resident revisions and at most32 final residents. Nonempty input required.
  // Inputs are borrowed/immutable only through the call. Structural refusal does not allocate;
  // geometry/copy/rebuild may allocate. False/exception preserves the entire old mesh/generation.
  bool ApplyTiles(std::span<const NavMeshTile> updates,
                  std::span<const NavMeshTileId> removals = {});
  // Atomic replacement; dormant until both endpoint tiles are resident. An identical catalog
  // is a no-op. Invalid loaded endpoints preserve graph/catalog/generation.
  bool SetOffMeshLinks(std::span<const NavMeshOffMeshLink> links);
  // Owning canonical replacement and bounded synchronous rebuild. Semantic no-op preserves
  // generation; rejection preserves catalog/topology/revisions. Persists across tile lifetimes.
  bool SetBlockers(std::span<const NavMeshBlocker> blockers);
  [[nodiscard]] const HierarchicalNavigationWorld &World() const noexcept { return world_; }
  [[nodiscard]] std::size_t ResidentCount() const noexcept { return tiles_.size(); }
  [[nodiscard]] std::optional<NavMeshTileKey> Resident(NavMeshTileId tile) const;
  [[nodiscard]] std::optional<NavNodeId> Locate(Vec3 point) const;
  // Surface-only whitelist, capped at resident face capacity. Unknown/blocked/anchor IDs are
  // ignored; nearest-height then ascending-ID ties match Locate, independent of input order.
  [[nodiscard]] std::optional<NavNodeId> Locate(Vec3 point,
                                                std::span<const NavNodeId> candidates) const;
  // Converts an existing budgeted scheduler result; never starts an unbudgeted path search.
  [[nodiscard]] std::optional<NavMeshSurfacePath> Resolve(const NavigationPath &path, Vec3 start,
                                                          Vec3 goal) const;
  // XZ funnel within a simple scheduled corridor; lifts crossings onto actual shared edges.
  // Preserves slope breaks. Bounded caller work; invalid/numerically unresolved paths fail whole.
  [[nodiscard]] std::optional<NavMeshSurfacePath> ResolveFunnel(const NavigationPath &path,
                                                                Vec3 start, Vec3 goal) const;

  [[nodiscard]] std::optional<NavMeshRoute> ResolveRoute(const NavigationPath &path, Vec3 start,
                                                         Vec3 goal) const;

  [[nodiscard]] std::optional<NavMeshRoute>
  ResolveRoute(const NavigationPath &path, Vec3 start, Vec3 goal,
               const NavigationTraversalPolicy &policy) const;

private:
  struct ActiveLink final {
    NavNodeId from_face{}, to_face{};
    NavMeshLinkTraversal traversal;
  };
  [[nodiscard]] std::optional<NavMeshRoute>
  ResolveRouteImpl(const NavigationPath &path, Vec3 start, Vec3 goal,
                   const NavigationTraversalPolicy *policy) const;
  bool Replace(std::map<NavMeshTileId, NavMeshTile> replacement,
               std::map<NavMeshLinkId, NavMeshOffMeshLink> links,
               std::map<std::uint32_t, NavMeshBlocker> blockers);
  [[nodiscard]] std::optional<Vec3> Project(NavNodeId node, Vec3 point) const;
  HierarchicalNavigationWorld world_;
  std::map<NavMeshTileId, NavMeshTile> tiles_;
  // Left/right as viewed leaving the first node; reverse traversal reverses the endpoints.
  std::map<std::pair<NavNodeId, NavNodeId>, std::array<Vec3, 2>> portals_;
  std::map<NavMeshLinkId, NavMeshOffMeshLink> links_;
  std::map<std::pair<NavNodeId, NavNodeId>, ActiveLink> active_links_;
  std::map<std::uint32_t, NavMeshBlocker> blockers_;
};

class NEXORA_AI_API INavMeshTileSource {
public:
  virtual ~INavMeshTileSource() = default;
  // Immutable concurrent reads, at most MaximumNavTileBytes; cancellation is cooperative.
  [[nodiscard]] virtual std::vector<std::byte> Read(NavMeshTileKey key,
                                                    const core::CancellationToken &token) const = 0;
};
// Trusted host-owned directory; fixed numeric '<id>_<revision>.nxnav' names, no recursive
// traversal. Reads are size-bounded/chunk-cancellable; symlink files are rejected. Root/ancestors
// must not be concurrently mutated by an adversarial owner. No authenticity is inferred from the
// file format.
[[nodiscard]] NEXORA_AI_API std::shared_ptr<const INavMeshTileSource>
CreateDirectoryNavMeshSource(const std::filesystem::path &directory);

enum class NavMeshLoadStatus : std::uint8_t { Loaded, Cancelled, Failed, Rejected };
struct NavMeshLoadResult final {
  NavMeshLoadId id{};
  NavMeshTileKey tile;
  NavMeshLoadStatus status{NavMeshLoadStatus::Failed};
};

// Caller-thread owner; workers own only immutable source/key/result state, never this or its mesh.
// Destroying does not wait. Retire jobs before unloading AI code. Results and admission are
// bounded.
class NEXORA_AI_API NavMeshStreamer final {
public:
  explicit NavMeshStreamer(std::shared_ptr<const INavMeshTileSource> source);
  ~NavMeshStreamer();
  NavMeshStreamer(const NavMeshStreamer &) = delete;
  NavMeshStreamer &operator=(const NavMeshStreamer &) = delete;
  [[nodiscard]] NavMeshLoadId Request(NavMeshTileKey key);
  bool Cancel(NavMeshLoadId id);
  bool Unload(NavMeshTileId tile);
  // Commit the raw mesh transaction first, then cancel all affected loads, including newer keys
  // and completed-uncollected work. Failure preserves cancellation and work/result/clock/ID state.
  // Cancelled work stays charged until Collect; no source read, submission or wait occurs here.
  bool ApplyTiles(std::span<const NavMeshTile> updates,
                  std::span<const NavMeshTileId> removals = {});
  bool SetOffMeshLinks(std::span<const NavMeshOffMeshLink> links) {
    return mesh_.SetOffMeshLinks(links);
  }
  bool SetBlockers(std::span<const NavMeshBlocker> blockers) { return mesh_.SetBlockers(blockers); }
  // At most two new jobs per monotonic tick, eight total queued/running/uncollected loads.
  std::size_t Dispatch(core::JobSystem &jobs, std::uint64_t tick);
  // Nonblocking; at most two terminal publications/rebuilds per call.
  std::size_t Collect();
  [[nodiscard]] std::vector<NavMeshLoadResult> DrainResults();
  [[nodiscard]] std::size_t PendingCount() const noexcept;
  [[nodiscard]] const StreamedNavMesh &Mesh() const noexcept { return mesh_; }

private:
  struct Work;
  std::shared_ptr<const INavMeshTileSource> source_;
  StreamedNavMesh mesh_;
  std::vector<std::unique_ptr<Work>> work_;
  std::vector<NavMeshLoadResult> results_;
  NavMeshLoadId next_id_{1};
  std::optional<std::uint64_t> dispatch_tick_;
  std::size_t dispatched_this_tick_{};
};
} // namespace nexora::ai
