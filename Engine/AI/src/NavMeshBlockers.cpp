#include "NavMeshBlockers.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace nexora::ai::detail {
namespace {
using Wide = long double;
using Axis = std::array<Wide, 3>;
using Point = std::array<double, 3>;
constexpr auto Infinity = std::numeric_limits<Wide>::infinity();
struct Interval final {
  Wide low, high;
};
Interval Project(const Point &point, const Axis &axis) noexcept {
  Interval sum{0, 0};
  for (unsigned i = 0; i < 3; ++i) {
    const auto product = Wide(point[i]) * axis[i];
    sum.low = std::nextafter(sum.low + std::nextafter(product, -Infinity), -Infinity);
    sum.high = std::nextafter(sum.high + std::nextafter(product, Infinity), Infinity);
  }
  return sum;
}
Axis Difference(const Point &a, const Point &b) noexcept {
  return {Wide(a[0]) - b[0], Wide(a[1]) - b[1], Wide(a[2]) - b[2]};
}
Axis Cross(const Axis &a, const Axis &b) noexcept {
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
} // namespace
bool NavMeshBlockerIntersects(const NavMeshBlocker &box, Vec3 a, Vec3 b, Vec3 c) noexcept {
  const Point minimum{box.minimum.x, box.minimum.y, box.minimum.z},
      maximum{box.maximum.x, box.maximum.y, box.maximum.z};
  const std::array<Point, 3> triangle{Point{a.x, a.y, a.z}, Point{b.x, b.y, b.z},
                                      Point{c.x, c.y, c.z}};
  for (unsigned axis = 0; axis < 3; ++axis)
    if ((std::max)({triangle[0][axis], triangle[1][axis], triangle[2][axis]}) < minimum[axis] ||
        (std::min)({triangle[0][axis], triangle[1][axis], triangle[2][axis]}) > maximum[axis])
      return false;
  for (const auto &p : triangle)
    if (p[0] >= minimum[0] && p[0] <= maximum[0] && p[1] >= minimum[1] && p[1] <= maximum[1] &&
        p[2] >= minimum[2] && p[2] <= maximum[2])
      return true;
  const auto separate = [&](const Axis &axis) {
    if (axis[0] == 0 && axis[1] == 0 && axis[2] == 0)
      return false;
    Interval surface{Infinity, -Infinity}, volume{Infinity, -Infinity};
    for (const auto &p : triangle) {
      const auto projection = Project(p, axis);
      surface.low = (std::min)(surface.low, projection.low);
      surface.high = (std::max)(surface.high, projection.high);
    }
    for (unsigned corner = 0; corner < 8; ++corner) {
      Point p{};
      for (unsigned i = 0; i < 3; ++i)
        p[i] = corner & (1U << i) ? maximum[i] : minimum[i];
      const auto projection = Project(p, axis);
      volume.low = (std::min)(volume.low, projection.low);
      volume.high = (std::max)(volume.high, projection.high);
    }
    // Any finite axis proving strict separation is sufficient, even if its normal was rounded.
    // Outward dot-product bounds prevent uncertainty from clearing an intersecting closed box.
    return surface.high < volume.low || volume.high < surface.low;
  };
  const std::array edges{Difference(triangle[1], triangle[0]), Difference(triangle[2], triangle[1]),
                         Difference(triangle[0], triangle[2])};
  if (separate(Cross(edges[0], edges[1])))
    return false;
  for (const auto &edge : edges)
    if (separate({0, edge[2], -edge[1]}) || separate({-edge[2], 0, edge[0]}) ||
        separate({edge[1], -edge[0], 0}))
      return false;
  return true;
}
} // namespace nexora::ai::detail
