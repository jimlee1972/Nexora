#if defined(NEXORA_HAS_PHYSICS_2D)
template <typename StateT>
void DrawBody2DInspector(StateT &state, SceneDocument &scene, ProjectContentSession *content,
                         const std::vector<SceneDocument::NodeKey> &keys,
                         std::span<const OpaqueComponentInfo> components, bool editable) {
  if (!ImGui::CollapsingHeader("Rigidbody 2D###editor.inspector.body2d"))
    return;
  if (keys.size() != 1) {
    ImGui::TextDisabled("Select one entity to edit its Rigidbody 2D.");
    return;
  }
  const bool present = std::ranges::any_of(components, [](const auto &c) {
    return c.type == runtime::kGameBody2DType || c.type_name == runtime::kGameBody2DName;
  });
  auto current = present ? ReadSceneBody2D(scene, keys.front()) : std::nullopt;
  if (present && !current) {
    ImGui::TextWrapped(
        "Unsupported Rigidbody 2D data is preserved. Use a compatible Editor to edit it.");
    return;
  }
  const SpriteSourceContentVersion version{content ? content->Browser().ProjectGeneration() : 0,
                                           content ? content->Browser().Revision() : 0};
  const bool allowed =
      editable && state.app_focused && content && content->Writable() && version.project_generation;
  const auto commit = [&](std::optional<physics2d::BodyDef> value) {
    CancelSceneGestures(state);
    const bool accepted =
        AssignSceneBodies2D(scene, keys, std::move(value), version, *content, allowed);
    CancelInspectorDrafts(state);
    state.inspector_error =
        accepted ? "" : "Rigidbody 2D edit rejected; check shape geometry and component limits.";
  };
  ImGui::BeginDisabled(!allowed);
  if (!current) {
    if (ImGui::Button("Add Rigidbody 2D") && allowed) {
      physics2d::BodyDef body;
      if (std::ranges::any_of(components,
                              [](const auto &c) { return c.type == runtime::kGameTilemapType; })) {
        body.type = physics2d::BodyType::Static;
        body.fixtures.clear();
      }
      commit(std::move(body));
    }
    ImGui::EndDisabled();
    return;
  }
  auto body = *current;
  int type = static_cast<int>(body.type);
  bool changed = ImGui::Combo("Body type##body2d", &type, "Static\0Kinematic\0Dynamic\0");
  body.type = static_cast<physics2d::BodyType>(type);
  changed |= ImGui::Checkbox("Simulated##body2d", &body.enabled);
  changed |= ImGui::Checkbox("Fixed rotation##body2d", &body.fixedRotation);
  if (body.type != physics2d::BodyType::Static) {
    changed |= ImGui::InputFloat2("Initial velocity##body2d", &body.velocity.x);
    if (!body.fixedRotation)
      changed |= ImGui::InputFloat("Angular velocity##body2d", &body.angularVelocity);
  }
  if (body.type == physics2d::BodyType::Dynamic) {
    changed |= ImGui::InputFloat("Gravity scale##body2d", &body.gravityScale);
    changed |= ImGui::InputFloat("Linear damping##body2d", &body.linearDamping);
    changed |= ImGui::InputFloat("Angular damping##body2d", &body.angularDamping);
    changed |= ImGui::Checkbox("Continuous collision##body2d", &body.bullet);
    changed |= ImGui::Checkbox("Allow sleeping##body2d", &body.enableSleep);
    changed |= ImGui::Checkbox("Initially awake##body2d", &body.awake);
    if (body.enableSleep)
      changed |= ImGui::InputFloat("Sleep threshold##body2d", &body.sleepThreshold);
  }
  ImGui::SeparatorText("Collision shapes");
  if (ImGui::BeginCombo("Shape##body2d",
                        body.fixtures.empty()
                            ? "None"
                            : std::to_string(state.inspector_body_shape + 1).c_str())) {
    for (std::size_t i = 0; i < body.fixtures.size(); ++i)
      if (ImGui::Selectable(std::to_string(i + 1).c_str(), state.inspector_body_shape == i))
        state.inspector_body_shape = i;
    ImGui::EndCombo();
  }
  if (!body.fixtures.empty()) {
    state.inspector_body_shape = std::min(state.inspector_body_shape, body.fixtures.size() - 1);
    auto &shape = body.fixtures[state.inspector_body_shape];
    int kind = static_cast<int>(shape.kind);
    if (ImGui::Combo("Geometry##body2d", &kind, "Circle\0Box\0Capsule\0Polygon\0Chain\0")) {
      shape.kind = static_cast<physics2d::ShapeKind>(kind);
      shape.vertices.clear();
      shape.loop = false;
      if (shape.kind == physics2d::ShapeKind::Capsule)
        shape.vertices = {{-.5F, 0}, {.5F, 0}};
      if (shape.kind == physics2d::ShapeKind::Polygon)
        shape.vertices = {{-.5F, -.5F}, {.5F, -.5F}, {0, .5F}};
      if (shape.kind == physics2d::ShapeKind::Chain) {
        shape.vertices = {{2, 0}, {1, 0}, {-1, 0}, {-2, 0}};
        shape.sensor = false;
      }
      changed = true;
    }
    changed |= ImGui::InputFloat2("Offset##body2d", &shape.center.x);
    changed |= ImGui::InputFloat("Shape angle##body2d", &shape.angle);
    if (shape.kind == physics2d::ShapeKind::Box)
      changed |= ImGui::InputFloat2("Half size##body2d", &shape.halfExtent.x);
    if (shape.kind == physics2d::ShapeKind::Circle || shape.kind == physics2d::ShapeKind::Capsule)
      changed |= ImGui::InputFloat("Radius##body2d", &shape.radius);
    for (std::size_t i = 0; i < shape.vertices.size(); ++i) {
      ImGui::PushID(static_cast<int>(i));
      changed |= ImGui::InputFloat2("Point##body2d", &shape.vertices[i].x);
      ImGui::PopID();
    }
    if (shape.kind == physics2d::ShapeKind::Polygon || shape.kind == physics2d::ShapeKind::Chain) {
      const auto maximum = shape.kind == physics2d::ShapeKind::Polygon ? 8U : 64U;
      ImGui::BeginDisabled(shape.vertices.size() >= maximum);
      if (ImGui::Button("Add point##body2d")) {
        shape.vertices.push_back({1, 1});
        changed = true;
      }
      ImGui::EndDisabled();
      const auto minimum = shape.kind == physics2d::ShapeKind::Polygon ? 3U : 4U;
      ImGui::BeginDisabled(shape.vertices.size() <= minimum);
      if (ImGui::Button("Remove point##body2d")) {
        shape.vertices.pop_back();
        changed = true;
      }
      ImGui::EndDisabled();
    }
    if (shape.kind == physics2d::ShapeKind::Chain)
      changed |= ImGui::Checkbox("Loop##body2d", &shape.loop);
    else
      changed |= ImGui::Checkbox("Sensor##body2d", &shape.sensor);
    changed |= ImGui::InputFloat("Density##body2d", &shape.density);
    changed |= ImGui::InputFloat("Friction##body2d", &shape.friction);
    changed |= ImGui::InputFloat("Restitution##body2d", &shape.restitution);
    changed |= ImGui::InputFloat("Rolling resistance##body2d", &shape.rollingResistance);
    changed |= ImGui::InputFloat("Surface speed##body2d", &shape.tangentSpeed);
    changed |=
        ImGui::InputScalar("Collision category##body2d", ImGuiDataType_U64, &shape.filter.category);
    changed |= ImGui::InputScalar("Collision mask##body2d", ImGuiDataType_U64, &shape.filter.mask);
    changed |= ImGui::InputInt("Collision group##body2d", &shape.filter.group);
    if (ImGui::Button("Remove shape##body2d")) {
      body.fixtures.erase(body.fixtures.begin() +
                          static_cast<std::ptrdiff_t>(state.inspector_body_shape));
      changed = true;
    }
  }
  ImGui::BeginDisabled(body.fixtures.size() >= 64);
  if (ImGui::Button("Add shape##body2d")) {
    body.fixtures.emplace_back();
    state.inspector_body_shape = body.fixtures.size() - 1;
    changed = true;
  }
  ImGui::EndDisabled();
  if (changed && allowed)
    commit(body);
  if (ImGui::Button("Remove Rigidbody 2D") && allowed)
    commit(std::nullopt);
  ImGui::EndDisabled();
}
#endif
