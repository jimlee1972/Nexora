template <typename StateT>
void DrawAnimator2DInspector(StateT &state, SceneDocument &scene, ProjectContentSession *content,
                             const std::vector<SceneDocument::NodeKey> &keys,
                             std::span<const OpaqueComponentInfo> components, bool editable) {
  if (!ImGui::CollapsingHeader("Animator 2D###editor.inspector.animator2d"))
    return;
  if (keys.size() != 1) {
    ImGui::TextDisabled("Select one Sprite to edit its Animator.");
    return;
  }
  const bool present = std::ranges::any_of(components, [](const auto &c) {
    return c.type == runtime::kGameAnimator2DType || c.type_name == runtime::kGameAnimator2DName;
  });
  auto current = present ? ReadSceneAnimator2D(scene, keys.front()) : std::nullopt;
  if (present && !current) {
    ImGui::TextWrapped(
        "Unsupported Animator data is preserved. Use a compatible Editor to edit it.");
    return;
  }
  const SpriteSourceContentVersion version{content ? content->Browser().ProjectGeneration() : 0,
                                           content ? content->Browser().Revision() : 0};
  const bool allowed =
      editable && state.app_focused && content && content->Writable() && version.project_generation;
  const auto commit = [&](std::optional<twod::AnimationGraph> value) {
    CancelSceneGestures(state);
    const bool accepted =
        AssignSceneAnimator2D(scene, keys.front(), std::move(value), version, *content, allowed);
    CancelInspectorDrafts(state);
    state.inspector_error = accepted ? ""
                                     : "Animator edit rejected; check Clip references, parameter "
                                       "types and transition conditions.";
  };
  std::vector<std::shared_ptr<const twod::Clip>> clips;
  if (content)
    for (const auto &item : content->Browser().Items())
      if (item.twod && item.twod->Clip())
        clips.push_back(item.twod->Clip());
  const auto clipPicker = [&](const char *label, twod::Clip &clip) {
    bool changed{};
    const auto id = clip.id.ToString();
    if (ImGui::BeginCombo(label, id.c_str())) {
      for (const auto &choice : clips) {
        const auto *item = content->Browser().Find(choice->id);
        const auto name = item ? item->path.generic_string() : choice->id.ToString();
        if (ImGui::Selectable(name.c_str(), clip.id == choice->id)) {
          clip = *choice;
          changed = true;
        }
      }
      ImGui::EndCombo();
    }
    return changed;
  };
  ImGui::BeginDisabled(!allowed);
  if (!current) {
    ImGui::BeginDisabled(clips.empty());
    if (ImGui::Button("Add Animator 2D") && allowed && !clips.empty()) {
      twod::AnimationGraph graph;
      graph.id = {0x414e494d41544f52ULL, keys.front().id};
      graph.entry = 1;
      graph.states.push_back({1, *clips.front(), 1});
      commit(std::move(graph));
    }
    ImGui::EndDisabled();
    if (clips.empty())
      ImGui::TextDisabled("Import an animation Clip to add an Animator.");
    ImGui::EndDisabled();
    return;
  }
  auto graph = *current;
  const bool changed =
      DrawAnimationGraphFields(graph, clips.empty() ? nullptr : clips.front().get(), clipPicker);
  if (changed && allowed)
    commit(std::move(graph));
  if (ImGui::Button("Remove Animator 2D") && allowed)
    commit(std::nullopt);
  ImGui::EndDisabled();
}
