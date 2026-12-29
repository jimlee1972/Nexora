#pragma once
#include "ControlDynamics.h"
#include <set>

namespace nexora::player::control {
// Normals point from A to B. A positive gap separates the two support planes.
// All queries and solver passes use the same world-space primitives.
class Contacts : protected Dynamics {
  static constexpr double tolerance = 1e-9;
  struct Contact {
    Point normal{}, point{};
    double gap{};
  };
  static double Projection(const Body &b, Point n) {
    double radius = b.radius;
    for (unsigned i = 0; i < 3; ++i)
      radius += std::abs(Inner(n, Column(b.orientation, i))) * b.extent[i];
    return radius;
  }
  static Point Clamp(Point local, Point extent) {
    for (unsigned i = 0; i < 3; ++i)
      local[i] = std::clamp(local[i], -extent[i], extent[i]);
    return local;
  }
  static Contact BoxSphere(const Body &box, Point p, Point q, double radius) {
    auto local = TransposeDirection(box.orientation, Sub(q, p));
    auto closest = Clamp(local, box.extent);
    auto n = Sub(local, closest);
    auto distance = Length(n);
    if (!Unit(n)) {
      // A center inside the box exits through the nearest face.
      distance = -std::numeric_limits<double>::infinity();
      for (unsigned i = 0; i < 3; ++i) {
        double gap = std::abs(local[i]) - box.extent[i];
        if (gap > distance) {
          distance = gap;
          n = Mul(Axis(i), std::copysign(1., local[i]));
        }
      }
    }
    auto normal = Direction(box.orientation, n);
    return {normal, Sub(q, Mul(normal, radius)), distance - radius};
  }
  // Project a seed alternately onto the two support features.
  // A face has two free coordinates, an edge one and a vertex none.
  static Point Support(const Body &b, Point center, Point target, Point n) {
    auto x = Clamp(TransposeDirection(b.orientation, Sub(target, center)), b.extent);
    for (unsigned i = 0; i < 3; ++i) {
      auto d = Inner(n, Column(b.orientation, i));
      if (std::abs(d) > 1e-9)
        x[i] = std::copysign(b.extent[i], d);
    }
    return Add(center, Direction(b.orientation, x));
  }
  static Contact Boxes(const Body &a, const Body &b, Point p, Point q) {
    Contact c;
    c.gap = -std::numeric_limits<double>::infinity();
    auto test = [&](Point axis) {
      if (!Unit(axis))
        return;
      auto distance = Inner(Sub(q, p), axis);
      auto gap = std::abs(distance) - Projection(a, axis) - Projection(b, axis);
      if (gap > c.gap) {
        c.gap = gap;
        c.normal = distance < 0 ? Mul(axis, -1) : axis;
      }
    };
    for (unsigned i = 0; i < 3; ++i) {
      test(Column(a.orientation, i));
      test(Column(b.orientation, i));
    }
    for (unsigned i = 0; i < 3; ++i)
      for (unsigned j = 0; j < 3; ++j)
        test(Cross(Column(a.orientation, i), Column(b.orientation, j)));
    if (c.gap <= tolerance) {
      // Center a resting object on its support even far from the floor's origin.
      Point x = a.dynamic == b.dynamic ? Mul(Add(p, q), .5) : (a.dynamic ? p : q), y{};
      for (unsigned i = 0; i < 6; ++i) {
        y = Support(b, q, x, Mul(c.normal, -1));
        x = Support(a, p, y, c.normal);
      }
      c.point = Mul(Add(x, y), .5);
    }
    return c;
  }

protected:
  static Contact Measure(const Body &a, const Body &b, Point p, Point q) {
    if (!a.radius && !b.radius)
      return Boxes(a, b, p, q);
    if (!a.radius)
      return BoxSphere(a, p, q, b.radius);
    if (!b.radius) {
      auto c = BoxSphere(b, q, p, a.radius);
      c.normal = Mul(c.normal, -1);
      return c;
    }
    auto n = Sub(q, p);
    auto d = Length(n);
    if (!Unit(n))
      n = Axis(0);
    return {n, Add(p, Mul(n, (d + a.radius - b.radius) * .5)), d - a.radius - b.radius};
  }
  // Transform the ray into the collider's orthonormal basis. Starting inside
  // returns distance zero and a zero normal, just like a sphere query.
  static std::optional<double> RayBox(const Body &b, Point p, Point origin, Point v, double maximum,
                                      Point &normal) {
    auto x = TransposeDirection(b.orientation, Sub(origin, p));
    auto d = TransposeDirection(b.orientation, v);
    double enter = 0, exit = maximum;
    normal = {};
    for (unsigned i = 0; i < 3; ++i) {
      if (std::abs(d[i]) < 1e-15) {
        if (std::abs(x[i]) > b.extent[i])
          return {};
        continue;
      }
      auto entryTime = (-b.extent[i] - x[i]) / d[i], exitTime = (b.extent[i] - x[i]) / d[i];
      if (entryTime > exitTime)
        std::swap(entryTime, exitTime);
      if (entryTime > enter) {
        enter = entryTime;
        normal = Mul(Column(b.orientation, i), -std::copysign(1., d[i]));
      }
      exit = std::min(exit, exitTime);
      if (enter > exit)
        return {};
    }
    return enter;
  }

private:
  struct Pair {
    Body &a, &b;
    Point &p, &q;
    double reach;
  };
  static double Sweep(const Pair &pair, double maxTime) {
    auto &[a, b, p, q, reach] = pair;
    const auto v = Sub(b.velocity, a.velocity);
    auto delta = Sub(q, p);
    auto limit = reach + Length(v) * maxTime;
    if (Inner(delta, delta) > limit * limit)
      return maxTime;
    // The integrator holds world angular velocity fixed over a proposed step.
    // Along a fixed separating normal n, any box point can close the gap at
    // no more than |omega x n| * circumradius. Spheres are rotation invariant.
    auto wa = a.radius ? Point{} : a.InverseInertia(a.momentum);
    auto wb = b.radius ? Point{} : b.InverseInertia(b.momentum);
    double ra = Length(a.extent), rb = Length(b.extent);
    Body probeA = a, probeB = b;
    double t = 0;
    for (unsigned i = 0; i < 32; ++i) {
      if (i) {
        if (wa != Point{})
          probeA.Orient(a.Integrate(a.rotation, t));
        if (wb != Point{})
          probeB.Orient(b.Integrate(b.rotation, t));
      }
      auto c = Measure(probeA, probeB, p, Add(q, Mul(v, t)));
      if (c.gap <= tolerance) {
        if (i)
          return t;
        // Already solved at the current time. Revisit persistent rotating
        // contacts before a complete turn can alias to the starting pose.
        double radians = Length(wa) + Length(wb);
        return radians > 0 ? std::min(maxTime, 0.05 / radians) : maxTime;
      }
      double closing =
          -Inner(c.normal, v) + ra * Length(Cross(wa, c.normal)) + rb * Length(Cross(wb, c.normal));
      if (closing <= 0)
        return maxTime;
      t += c.gap / closing;
      if (t >= maxTime)
        return maxTime;
    }
    // At the iteration bound only commit the proven safe interval.
    return t;
  }
  static bool Resolve(Pair &pair) {
    auto &[a, b, p, q, reach] = pair;
    auto delta = Sub(q, p);
    if (Inner(delta, delta) > reach * reach)
      return false;
    auto c = Measure(a, b, p, q);
    if (c.gap > tolerance)
      return false;
    auto n = c.normal, ra = Sub(c.point, p), rb = Sub(c.point, q);
    auto relative = [&] { return Sub(b.Speed(rb), a.Speed(ra)); };
    auto inverse = [&](Point axis) {
      auto x = Cross(ra, axis), y = Cross(rb, axis);
      return a.Weight() + b.Weight() + Inner(x, a.InverseInertia(x)) +
             Inner(y, b.InverseInertia(y));
    };
    auto apply = [&](Point impulse) {
      a.Impulse(Mul(impulse, -1), ra);
      b.Impulse(impulse, rb);
    };
    double speed = Inner(relative(), n);
    if (speed < -1e-10) {
      double restitution = std::max(a.restitution, b.restitution);
      double j = -(1 + restitution) * speed / inverse(n);
      apply(Mul(n, j));
      auto v = relative(), tangent = Sub(v, Mul(n, Inner(v, n)));
      const double slip = Length(tangent);
      if (Unit(tangent)) {
        double cap = j * std::sqrt(a.friction * b.friction);
        apply(Mul(tangent, -std::min(cap, slip / inverse(tangent))));
      }
    }
    if (c.gap < -tolerance) {
      auto correction = Mul(n, -c.gap / (a.Weight() + b.Weight()));
      p = Sub(p, Mul(correction, a.Weight()));
      q = Add(q, Mul(correction, b.Weight()));
    }
    return speed < -1e-10 || c.gap < -tolerance;
  }

protected:
  void AdvanceBodies(const runtime::World &world, std::map<Id, Point> &centers,
                     runtime::WorldCommandBuffer &writes) {
    std::set<std::pair<Id, Id>> connected;
    for (auto &[key, j] : joints_)
      connected.insert(std::minmax(j.a, j.b));
    std::vector<Pair> pairs;
    std::map<Id, runtime::Transform> poses;
    unsigned slices = 1;
    for (auto it = bodies_.begin(); it != bodies_.end(); ++it) {
      auto &[id, a] = *it;
      if (a.dynamic) {
        poses[id] = world.FindEntity(id)->transform;
        if (!a.radius) {
          auto speed = Length(a.InverseInertia(a.momentum));
          slices =
              std::max(slices, static_cast<unsigned>(std::clamp(std::ceil(speed / 6.), 1., 16.)));
        }
      }
      if (a.trigger)
        continue;
      for (auto next = std::next(it); next != bodies_.end(); ++next) {
        auto &[key, b] = *next;
        if (b.trigger || (!a.dynamic && !b.dynamic) || connected.contains({id, key}))
          continue;
        pairs.push_back({a, b, centers.at(id), centers.at(key),
                         a.radius + b.radius + Length(a.extent) + Length(b.extent) + tolerance});
      }
    }
    auto solve = [&] {
      for (unsigned pass = 0; pass < 8; ++pass) {
        bool changed = false;
        for (auto &pair : pairs)
          changed |= Resolve(pair);
        if (!changed)
          break;
      }
    };
    solve();
    for (unsigned slice = 0; slice < slices; ++slice) {
      double left = 1. / (60 * slices);
      // Bound impact work in dense piles. At saturation leave the unresolved
      // fraction unadvanced instead of tunnelling through a thin obstacle.
      for (unsigned step = 0; step < 32 && left > 1e-13; ++step) {
        double dt = left;
        for (auto &pair : pairs)
          dt = std::min(dt, Sweep(pair, dt));
        for (auto &[id, pose] : poses) {
          auto &b = bodies_.at(id);
          auto &p = centers.at(id);
          p = Add(p, Mul(b.velocity, dt));
          pose = b.Integrate(pose, dt);
          b.Orient(pose);
        }
        left -= dt;
        solve();
      }
    }
    for (auto &[id, pose] : poses) {
      auto &p = centers.at(id);
      writes.SetTransform(id, runtime::WithPosition(pose, p[0], p[1], p[2]));
    }
  }
};
} // namespace nexora::player::control
