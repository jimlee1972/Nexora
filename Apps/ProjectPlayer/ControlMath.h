#pragma once
#include "GameplayPlayer.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <sstream>
namespace nexora::player::control {
using Point = std::array<double, 3>;
using Matrix = runtime::TransformMatrix;
inline Point Add(Point a, Point b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
inline Point Sub(Point a, Point b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
inline Point Mul(Point a, double s) { return {a[0] * s, a[1] * s, a[2] * s}; }
inline double Inner(Point a, Point b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
inline Point Cross(Point a, Point b) {
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
inline double Length(Point v) { return std::sqrt(Inner(v, v)); }
inline bool Unit(Point &v) {
  auto magnitude = Length(v);
  if (!std::isfinite(magnitude) || magnitude < 1e-12)
    return false;
  v = Mul(v, 1 / magnitude);
  return true;
}
inline Point Axis(unsigned i) {
  Point axis{};
  axis[i] = 1;
  return axis;
}
inline Point Column(const Matrix &m, unsigned i) { return {m[4 * i], m[4 * i + 1], m[4 * i + 2]}; }
inline Point Direction(const Matrix &m, Point v) {
  return Add(Add(Mul(Column(m, 0), v[0]), Mul(Column(m, 1), v[1])), Mul(Column(m, 2), v[2]));
}
inline Point TransposeDirection(const Matrix &m, Point v) {
  return {Inner(Column(m, 0), v), Inner(Column(m, 1), v), Inner(Column(m, 2), v)};
}
inline std::optional<Matrix> Inverse(const Matrix &m) {
  auto x = Column(m, 0), y = Column(m, 1), z = Column(m, 2);
  double det = Inner(x, Cross(y, z));
  if (!std::isfinite(det) || std::abs(det) < 1e-15)
    return {};
  auto a = Mul(Cross(y, z), 1 / det), b = Mul(Cross(z, x), 1 / det), c = Mul(Cross(x, y), 1 / det);
  auto t = Column(m, 3);
  return Matrix{a[0], b[0], c[0], 0, a[1],         b[1],         c[1],         0,
                a[2], b[2], c[2], 0, -Inner(a, t), -Inner(b, t), -Inner(c, t), 1};
}
inline void VectorJson(std::ostream &out, Point v) {
  out << '[' << v[0] << ',' << v[1] << ',' << v[2] << ']';
}
template <class T> void SaveValues(std::ostream &out, const T &values) {
  for (auto v : values)
    out << ' ' << v;
}
using Id = runtime::Id;
inline bool End(std::istream &in) { return !in.fail() && (in >> std::ws).eof(); }
template <class T, std::size_t N> bool Read(std::istream &in, std::array<T, N> &values) {
  for (auto &v : values)
    if (!(in >> v) || !std::isfinite(v) || std::abs(v) > 1e6)
      return false;
  return true;
}
inline bool Bounded(double v, double maximum) { return std::isfinite(v) && v >= 0 && v <= maximum; }

inline void WritePose(std::ostream &out, const runtime::Transform &t) {
  SaveValues(out, std::array{t.x, t.y, t.z, t.qx, t.qy, t.qz, t.qw, t.sx, t.sy, t.sz});
}
inline bool ReadPose(std::istream &in, runtime::Transform &t) {
  if (!(in >> t.x >> t.y >> t.z >> t.qx >> t.qy >> t.qz >> t.qw >> t.sx >> t.sy >> t.sz))
    return false;
  return std::abs(t.qx * t.qx + t.qy * t.qy + t.qz * t.qz + t.qw * t.qw - 1) < 1e-5 &&
         runtime::IsValidTransform(t);
}
} // namespace nexora::player::control
