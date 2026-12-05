#include "Nexora/AI/NavMeshStreaming.h"
#include <set>

namespace nexora::ai {
std::optional<NavMeshRoute> StreamedNavMesh::ResolveRoute(const NavigationPath &path, Vec3 start,
                                                          Vec3 goal) const {
  return path.traversal_policy ? std::nullopt : ResolveRouteImpl(path, start, goal, nullptr);
}
std::optional<NavMeshRoute>
StreamedNavMesh::ResolveRoute(const NavigationPath &path, Vec3 start, Vec3 goal,
                              const NavigationTraversalPolicy &policy) const {
  if (!path.traversal_policy || *path.traversal_policy != policy)
    return {};
  return ResolveRouteImpl(path, start, goal, &policy);
}
std::optional<NavMeshRoute>
StreamedNavMesh::ResolveRouteImpl(const NavigationPath &path, Vec3 start, Vec3 goal,
                                  const NavigationTraversalPolicy *policy) const {
  if (path.generation != world_.Generation() || path.nodes.empty() ||
      path.nodes.size() > MaximumNavRouteNodes || !Project(path.nodes.front(), start) ||
      !Project(path.nodes.back(), goal))
    return {};
  std::set<NavNodeId> seen;
  for (const auto id : path.nodes)
    if (!world_.FindNode(id) || !seen.insert(id).second)
      return {};
  NavMeshRoute output{path.generation, {}};
  NavigationPath walk{{path.nodes.front()}, path.generation};
  auto origin = start;
  const auto leg = [&](Vec3 end, std::optional<NavMeshLinkTraversal> next) {
    auto surface = ResolveFunnel(walk, origin, end);
    if (!surface || output.legs.size() > MaximumOffMeshLinks)
      return false;
    if (!output.legs.empty())
      output.legs.back().next->to = surface->waypoints.front();
    if (next)
      next->from = surface->waypoints.back();
    output.legs.push_back({std::move(*surface), next});
    return true;
  };
  for (std::size_t i = 0; i + 1 < path.nodes.size();) {
    if (portals_.contains({path.nodes[i], path.nodes[i + 1]})) {
      walk.nodes.push_back(path.nodes[++i]);
      continue;
    }
    if (i + 3 >= path.nodes.size())
      return {};
    const auto at = active_links_.find({path.nodes[i + 1], path.nodes[i + 2]});
    if (at == active_links_.end() || at->second.from_face != path.nodes[i] ||
        at->second.to_face != path.nodes[i + 3])
      return {};
    auto link = at->second.traversal;
    if (policy) {
      const auto cost = policy->ActionCost(link.action);
      if (!cost)
        return {};
      link.additional_cost += *cost;
    }
    if (!leg(link.from, link))
      return {};
    origin = link.to;
    i += 3;
    walk.nodes.assign(1, path.nodes[i]);
  }
  if (!leg(goal, std::nullopt))
    return {};
  return output;
}
} // namespace nexora::ai
