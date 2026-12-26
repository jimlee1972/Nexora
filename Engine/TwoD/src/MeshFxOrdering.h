#pragma once

#include "Nexora/TwoD/Scene.h"
#include <algorithm>
#include <cmath>

namespace nexora::twod::detail {
namespace meshfx {
using Vertex = NexoraMeshFxVertexV1;
using Triangle = MeshFxTriangles::value_type;

// Region-local UVs remain attached to their original draw through every partition.
struct Face {
  Triangle vertices;
  std::size_t source{};
};
using Faces = std::vector<Face>;

struct Plane {
  double x, y, z;
  Vertex origin;

  double Distance(const Vertex &v) const {
    return x * (double(v.x) - origin.x) + y * (double(v.y) - origin.y) +
           z * (double(v.z) - origin.z);
  }
};

inline Plane Through(const Triangle &t) {
  const auto &[a, b, c] = t;
  const double bx = double(b.x) - a.x, by = double(b.y) - a.y, bz = double(b.z) - a.z;
  const double cx = double(c.x) - a.x, cy = double(c.y) - a.y, cz = double(c.z) - a.z;
  return {by * cz - bz * cy, bz * cx - bx * cz, bx * cy - by * cx, a};
}

constexpr Vertex Intersect(const Vertex &a, const Vertex &b, double da, double db) {
  // Always evaluate shared edges from the negative side, regardless of winding.
  if (da > 0)
    return Intersect(b, a, db, da);
  const double t = da / (da - db);
  const auto mix = [t](float x, float y) { return float(std::lerp(double(x), double(y), t)); };
  std::uint32_t color = 0;
  for (unsigned shift = 0; shift < 32; shift += 8) {
    const auto x = (a.rgba >> shift) & 255u, y = (b.rgba >> shift) & 255u;
    color |= std::uint32_t(std::lerp(double(x), double(y), t) + 0.5) << shift;
  }
  return {mix(a.x, b.x), mix(a.y, b.y), mix(a.z, b.z), mix(a.u, b.u), mix(a.v, b.v), color};
}

// A triangle cut by one plane produces a triangle and either a triangle or a quad.
constexpr void Split(const Face &face, const std::array<double, 3> &distance, Faces &negative,
                     Faces &positive) {
  const auto &triangle = face.vertices;
  std::array<Vertex, 4> left{}, right{};
  std::size_t l = 0, r = 0;
  for (std::size_t i = 0; i < 3; ++i) {
    const auto j = (i + 1) % 3;
    if (distance[i] <= 0)
      left[l++] = triangle[i];
    if (distance[i] >= 0)
      right[r++] = triangle[i];
    if (distance[i] * distance[j] < 0) {
      const auto v = Intersect(triangle[i], triangle[j], distance[i], distance[j]);
      left[l++] = right[r++] = v;
    }
  }
  for (std::size_t i = 2; i < l; ++i)
    negative.push_back({{left[0], left[i - 1], left[i]}, face.source});
  for (std::size_t i = 2; i < r; ++i)
    positive.push_back({{right[0], right[i - 1], right[i]}, face.source});
}

struct Ordering {
  double sine, cosine;
  std::size_t splits;
  Faces output{};

  void ByDepth(const Faces &input) {
    struct Key {
      double depth;
      const Face *triangle;
    };
    std::vector<Key> faces;
    faces.reserve(input.size());
    for (const auto &triangle : input) {
      double depth = 0;
      for (const auto &v : triangle.vertices)
        depth += v.z + sine * v.x - cosine * v.y;
      faces.push_back({depth, &triangle});
    }
    std::stable_sort(faces.begin(), faces.end(),
                     [](const Key &a, const Key &b) { return a.depth < b.depth; });
    for (const auto &face : faces)
      output.push_back(*face.triangle);
  }

  void Visit(const Faces &input, unsigned level) {
    if (input.size() < 2) {
      if (!input.empty())
        output.push_back(input.front());
      return;
    }
    if (input.size() > 512 || level >= 24 || !splits)
      return ByDepth(input);

    const auto &pivot = input[(input.size() - 1) / 2];
    const auto plane = Through(pivot.vertices);
    // Camera XY rotation followed by lifting screen Y by Z leaves this ray
    // toward the viewer. The sign selects traversal order for either winding.
    const double facing = plane.x * sine - plane.y * cosine + plane.z;
    const double norm = std::hypot(plane.x, plane.y, plane.z);
    if (std::abs(facing) <= norm * 1e-8)
      return ByDepth(input);

    Faces negative, positive, coplanar;
    for (const auto &triangle : input) {
      std::array<double, 3> distance{};
      if (&triangle != &pivot) {
        for (std::size_t i = 0; i < 3; ++i) {
          const auto d = plane.Distance(triangle.vertices[i]);
          distance[i] = std::abs(d) <= norm * 1e-7 ? 0 : d;
        }
      }
      const auto [low, high] = std::minmax_element(distance.begin(), distance.end());
      if (*low < 0 && *high > 0) {
        if (!splits)
          return ByDepth(input);
        --splits;
        Split(triangle, distance, negative, positive);
      } else if (*low < 0)
        negative.push_back(triangle);
      else if (*high > 0)
        positive.push_back(triangle);
      else
        coplanar.push_back(triangle);
    }
    if (facing < 0)
      negative.swap(positive);
    Visit(negative, level + 1);
    output.insert(output.end(), coplanar.begin(), coplanar.end());
    Visit(positive, level + 1);
  }
};
} // namespace meshfx

inline meshfx::Faces OrderMeshFaces(const meshfx::Faces &input, double sine, double cosine) {
  // Each split adds at most two triangles. Bound the entire group to three times its input.
  meshfx::Ordering order{sine, cosine, input.size()};
  order.output.reserve(input.size());
  order.Visit(input, 0);
  return std::move(order.output);
}
} // namespace nexora::twod::detail
