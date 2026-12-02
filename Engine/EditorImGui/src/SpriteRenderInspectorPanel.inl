template <typename StateT>
void DrawSpriteRenderInspector(StateT &state, SceneDocument &scene, ProjectContentSession *content,
                               const std::vector<SceneDocument::NodeKey> &keys,
                               std::span<const OpaqueComponentInfo> components, bool editable) {
  if (keys.empty() || keys.size() > UnknownComponentStore::kMaximumComponents)
    return;
  std::unordered_map<runtime::Id, runtime::GameSpriteRender> renders;
  std::unordered_map<runtime::Id, runtime::GameSortingGroup> groups;
  bool unsupported{};
  for (const auto &component : components) {
    if (component.type == runtime::kGameSpriteRenderType ||
        component.type_name == runtime::kGameSpriteRenderName) {
      const auto value = ReadSpriteRender(component);
      unsupported |= !value;
      if (value)
        renders.emplace(component.entity, *value);
    }
    if (component.type == runtime::kGameSortingGroupType ||
        component.type_name == runtime::kGameSortingGroupName) {
      const auto value = ReadSortingGroup(component);
      unsupported |= !value;
      if (value)
        groups.emplace(component.entity, *value);
    }
  }
  const SpriteSourceContentVersion version{content ? content->Browser().ProjectGeneration() : 0,
                                           content ? content->Browser().Revision() : 0};
  const bool allowed = editable && state.app_focused && content && content->Writable() &&
                       version.project_generation && !unsupported;
  const auto commit = [&](bool accepted) {
    CancelSceneGestures(state);
    CancelInspectorDrafts(state);
    state.inspector_error =
        accepted ? "" : "Sprite component edit rejected; previous settings preserved.";
  };
  const bool showRender =
      ImGui::CollapsingHeader("Sprite Renderer###editor.inspector.sprite-renderer");
  auto render =
      renders.contains(keys.front().id) ? renders.at(keys.front().id) : runtime::GameSpriteRender{};
  auto group =
      groups.contains(keys.front().id) ? groups.at(keys.front().id) : runtime::GameSortingGroup{};
  bool mixedRender{}, mixedGroup{};
  for (const auto key : keys) {
    mixedRender |=
        (renders.contains(key.id) ? renders.at(key.id) : runtime::GameSpriteRender{}) != render;
    mixedGroup |=
        groups.contains(key.id) != groups.contains(keys.front().id) ||
        (groups.contains(key.id) ? groups.at(key.id) : runtime::GameSortingGroup{}) != group;
  }
  if (showRender) {
    if (mixedRender)
      ImGui::TextDisabled("Mixed draw settings; select one entity to edit.");
    ImGui::BeginDisabled(!allowed || mixedRender);
    ImGui::SetNextItemWidth(-1);
    int mode = static_cast<int>(render.mode);
    bool changed = ImGui::Combo("##sprite.render.mode", &mode, "Simple\0Sliced\0Tiled\0");
    if (ImGui::IsItemHovered())
      ImGui::SetTooltip("Sprite draw mode");
    render.mode = static_cast<std::uint32_t>(mode);
    if (render.mode) {
      float size[2]{render.width, render.height};
      ImGui::SetNextItemWidth(-1);
      changed |= ImGui::InputFloat2("##sprite.render.size", size);
      if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Target size in world units");
      render.width = size[0];
      render.height = size[1];
    }
    ImGui::SetNextItemWidth(-1);
    changed |= ImGui::InputScalar("##sprite.render.group", ImGuiDataType_U64, &render.group);
    if (ImGui::IsItemHovered())
      ImGui::SetTooltip("SortingGroup entity; 0 inherits from parents");
    if (changed && allowed)
      commit(AssignSpriteRender(scene, keys, render, version, *content, allowed));
    if (ImGui::Button("Reset draw settings##sprite.render.reset") && allowed)
      commit(AssignSpriteRender(scene, keys, std::nullopt, version, *content, allowed));
    ImGui::EndDisabled();
  }
  if (ImGui::CollapsingHeader("Sorting Group###editor.inspector.sorting-group")) {
    ImGui::BeginDisabled(!allowed || mixedGroup);
    if (mixedGroup)
      ImGui::TextDisabled("Mixed group settings; select one entity to edit.");
    bool enabled = groups.contains(keys.front().id);
    if (ImGui::Checkbox("Enabled##sprite.group.enabled", &enabled) && allowed)
      commit(AssignSortingGroup(scene, keys, enabled ? std::optional{group} : std::nullopt, version,
                                *content, allowed));
    if (enabled) {
      ImGui::SetNextItemWidth(-1);
      bool edited = ImGui::InputInt("##sprite.group.layer", &group.layer);
      if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Sorting layer");
      ImGui::SetNextItemWidth(-1);
      edited |= ImGui::InputInt("##sprite.group.order", &group.order);
      if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Order in layer");
      edited |= ImGui::Checkbox("Sort by Y##sprite.group.y", &group.sort_y);
      if (edited && allowed)
        commit(AssignSortingGroup(scene, keys, group, version, *content, allowed));
    }
    ImGui::EndDisabled();
  }
  if (unsupported)
    ImGui::TextWrapped(
        "Unsupported Sprite component data is preserved. Use a compatible Editor to edit it.");
}
