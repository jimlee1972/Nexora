static physics2d::Handle PhysicsHandle(NexoraPhysics2DHandle value) {
  return {value.owner, value.index, value.generation};
}
static NexoraPhysics2DHandle PhysicsHandle(physics2d::Handle value) {
  return {value.owner, value.index, value.generation};
}
static physics2d::Vec2 PhysicsVector(NexoraPhysics2DVec2 value) { return {value.x, value.y}; }
static NexoraPhysics2DVec2 PhysicsVector(physics2d::Vec2 value) { return {value.x, value.y}; }
static std::optional<physics2d::Fixture> PhysicsFixture(const NexoraPhysics2DFixtureV1 &v) {
  if (v.kind > 4 || v.flags > 3 || v.vertex_count > 64)
    return {};
  physics2d::Fixture f;
  f.kind = static_cast<physics2d::ShapeKind>(v.kind);
  f.sensor = (v.flags & 1) != 0;
  f.loop = (v.flags & 2) != 0;
  f.center = PhysicsVector(v.center);
  f.halfExtent = PhysicsVector(v.half_extent);
  f.radius = v.radius;
  f.angle = v.angle;
  f.density = v.density;
  f.friction = v.friction;
  f.restitution = v.restitution;
  f.rollingResistance = v.rolling_resistance;
  f.tangentSpeed = v.tangent_speed;
  f.filter = {v.category, v.mask, v.group};
  f.vertices.reserve(v.vertex_count);
  for (std::uint32_t i = 0; i < v.vertex_count; ++i)
    f.vertices.push_back(PhysicsVector(v.vertices[i]));
  return physics2d::ValidateFixture(f) ? std::optional{std::move(f)} : std::nullopt;
}
static std::optional<physics2d::BodyDef> PhysicsBody(const NexoraPhysics2DBodyV1 &v) {
  if (v.type > 2 || v.flags > 31 || v.fixture_count > 64 || (v.fixture_count && !v.fixtures))
    return {};
  physics2d::BodyDef body;
  body.type = static_cast<physics2d::BodyType>(v.type);
  body.bullet = (v.flags & 1) != 0;
  body.fixedRotation = (v.flags & 2) != 0;
  body.enableSleep = (v.flags & 4) != 0;
  body.awake = (v.flags & 8) != 0;
  body.enabled = (v.flags & 16) != 0;
  body.velocity = PhysicsVector(v.velocity);
  body.angularVelocity = v.angular_velocity;
  body.linearDamping = v.linear_damping;
  body.angularDamping = v.angular_damping;
  body.gravityScale = v.gravity_scale;
  body.sleepThreshold = v.sleep_threshold;
  body.fixtures.clear();
  body.fixtures.reserve(v.fixture_count);
  for (std::uint32_t i = 0; i < v.fixture_count; ++i) {
    auto fixture = PhysicsFixture(v.fixtures[i]);
    if (!fixture)
      return {};
    body.fixtures.push_back(std::move(*fixture));
  }
  return physics2d::ValidateBody(body) ? std::optional{std::move(body)} : std::nullopt;
}
static bool PhysicsQueryValid(const NexoraPhysics2DQueryV1 &query) {
  if (query.flags > 1 || query.reserved)
    return false;
  for (float value : {query.from.x, query.from.y, query.to.x, query.to.y, query.angle})
    if (!std::isfinite(value) || std::abs(value) > 1000000)
      return false;
  return true;
}
static physics2d::QueryFilter PhysicsFilter(const NexoraPhysics2DQueryV1 &v) {
  return {{v.category, v.mask, v.group}, PhysicsHandle(v.exclude), (v.flags & 1) != 0};
}
static bool PhysicsLive(PhysicsSession &session, NexoraPhysics2DHandle handle) {
  return session.Solver() && session.Describe(PhysicsHandle(handle)).has_value();
}
NexoraPhysics2DApiV1 PhysicsApi() {
  NexoraPhysics2DApiV1 api{};
  api.struct_size = sizeof(api);
  api.abi_version = 1;
  api.context = this;
  api.set_entity_body = [](void *p, uint64_t id, const NexoraPhysics2DBodyV1 *config,
                           NexoraPhysics2DHandle *output) {
    return Call(p, [&](auto &s) -> int32_t {
      if (!output || !s.Live(id))
        return Invalid;
      auto *session = s.Physics();
      if (!session)
        return Unsupported;
      std::optional<physics2d::BodyDef> definition;
      if (config) {
        definition = PhysicsBody(*config);
        if (!definition)
          return Invalid;
      }
      if (!session->SetEntityBody(*s.Scene(id), id, std::move(definition), s.PhysicsScenes()))
        return Invalid;
      const auto body = session->EntityBody(id);
      *output = body ? PhysicsHandle(*body) : NexoraPhysics2DHandle{};
      return Ok;
    });
  };
  api.get_entity_body = [](void *p, uint64_t id, NexoraPhysics2DHandle *output) {
    return Call(p, [&](auto &s) -> int32_t {
      if (!output || !s.Live(id))
        return Invalid;
      auto *session = s.Physics();
      const auto body = session ? session->EntityBody(id) : std::nullopt;
      if (!body)
        return Invalid;
      *output = PhysicsHandle(*body);
      return Ok;
    });
  };
  api.set_instance_body = [](void *p, const NexoraTwoDInstanceHandle *handle,
                             const NexoraPhysics2DBodyV1 *config, NexoraPhysics2DHandle *output) {
    return Call(p, [&](auto &s) -> int32_t {
      if (!handle || !output)
        return Invalid;
      auto *session = s.Physics();
      if (!session)
        return Unsupported;
      std::optional<physics2d::BodyDef> definition;
      if (config) {
        definition = PhysicsBody(*config);
        if (!definition)
          return Invalid;
      }
      const InstanceHandle instance{handle->owner, handle->index, handle->generation};
      if (!session->SetInstanceBody(instance, std::move(definition)))
        return Invalid;
      const auto body = session->InstanceBody(instance);
      *output = body ? PhysicsHandle(*body) : NexoraPhysics2DHandle{};
      return Ok;
    });
  };
  api.get_instance_body = [](void *p, const NexoraTwoDInstanceHandle *handle,
                             NexoraPhysics2DHandle *output) {
    return Call(p, [&](auto &s) -> int32_t {
      if (!handle || !output)
        return Invalid;
      auto *session = s.Physics();
      const auto body =
          session ? session->InstanceBody({handle->owner, handle->index, handle->generation})
                  : std::nullopt;
      if (!body)
        return Invalid;
      *output = PhysicsHandle(*body);
      return Ok;
    });
  };
  api.read_body = [](void *p, NexoraPhysics2DHandle handle, NexoraPhysics2DBodyStateV1 *output) {
    return Call(p, [&](auto &s) -> int32_t {
      auto *session = s.Physics();
      if (!output || !session || !PhysicsLive(*session, handle))
        return Invalid;
      const auto value = session->Solver()->ReadBody(PhysicsHandle(handle));
      if (!value)
        return Invalid;
      *output = {PhysicsVector(value->position),
                 PhysicsVector(value->velocity),
                 PhysicsVector(value->localCenter),
                 value->angle,
                 value->angularVelocity,
                 value->mass,
                 value->inertia,
                 std::uint32_t(value->awake) | (std::uint32_t(value->enabled) << 1),
                 0};
      return Ok;
    });
  };
  api.write_body = [](void *p, NexoraPhysics2DHandle handle,
                      const NexoraPhysics2DBodyStateV1 *input) {
    return Call(p, [&](auto &s) -> int32_t {
      auto *session = s.Physics();
      if (!input || !session || !PhysicsLive(*session, handle) || input->flags > 3 ||
          input->reserved)
        return Invalid;
      for (float value :
           {input->mass, input->inertia, input->local_center.x, input->local_center.y})
        if (!std::isfinite(value))
          return Invalid;
      if (input->mass < 0 || input->inertia < 0)
        return Invalid;
      const physics2d::BodyState value{PhysicsVector(input->position),
                                       PhysicsVector(input->velocity),
                                       PhysicsVector(input->local_center),
                                       input->angle,
                                       input->angular_velocity,
                                       input->mass,
                                       input->inertia,
                                       (input->flags & 1) != 0,
                                       (input->flags & 2) != 0};
      return session->Solver()->WriteBody(PhysicsHandle(handle), value) ? Ok : Invalid;
    });
  };
  api.set_mass = [](void *p, NexoraPhysics2DHandle handle, float mass, float inertia,
                    NexoraPhysics2DVec2 center) {
    return Call(p, [&](auto &s) -> int32_t {
      auto *session = s.Physics();
      if (!session || !PhysicsLive(*session, handle))
        return Invalid;
      return session->Solver()->SetMass(PhysicsHandle(handle), mass, inertia, PhysicsVector(center))
                 ? Ok
                 : Invalid;
    });
  };
  api.apply_force = [](void *p, NexoraPhysics2DHandle handle, NexoraPhysics2DVec2 force,
                       NexoraPhysics2DVec2 point, uint32_t flags) {
    return Call(p, [&](auto &s) -> int32_t {
      auto *session = s.Physics();
      if (!session || !PhysicsLive(*session, handle) || flags > 3)
        return Invalid;
      return session->Solver()->ApplyForce(PhysicsHandle(handle), PhysicsVector(force),
                                           PhysicsVector(point), (flags & 1) != 0, (flags & 2) != 0)
                 ? Ok
                 : Invalid;
    });
  };
  api.apply_torque = [](void *p, NexoraPhysics2DHandle handle, float torque, uint32_t flags) {
    return Call(p, [&](auto &s) -> int32_t {
      auto *session = s.Physics();
      if (!session || !PhysicsLive(*session, handle) || flags > 3)
        return Invalid;
      return session->Solver()->ApplyTorque(PhysicsHandle(handle), torque, (flags & 1) != 0,
                                            (flags & 2) != 0)
                 ? Ok
                 : Invalid;
    });
  };
  api.create_joint = [](void *p, const NexoraPhysics2DJointV1 *v, NexoraPhysics2DHandle *output) {
    return Call(p, [&](auto &s) -> int32_t {
      auto *session = s.Physics();
      if (!v || !output || !session || !PhysicsLive(*session, v->a) ||
          !PhysicsLive(*session, v->b) || v->kind > 7 || v->flags > 15)
        return Invalid;
      physics2d::JointDef value;
      value.kind = static_cast<physics2d::JointKind>(v->kind);
      value.a = PhysicsHandle(v->a);
      value.b = PhysicsHandle(v->b);
      value.anchorA = PhysicsVector(v->anchor_a);
      value.anchorB = PhysicsVector(v->anchor_b);
      value.axis = PhysicsVector(v->axis);
      value.target = PhysicsVector(v->target);
      value.referenceAngle = v->reference_angle;
      value.length = v->length;
      value.minimum = v->minimum;
      value.maximum = v->maximum;
      value.hertz = v->hertz;
      value.dampingRatio = v->damping_ratio;
      value.motorSpeed = v->motor_speed;
      value.maxMotorForce = v->max_motor_force;
      value.maxMotorTorque = v->max_motor_torque;
      value.maxForce = v->max_force;
      value.maxTorque = v->max_torque;
      value.correctionFactor = v->correction_factor;
      value.collideConnected = (v->flags & 1) != 0;
      value.spring = (v->flags & 2) != 0;
      value.limit = (v->flags & 4) != 0;
      value.motor = (v->flags & 8) != 0;
      const auto handle = session->Solver()->CreateJoint(value);
      if (!handle)
        return Invalid;
      *output = PhysicsHandle(*handle);
      return Ok;
    });
  };
  api.destroy_joint = [](void *p, NexoraPhysics2DHandle handle) {
    return Call(p, [&](auto &s) -> int32_t {
      auto *session = s.Physics();
      return session && session->Solver() && session->Solver()->DestroyJoint(PhysicsHandle(handle))
                 ? Ok
                 : Invalid;
    });
  };
  api.read_joint = [](void *p, NexoraPhysics2DHandle handle, NexoraPhysics2DJointStateV1 *output) {
    return Call(p, [&](auto &s) -> int32_t {
      auto *session = s.Physics();
      if (!output || !session || !session->Solver())
        return Invalid;
      const auto definition = session->Solver()->JointDefinition(PhysicsHandle(handle));
      if (!definition || !session->Describe(definition->a) || !session->Describe(definition->b))
        return Invalid;
      const auto value = session->Solver()->ReadJoint(PhysicsHandle(handle));
      if (!value)
        return Invalid;
      *output = {PhysicsVector(value->force), value->torque, 0};
      return Ok;
    });
  };
  api.get_settings = [](void *p, NexoraPhysics2DWorldV1 *output) {
    return Call(p, [&](auto &s) -> int32_t {
      auto *session = s.Physics();
      if (!output || !session)
        return Invalid;
      const auto value = session->Settings();
      *output = {PhysicsVector(value.gravity), value.step, value.substeps, value.maxSteps};
      return Ok;
    });
  };
  api.set_settings = [](void *p, const NexoraPhysics2DWorldV1 *input) {
    return Call(p, [&](auto &s) -> int32_t {
      auto *session = s.Physics();
      if (!input || !session || input->step != session->Settings().step)
        return Invalid;
      return session->Configure(
                 {PhysicsVector(input->gravity), input->step, input->substeps, input->max_steps})
                 ? Ok
                 : Invalid;
    });
  };
  api.raycast = [](void *p, const NexoraPhysics2DQueryV1 *request, NexoraPhysics2DHitV1 *output,
                   uint32_t capacity, uint32_t *count) {
    return PhysicsQuery(p, request, output, capacity, count, 0);
  };
  api.overlap = [](void *p, const NexoraPhysics2DQueryV1 *request, NexoraPhysics2DHitV1 *output,
                   uint32_t capacity, uint32_t *count) {
    return PhysicsQuery(p, request, output, capacity, count, 1);
  };
  api.sweep = [](void *p, const NexoraPhysics2DQueryV1 *request, NexoraPhysics2DHitV1 *output,
                 uint32_t capacity,
                 uint32_t *count) { return PhysicsQuery(p, request, output, capacity, count, 2); };
  api.read_events = [](void *p, NexoraPhysics2DEventV1 *output, uint32_t capacity,
                       uint32_t *count) {
    return Call(p, [&](auto &s) -> int32_t {
      auto *session = s.Physics();
      if (!count || !session || capacity > 1000000 || (capacity && !output))
        return Invalid;
      const auto events = session->Solver() ? session->Solver()->Events()
                                            : std::span<const physics2d::ContactEvent>{};
      if (events.size() > 1000000)
        return Unsupported;
      if (events.empty()) {
        *count = 0;
        return Ok;
      }
      if (capacity >= events.size()) {
        std::vector<NexoraPhysics2DEventV1> values;
        values.reserve(events.size());
        for (const auto &event : events)
          values.push_back({static_cast<std::uint32_t>(event.kind), event.fixtureA, event.fixtureB,
                            0, PhysicsHandle(event.a), PhysicsHandle(event.b),
                            PhysicsVector(event.point), PhysicsVector(event.normal), event.speed,
                            0});
        std::copy(values.begin(), values.end(), output);
      }
      *count = static_cast<std::uint32_t>(events.size());
      return Ok;
    });
  };
  api.describe_body = [](void *p, NexoraPhysics2DHandle handle, NexoraPhysics2DOwnerV1 *output) {
    return Call(p, [&](auto &s) -> int32_t {
      auto *session = s.Physics();
      if (!session || !output)
        return Invalid;
      const auto owner = session->Describe(PhysicsHandle(handle));
      if (!owner)
        return Invalid;
      *output = {static_cast<std::uint32_t>(owner->kind),
                 0,
                 owner->entity,
                 owner->instance.owner,
                 owner->instance.index,
                 owner->instance.generation};
      return Ok;
    });
  };
  return api;
}
static int32_t PhysicsQuery(void *p, const NexoraPhysics2DQueryV1 *request,
                            NexoraPhysics2DHitV1 *output, uint32_t capacity, uint32_t *count,
                            std::uint32_t kind) noexcept {
  return Call(p, [&](auto &s) -> int32_t {
    auto *session = s.Physics();
    if (!request || !count || !session || !PhysicsQueryValid(*request) || capacity > 65536 ||
        (capacity && !output))
      return Invalid;
    std::optional<physics2d::Fixture> fixture;
    if (kind) {
      fixture = PhysicsFixture(request->geometry);
      if (!fixture || fixture->kind == physics2d::ShapeKind::Chain)
        return Invalid;
    }
    const auto from = PhysicsVector(request->from), to = PhysicsVector(request->to);
    if (!kind && from == to)
      return Invalid;
    std::optional<std::vector<physics2d::Hit>> hits{std::in_place};
    if (session->Solver()) {
      if (kind == 0)
        hits = session->Solver()->Raycast(from, to, PhysicsFilter(*request));
      else if (kind == 1)
        hits = session->Solver()->Overlap(*fixture, from, request->angle, PhysicsFilter(*request));
      else
        hits =
            session->Solver()->Sweep(*fixture, from, to, request->angle, PhysicsFilter(*request));
    }
    if (!hits)
      return Invalid;
    std::erase_if(*hits, [&](const auto &hit) { return !session->Describe(hit.body); });
    if (hits->empty()) {
      *count = 0;
      return Ok;
    }
    if (capacity >= hits->size()) {
      std::vector<NexoraPhysics2DHitV1> values;
      values.reserve(hits->size());
      for (const auto &hit : *hits)
        values.push_back({PhysicsHandle(hit.body), hit.fixture, 0, PhysicsVector(hit.point),
                          PhysicsVector(hit.normal), hit.fraction, 0});
      std::copy(values.begin(), values.end(), output);
    }
    *count = static_cast<std::uint32_t>(hits->size());
    return Ok;
  });
}
