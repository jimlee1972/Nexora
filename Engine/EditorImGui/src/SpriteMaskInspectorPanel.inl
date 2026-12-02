template <typename StateT>
void DrawSpriteMaskInspector(StateT &state, SceneDocument &scene, ProjectContentSession *content,
                             const std::vector<SceneDocument::NodeKey> &keys,
                             std::span<const OpaqueComponentInfo> components, bool editable) {
  if (keys.size() != 1)
    return;
  const auto key = keys.front();
  const SpriteSourceContentVersion version{content ? content->Browser().ProjectGeneration() : 0,
                                           content ? content->Browser().Revision() : 0};
  const bool allowed =
      editable && state.app_focused && content && content->Writable() && version.project_generation;
  const auto finish = [&](bool accepted) {
    CancelSceneGestures(state);
    CancelInspectorDrafts(state);
    state.inspector_error =
        accepted
            ? ""
            : "Mask edit rejected; check the Sprite source, root scope and active layer limit.";
  };
  if (ImGui::CollapsingHeader("Sprite Mask###editor.inspector.sprite-mask")) {
    const bool present = std::ranges::any_of(components, [](const auto &entry) {
      return entry.type == runtime::kGameSpriteMaskType ||
             entry.type_name == runtime::kGameSpriteMaskName;
    });
    auto current = present ? ReadSceneSpriteMask(scene, key) : std::nullopt;
    if (present && !current)
      ImGui::TextWrapped(
          "Unsupported Sprite mask data is preserved. Use a compatible Editor to edit it.");
    else {
      std::vector<const ContentItem *> choices;
      if (content)
        for (const auto &item : content->Browser().Items())
          if (item.thumbnail == ThumbnailState::Ready && item.twod && item.twod->SpriteSource())
            choices.push_back(&item);
      ImGui::BeginDisabled(!allowed);
      if (!current) {
        ImGui::BeginDisabled(choices.empty());
        if (ImGui::Button("Add Sprite Mask") && allowed && !choices.empty()) {
          twod::SpriteMaskSettings mask;
          mask.source = choices.front()->id;
          finish(AssignSceneSpriteMask(scene, key, mask, version, *content, allowed));
        }
        ImGui::EndDisabled();
        if (choices.empty())
          ImGui::TextDisabled("Import a Sprite source to add a mask.");
      } else {
        auto mask = *current;
        const auto *selected = content ? content->Browser().Find(mask.source) : nullptr;
        const auto label = selected ? selected->path.generic_string() : mask.source.ToString();
        bool changed{};
        ImGui::TextUnformatted("Source");
        ImGui::SetNextItemWidth(-1);
        if (ImGui::BeginCombo("##sprite.mask.source", label.c_str())) {
          for (const auto *item : choices)
            if (ImGui::Selectable(item->path.generic_string().c_str(), item->id == mask.source)) {
              mask.source = item->id;
              changed = true;
            }
          ImGui::EndCombo();
        }
        changed |= ImGui::Checkbox("Enabled##sprite.mask", &mask.enabled);
        changed |= ImGui::Checkbox("Soft alpha##sprite.mask", &mask.soft);
        if (!mask.soft)
          changed |= ImGui::SliderFloat("Alpha cutoff##sprite.mask", &mask.cutoff, 0, 1);
        changed |= ImGui::SliderFloat("Opacity##sprite.mask", &mask.opacity, 0, 1);
        changed |= ImGui::Checkbox("Exclude from parent##sprite.mask", &mask.exclude);
        changed |= ImGui::Checkbox("Flip X##sprite.mask", &mask.flipX);
        ImGui::SameLine();
        changed |= ImGui::Checkbox("Flip Y##sprite.mask", &mask.flipY);
        if (changed && allowed)
          finish(AssignSceneSpriteMask(scene, key, mask, version, *content, allowed));
        if (ImGui::Button("Remove Sprite Mask") && allowed)
          finish(AssignSceneSpriteMask(scene, key, std::nullopt, version, *content, allowed));
      }
      ImGui::EndDisabled();
    }
  }
  if (ImGui::CollapsingHeader("Mask Receiver###editor.inspector.mask-receiver")) {
    const bool present = std::ranges::any_of(components, [](const auto &entry) {
      return entry.type == runtime::kGameMaskReceiverType ||
             entry.type_name == runtime::kGameMaskReceiverName;
    });
    auto current = present ? ReadSceneMaskReceiver(scene, key) : std::nullopt;
    if (present && !current) {
      ImGui::TextWrapped(
          "Unsupported mask receiver data is preserved. Use a compatible Editor to edit it.");
      return;
    }
    const bool hasSource = std::ranges::any_of(
        components, [](const auto &entry) { return ReadSpriteSourceReference(entry).has_value(); });
    ImGui::BeginDisabled(!allowed || !hasSource);
    auto receiver = current.value_or(twod::SpriteMaskReceiver{});
    int mode = static_cast<int>(receiver.interaction);
    bool changed =
        ImGui::Combo("Interaction##sprite.mask", &mode, "None\0Inside mask\0Outside mask\0");
    receiver.interaction = static_cast<twod::SpriteMaskInteraction>(mode);
    if (!mode)
      receiver.root = 0;
    else {
      const auto roots =
          scene.InspectOpaqueComponents(runtime::kGameSpriteMaskType, runtime::kGameSpriteMaskName);
      const auto label = receiver.root ? std::string(scene.Name(receiver.root)) : "Hierarchy";
      ImGui::TextUnformatted("Root mask");
      ImGui::SetNextItemWidth(-1);
      if (ImGui::BeginCombo("##sprite.mask.root", label.c_str())) {
        if (ImGui::Selectable("Hierarchy", !receiver.root)) {
          receiver.root = 0;
          changed = true;
        }
        if (roots)
          for (const auto &root : *roots) {
            ImGui::PushID(std::to_string(root.entity).c_str());
            if (ImGui::Selectable(std::string(scene.Name(root.entity)).c_str(),
                                  receiver.root == root.entity)) {
              receiver.root = root.entity;
              changed = true;
            }
            ImGui::PopID();
          }
        ImGui::EndCombo();
      }
    }
    if (changed && allowed && hasSource)
      finish(AssignSceneMaskReceiver(scene, key, mode ? std::optional(receiver) : std::nullopt,
                                     version, *content, allowed));
    if (!hasSource)
      ImGui::TextDisabled("Assign a Sprite source to receive masks.");
    ImGui::EndDisabled();
  }
}
