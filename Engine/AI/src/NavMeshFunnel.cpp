#include "Nexora/AI/NavMeshStreaming.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>

namespace nexora::ai {
namespace {
using Wide = long double;
Wide Cross(Wide ax, Wide az, Wide bx, Wide bz) { return ax * bz - az * bx; }
Wide Turn(Vec3 a, Vec3 b, Vec3 c) {
  return Cross(Wide{b.x} - a.x, Wide{b.z} - a.z, Wide{c.x} - a.x, Wide{c.z} - a.z);
}
bool SameXZ(Vec3 a, Vec3 b) { return a.x == b.x && a.z == b.z; }
struct Corner final {
  Vec3 point;
  std::size_t portal;
};
// The corridor has already been validated. Restart scans are explicitly capped: no unbounded
// quadratic traversal on caller-supplied geometry. Failure never publishes a partial path.
std::optional<std::vector<Corner>> Pull(std::span<const std::array<Vec3, 2>> portals) {
  std::vector<Corner> corners{{portals.front()[0], 0}};
  auto apex = portals.front()[0], left = apex, right = apex;
  std::size_t apex_index = 0, left_index = 0, right_index = 0;
  const auto budget = 8 * portals.size();
  std::size_t scans = 0;
  for (std::size_t i = 1; i < portals.size(); ++i) {
    if (++scans > budget)
      return {};
    const auto next_left = portals[i][0], next_right = portals[i][1];
    if (Turn(apex, right, next_right) >= 0) {
      if (SameXZ(apex, right) || Turn(apex, left, next_right) < 0) {
        right = next_right;
        right_index = i;
      } else {
        if (left_index <= apex_index)
          return {};
        corners.push_back({left, left_index});
        apex = left;
        apex_index = left_index;
        left = right = apex;
        left_index = right_index = apex_index;
        i = apex_index;
        continue;
      }
    }
    if (Turn(apex, left, next_left) <= 0) {
      if (SameXZ(apex, left) || Turn(apex, right, next_left) > 0) {
        left = next_left;
        left_index = i;
      } else {
        if (right_index <= apex_index)
          return {};
        corners.push_back({right, right_index});
        apex = right;
        apex_index = right_index;
        left = right = apex;
        left_index = right_index = apex_index;
        i = apex_index;
      }
    }
  }
  if (corners.back().portal != portals.size() - 1)
    corners.push_back({portals.back()[0], portals.size() - 1});
  return corners;
}
// Intersect a pulled XZ segment with each ordered portal, preserving the edge's actual Y.
// Collinear/touching portals select the earliest monotonic intersection. Tolerances apply only
// to dimensionless segment parameters; no world-space seam widening or obstacle clearance.
std::optional<Vec3> Crossing(Vec3 a, Vec3 b, const std::array<Vec3, 2> &edge, Wide &previous) {
  constexpr Wide tolerance = 1e-10L;
  const auto p = edge[0], q = edge[1];
  const Wide dx = Wide{b.x} - a.x, dz = Wide{b.z} - a.z;
  const Wide ex = Wide{q.x} - p.x, ez = Wide{q.z} - p.z;
  const Wide px = Wide{p.x} - a.x, pz = Wide{p.z} - a.z;
  const auto denominator = Cross(dx, dz, ex, ez);
  Wide t{}, u{};
  if (denominator != 0) {
    t = Cross(px, pz, ex, ez) / denominator;
    u = Cross(px, pz, dx, dz) / denominator;
  } else {
    if (Cross(px, pz, dx, dz) != 0)
      return {};
    const auto length = dx * dx + dz * dz;
    const auto edge_length = ex * ex + ez * ez;
    if (edge_length == 0)
      return {};
    if (length == 0) {
      t = previous;
      u = (-px * ex - pz * ez) / edge_length;
      // A zero-length segment cannot intersect an offset parallel edge.
      if (Cross(px, pz, ex, ez) != 0)
        return {};
    } else {
      const auto first = (px * dx + pz * dz) / length;
      const auto second = first + (ex * dx + ez * dz) / length;
      t = (std::max)(previous, (std::min)(first, second));
      if (t > (std::max)(first, second) + tolerance)
        return {};
      u = ((t * dx - px) * ex + (t * dz - pz) * ez) / edge_length;
    }
  }
  if (!std::isfinite(t) || !std::isfinite(u) || t < previous - tolerance || t < -tolerance ||
      t > 1 + tolerance || u < -tolerance || u > 1 + tolerance)
    return {};
  previous = (std::max)(previous, std::clamp(t, Wide{0}, Wide{1}));
  u = std::clamp(u, Wide{0}, Wide{1});
  if (u == 0)
    return p;
  if (u == 1)
    return q;
  return Vec3{static_cast<double>(Wide{p.x} + u * ex),
              static_cast<double>(Wide{p.y} + u * (Wide{q.y} - p.y)),
              static_cast<double>(Wide{p.z} + u * ez)};
}
// Remove only numerically collinear forward 3D points. In particular, an XZ-straight terrain
// ridge remains a waypoint. Coordinate ULPs account for rounding lifted crossings at large origins;
// neither this nor the relative tolerance is an agent clearance or a widened portal.
void Append(std::vector<Vec3> &points, Vec3 point) {
  if (!points.empty() && points.back() == point)
    return;
  while (points.size() >= 2) {
    const auto a = points[points.size() - 2], b = points.back();
    const Wide ux = Wide{b.x} - a.x, uy = Wide{b.y} - a.y, uz = Wide{b.z} - a.z;
    const Wide vx = Wide{point.x} - b.x, vy = Wide{point.y} - b.y, vz = Wide{point.z} - b.z;
    const auto u2 = ux * ux + uy * uy + uz * uz, v2 = vx * vx + vy * vy + vz * vz;
    const auto coordinate =
        (std::max)({Wide{1}, std::abs(Wide{a.x}), std::abs(Wide{a.y}), std::abs(Wide{a.z}),
                    std::abs(Wide{b.x}), std::abs(Wide{b.y}), std::abs(Wide{b.z}),
                    std::abs(Wide{point.x}), std::abs(Wide{point.y}), std::abs(Wide{point.z})});
    const auto tolerance = 16 * std::numeric_limits<double>::epsilon() * coordinate +
                           1e-12L * (std::sqrt(u2) + std::sqrt(v2));
    const auto chord2 = (ux + vx) * (ux + vx) + (uy + vy) * (uy + vy) + (uz + vz) * (uz + vz);
    const auto cx = uy * vz - uz * vy, cy = uz * vx - ux * vz, cz = ux * vy - uy * vx;
    if (ux * vx + uy * vy + uz * vz < 0 ||
        cx * cx + cy * cy + cz * cz > tolerance * tolerance * chord2)
      break;
    points.pop_back();
  }
  points.push_back(point);
}
} // namespace

std::optional<NavMeshSurfacePath> StreamedNavMesh::ResolveFunnel(const NavigationPath &path,
                                                                 Vec3 start, Vec3 goal) const {
  if (path.traversal_policy || path.generation != world_.Generation() || path.nodes.empty() ||
      path.nodes.size() > MaximumResidentNavTiles * MaximumNavTileTriangles)
    return {};
  const auto first = Project(path.nodes.front(), start), last = Project(path.nodes.back(), goal);
  if (!first || !last)
    return {};
  std::set<NavNodeId> seen;
  std::vector<std::array<Vec3, 2>> portals{{*first, *first}};
  portals.reserve(path.nodes.size() + 1);
  for (std::size_t i = 0; i < path.nodes.size(); ++i) {
    if (!world_.FindNode(path.nodes[i]) || !seen.insert(path.nodes[i]).second)
      return {};
    if (i + 1 < path.nodes.size()) {
      const auto portal = portals_.find({path.nodes[i], path.nodes[i + 1]});
      if (portal == portals_.end())
        return {};
      portals.push_back(portal->second);
    }
  }
  portals.push_back({*last, *last});
  const auto corners = Pull(portals);
  if (!corners)
    return {};
  NavMeshSurfacePath result{path.generation, {*first}};
  result.waypoints.reserve(path.nodes.size() + corners->size());
  for (std::size_t i = 1; i < corners->size(); ++i) {
    const auto &a = (*corners)[i - 1], &b = (*corners)[i];
    Wide previous = 0;
    for (std::size_t portal = a.portal + 1; portal <= b.portal && portal < path.nodes.size();
         ++portal) {
      const auto crossing = Crossing(a.point, b.point, portals[portal], previous);
      // The retained portal is an exact shared 3D edge of both adjacent convex faces. Reprojecting
      // its rounded interpolation through Locate's barycentric tolerance would spuriously reject
      // valid small faces at large world origins, and is unnecessary for surface ownership.
      if (!crossing)
        return {};
      Append(result.waypoints, *crossing);
    }
    Append(result.waypoints, b.point);
  }
  return result;
}
} // namespace nexora::ai
