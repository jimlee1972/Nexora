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
// Versioned LE IEEE754 cooked triangles, bounded and strict. No pointers or native struct packing.
[[nodiscard]] NEXORA_AI_API std::vector<std::byte> EncodeNavMeshTile(const NavMeshTile &tile);
[[nodiscard]] NEXORA_AI_API std::optional<NavMeshTile>
DecodeNavMeshTile(std::span<const std::byte> bytes);

struct NavMeshSurfacePath final {
  std::uint64_t generation{};
  std::vector<Vec3> waypoints;
};
class NEXORA_AI_API StreamedNavMesh final {
public:
  StreamedNavMesh() = default;
  StreamedNavMesh(const StreamedNavMesh &) = delete;
  StreamedNavMesh &operator=(const StreamedNavMesh &) = delete;
  // Synchronous bounded rebuild on the caller, atomic publication. No automatic eviction.
  bool Publish(NavMeshTile tile);
  bool Unload(NavMeshTileId tile);
  [[nodiscard]] const HierarchicalNavigationWorld &World() const noexcept { return world_; }
  [[nodiscard]] std::size_t ResidentCount() const noexcept { return tiles_.size(); }
  [[nodiscard]] std::optional<NavMeshTileKey> Resident(NavMeshTileId tile) const;
  [[nodiscard]] std::optional<NavNodeId> Locate(Vec3 point) const;
  // Converts an existing budgeted scheduler result; never starts an unbudgeted path search.
  [[nodiscard]] std::optional<NavMeshSurfacePath> Resolve(const NavigationPath &path, Vec3 start,
                                                          Vec3 goal) const;
  // XZ funnel within a simple scheduled corridor; lifts crossings onto actual shared edges.
  // Preserves slope breaks. Bounded caller work; invalid/numerically unresolved paths fail whole.
  [[nodiscard]] std::optional<NavMeshSurfacePath> ResolveFunnel(const NavigationPath &path,
                                                                Vec3 start, Vec3 goal) const;

private:
  bool Replace(std::map<NavMeshTileId, NavMeshTile> replacement);
  [[nodiscard]] std::optional<Vec3> Project(NavNodeId node, Vec3 point) const;
  HierarchicalNavigationWorld world_;
  std::map<NavMeshTileId, NavMeshTile> tiles_;
  // Left/right as viewed leaving the first node; reverse traversal reverses the endpoints.
  std::map<std::pair<NavNodeId, NavNodeId>, std::array<Vec3, 2>> portals_;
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
