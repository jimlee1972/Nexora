#pragma once
#include "ControlMath.h"

namespace nexora::player::control {
// Linear velocity and angular momentum are in world space. Inertia is diagonal
// in body space and is transformed back at each fixed step.
class Dynamics {
protected:
  struct Body {
    double radius{};
    Point extent{}, velocity{};
    double gravity{};
    bool dynamic{}, trigger{};
    double mass = 1, damping{}, friction = 0.5, restitution{};
    Point momentum{}, torque{};
    runtime::Transform rotation{};
    Matrix orientation = runtime::ToMatrix({});
    double Weight() const { return dynamic ? 1 / mass : 0.; }
    Point InverseInertia(Point v) const {
      if (!dynamic)
        return {};
      if (radius)
        return Mul(v, 2.5 / (mass * radius * radius));
      auto local = TransposeDirection(orientation, v);
      for (unsigned i = 0; i < 3; ++i) {
        auto a = extent[(i + 1) % 3], b = extent[(i + 2) % 3];
        local[i] *= 3. / (mass * std::max(1.e-12, a * a + b * b));
      }
      return Direction(orientation, local);
    }
    Point Speed(Point r) const { return Add(velocity, Cross(InverseInertia(momentum), r)); }
    void Impulse(Point impulse, Point r) {
      if (!dynamic)
        return;
      velocity = Add(velocity, Mul(impulse, Weight()));
      momentum = Add(momentum, Cross(r, impulse));
    }
    void Orient(const runtime::Transform &t) {
      runtime::Transform q{};
      q.qx = t.qx;
      q.qy = t.qy;
      q.qz = t.qz;
      q.qw = t.qw;
      rotation = q;
      orientation = runtime::ToMatrix(q);
    }
    runtime::Transform Integrate(runtime::Transform t, double dt) const {
      auto omega = InverseInertia(momentum);
      auto speed = Length(omega);
      if (speed < 1e-12)
        return t;
      auto angle = speed * dt / 2.;
      auto delta = Mul(omega, std::sin(angle) / speed);
      Point old{t.qx, t.qy, t.qz};
      auto q = Add(Add(Mul(old, std::cos(angle)), Mul(delta, t.qw)), Cross(delta, old));
      t.qx = q[0];
      t.qy = q[1];
      t.qz = q[2];
      t.qw = std::cos(angle) * t.qw - Inner(delta, old);
      return t;
    }
  };
  struct Joint {
    Id a{}, b{};
    std::string kind;
    Point anchorA{}, anchorB{}, axisA{}, axisB{};
    double distance{};
  };
  std::map<Id, Body> bodies_;
  std::map<Id, Joint> joints_;
  void PruneJoints() {
    std::erase_if(joints_, [&](auto &entry) {
      auto &j = entry.second;
      return !bodies_.contains(j.a) || !bodies_.contains(j.b);
    });
  }
  static void Constrain(Body &a, Body &b, Point ra, Point rb, Point n, double error, bool angular) {
    auto ja = angular ? n : Cross(ra, n), jb = angular ? n : Cross(rb, n);
    auto inverse = Inner(ja, a.InverseInertia(ja)) + Inner(jb, b.InverseInertia(jb));
    if (!angular)
      inverse += a.Weight() + b.Weight();
    if (inverse <= 1e-15)
      return;
    auto relative = angular ? Sub(b.InverseInertia(b.momentum), a.InverseInertia(a.momentum))
                            : Sub(b.Speed(rb), a.Speed(ra));
    double lambda = -(Inner(relative, n) + std::clamp(error * 15., -1000., 1000.)) / inverse;
    auto impulse = Mul(n, lambda);
    if (angular) {
      if (a.dynamic)
        a.momentum = Sub(a.momentum, impulse);
      if (b.dynamic)
        b.momentum = Add(b.momentum, impulse);
    } else {
      a.Impulse(Mul(impulse, -1), ra);
      b.Impulse(impulse, rb);
    }
  }
  void Solve(const std::map<Id, Point> &centers) {
    for (unsigned pass = 0; pass < 12; ++pass)
      for (auto &[key, j] : joints_) {
        auto &a = bodies_.at(j.a), &b = bodies_.at(j.b);
        auto ra = Direction(a.orientation, j.anchorA), rb = Direction(b.orientation, j.anchorB);
        auto d = Sub(Add(centers.at(j.b), rb), Add(centers.at(j.a), ra));
        if (j.kind == "distance" && j.distance > 0) {
          double length = Length(d);
          Constrain(a, b, ra, rb, length > 1e-12 ? Mul(d, 1 / length) : Axis(0),
                    length - j.distance, false);
        } else {
          for (unsigned i = 0; i < 3; ++i)
            Constrain(a, b, ra, rb, Axis(i), d[i], false);
        }
        if (j.kind == "hinge") {
          auto x = Direction(a.orientation, j.axisA), y = Direction(b.orientation, j.axisB);
          auto u = Cross(x, Axis(std::abs(x[0]) < 0.8 ? 0 : 1));
          if (!Unit(u))
            continue;
          auto v = Cross(x, u), error = Cross(x, y);
          double angle = std::atan2(Length(error), Inner(x, y));
          if (!Unit(error))
            error = u;
          for (auto axis : {u, v})
            Constrain(a, b, ra, rb, axis, angle * Inner(error, axis), true);
        }
      }
  }
  bool DynamicsCommand(const std::string &op, std::istream &in, std::ostream &out,
                       const runtime::World &world) {
    Id id{};
    if (!(in >> id) || !id)
      return false;
    if (op == "physics3d_surface") {
      double friction{}, restitution{};
      if (!bodies_.contains(id) || !(in >> friction >> restitution) || !End(in) ||
          !Bounded(friction, 4) || !Bounded(restitution, 1))
        return false;
      auto &body = bodies_.at(id);
      body.friction = friction;
      body.restitution = restitution;
      return true;
    }
    if (op == "physics3d_joint_remove")
      return End(in) && joints_.erase(id);
    if (op == "physics3d_joint") {
      Joint j;
      if (!(in >> j.kind >> j.a >> j.b) || j.a == j.b || !bodies_.contains(j.a) ||
          !bodies_.contains(j.b) || (!joints_.contains(id) && joints_.size() >= 128) ||
          !Read(in, j.anchorA) || !Read(in, j.anchorB))
        return false;
      auto &a = bodies_.at(j.a), &b = bodies_.at(j.b);
      if ((!a.dynamic && !b.dynamic) || a.trigger || b.trigger)
        return false;
      if (j.kind == "distance") {
        if (!(in >> j.distance) || !Bounded(j.distance, 1e6))
          return false;
      } else if (j.kind == "hinge") {
        if (!Read(in, j.axisA) || !Read(in, j.axisB) || !Unit(j.axisA) || !Unit(j.axisB))
          return false;
      } else if (j.kind != "ball")
        return false;
      if (!End(in))
        return false;
      joints_[id] = j;
      return true;
    }
    if (op == "physics3d_joint_status") {
      if (!End(in) || !joints_.contains(id))
        return false;
      const auto &j = joints_.at(id);
      auto anchor = [&](Id target, Point local) {
        auto &t = world.FindEntity(target)->transform;
        auto &body = bodies_.at(target);
        body.Orient(t);
        return Add(Point{t.x, t.y, t.z}, Direction(body.orientation, local));
      };
      auto pa = anchor(j.a, j.anchorA), pb = anchor(j.b, j.anchorB);
      out << R"(,"kind":")" << j.kind << R"(","anchorA":)";
      VectorJson(out, pa);
      out << R"(,"anchorB":)";
      VectorJson(out, pb);
      out << R"(,"error":)" << Length(Sub(pb, pa)) - j.distance;
      if (j.kind == "hinge")
        out << R"(,"axisCosine":)"
            << Inner(Direction(bodies_.at(j.a).orientation, j.axisA),
                     Direction(bodies_.at(j.b).orientation, j.axisB));
      return true;
    }
    if (!bodies_.contains(id) || !bodies_.at(id).dynamic)
      return false;
    auto &b = bodies_.at(id);
    if (op == "physics3d_impulse") {
      Point impulse, offset;
      if (!Read(in, impulse) || !Read(in, offset) || !End(in))
        return false;
      b.Impulse(impulse, offset);
      return true;
    }
    if (op == "physics3d_angular") {
      Body next = b;
      if (!(in >> next.mass) || !Bounded(next.mass, 1e6) || next.mass < 0.001 ||
          !Read(in, next.momentum) || !Read(in, next.torque) || !(in >> next.damping) ||
          !Bounded(next.damping, 1000) || !End(in))
        return false;
      b = next;
      return true;
    }
    return false;
  }
};
} // namespace nexora::player::control
