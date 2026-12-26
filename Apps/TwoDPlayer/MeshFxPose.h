#pragma once
#include "Nexora/TwoD/Scene.h"
#include <algorithm>
#include <cmath>

namespace nexora::player::detail {
struct MeshFxPose final {
  using Vector = std::array<double, 3>;
  runtime::TransformMatrix matrix;
  Vector light{};
  double ambient{};

  static std::optional<MeshFxPose> Prepare(const NexoraMeshFxInstanceV1 &instance) {
    const auto &p = instance.translation;
    const auto &q = instance.rotation;
    const auto scale = instance.scale;
    if (scale <= 0 || !(instance.ambient >= 0 && instance.ambient <= 1) ||
        (instance.flags & ~(NEXORA_MESH_FX_UNLIT | NEXORA_MESH_FX_INDEPENDENT)))
      return {};
    for (float channel : instance.emission)
      if (!(channel >= 0 && channel <= 1000000))
        return {};
    const auto pose = runtime::NormalizedTransform(
        {p[0], p[1], p[2], q[0], q[1], q[2], q[3], scale, scale, scale});
    if (!pose)
      return {};
    MeshFxPose result{runtime::ToMatrix(*pose), {}, instance.ambient};
    const auto &l = instance.light;
    const double length = std::hypot(double(l[0]), double(l[1]), double(l[2]));
    if (!std::isfinite(length))
      return {};
    if (length == 0)
      result.ambient = 1;
    else {
      // Move the light into object space once. Uniform scale cancels out.
      for (unsigned i = 0; i < 3; ++i) {
        const auto *axis = result.matrix.data() + 4 * i;
        result.light[i] = (axis[0] * l[0] + axis[1] * l[1] + axis[2] * l[2]) / (length * scale);
      }
    }
    return result;
  }

  static constexpr Vector FaceNormal(const twod::MeshFxTriangles::value_type &face) {
    const auto &[a, b, c] = face;
    const double x = double(b.x) - a.x, y = double(b.y) - a.y, z = double(b.z) - a.z;
    const double u = double(c.x) - a.x, v = double(c.y) - a.y, w = double(c.z) - a.z;
    return {y * w - z * v, z * u - x * w, x * v - y * u};
  }

  constexpr bool Apply(NexoraMeshFxVertexV1 &vertex, const Vector &normal, double length) const {
    const double x = vertex.x, y = vertex.y, z = vertex.z;
    const auto coordinate = [&](unsigned i) {
      return x * matrix[i] + y * matrix[i + 4] + z * matrix[i + 8] + matrix[i + 12];
    };
    const double wx = coordinate(0), wy = coordinate(1), wz = coordinate(2);
    if (!(wx >= -1e12 && wx <= 1e12 && wy >= -1e12 && wy <= 1e12 && wz >= -1e12 && wz <= 1e12))
      return false;
    vertex.x = float(wx);
    vertex.y = float(wy);
    vertex.z = float(wz);
    if (ambient < 1 && length > 0) {
      const double dot = light[0] * normal[0] + light[1] * normal[1] + light[2] * normal[2];
      const double factor = ambient + (1 - ambient) * std::clamp(dot / length, 0., 1.);
      auto color = vertex.rgba & 0xff000000u;
      for (unsigned shift = 0; shift < 24; shift += 8)
        color |= std::uint32_t(((vertex.rgba >> shift) & 255u) * factor + .5) << shift;
      vertex.rgba = color;
    }
    return true;
  }

  bool Transform(twod::MeshFxTriangles &triangles, const float *normals) const {
    for (auto &face : triangles) {
      auto normal = FaceNormal(face);
      double length = std::hypot(normal[0], normal[1], normal[2]);
      for (auto &vertex : face) {
        if (normals) {
          normal = {normals[0], normals[1], normals[2]};
          normals += 3;
          length = std::hypot(normal[0], normal[1], normal[2]);
          if (!std::isfinite(length) || length == 0)
            return false;
        }
        if (!Apply(vertex, normal, length))
          return false;
      }
    }
    return true;
  }
};
} // namespace nexora::player::detail
