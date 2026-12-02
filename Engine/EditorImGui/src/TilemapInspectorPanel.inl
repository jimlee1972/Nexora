template <typename StateT>
void DrawTilemapInspector(StateT &state, SceneDocument &scene, ProjectContentSession *content,
                          const std::vector<SceneDocument::NodeKey> &keys,
                          std::span<const OpaqueComponentInfo> components, bool editable) {
  if (!ImGui::CollapsingHeader("Tilemap###editor.inspector.tilemap"))
    return;
  if (keys.size() != 1) {
    ImGui::TextDisabled("Select one entity to edit a Tilemap.");
    return;
  }
  const bool present = std::ranges::any_of(components, [](const auto &c) {
    return c.type == runtime::kGameTilemapType || c.type_name == runtime::kGameTilemapName;
  });
  auto map = present ? ReadSceneTilemap(scene, keys.front()) : std::nullopt;
  if (present && !map) {
    ImGui::TextWrapped(
        "Unsupported Tilemap data is preserved. Use a compatible Editor to edit it.");
    return;
  }
  const SpriteSourceContentVersion version{content ? content->Browser().ProjectGeneration() : 0,
                                           content ? content->Browser().Revision() : 0};
  const bool allowed =
      editable && state.app_focused && content && content->Writable() && version.project_generation;
  const auto commit = [&](std::optional<twod::Tilemap> value) {
    CancelSceneGestures(state);
    const bool accepted =
        AssignSceneTilemap(scene, keys.front(), std::move(value), version, *content, allowed);
    CancelInspectorDrafts(state);
    state.inspector_error =
        accepted ? "" : "Tilemap edit rejected; previous cells and settings preserved.";
  };
  ImGui::BeginDisabled(!allowed);
  auto value = map.value_or(twod::Tilemap{});
  const auto *atlas = content ? content->Browser().Find(value.atlas) : nullptr;
  ImGui::SetNextItemWidth(-1);
  if (ImGui::BeginCombo("##tilemap.atlas",
                        atlas ? PathLabel(atlas->path).c_str() : "Select Atlas")) {
    if (content)
      for (const auto &item : content->Browser().Items()) {
        if (!item.twod || !item.twod->Atlas() || item.thumbnail != ThumbnailState::Ready)
          continue;
        ImGui::PushID(item.id.ToString().c_str());
        if (ImGui::Selectable(PathLabel(item.path).c_str(), item.id == value.atlas) && allowed) {
          value.atlas = item.id;
          commit(value);
        }
        ImGui::PopID();
      }
    ImGui::EndCombo();
  }
  if (map) {
    bool settings = ImGui::InputFloat2("Cell size##tilemap", &value.cellSize.x);
    settings |= ImGui::InputFloat2("Origin##tilemap", &value.origin.x);
    settings |= ImGui::InputScalar("Collision group##tilemap", ImGuiDataType_U32, &value.group);
    settings |= ImGui::InputScalar("Collision mask##tilemap", ImGuiDataType_U32, &value.mask);
    if (settings && allowed)
      commit(value);
    ImGui::Text("Cells: %zu", value.Tiles().size());
    ImGui::InputInt2("Cell##tilemap", state.inspector_tile_cell.data());
    ImGui::InputInt("Layer##tilemap", &state.inspector_tile_layer);
    ImGui::InputScalar("Region##tilemap", ImGuiDataType_U32, &state.inspector_tile_region);
    ImGui::Checkbox("Collision##tilemap", &state.inspector_tile_collision);
    if (ImGui::Button("Paint cell##tilemap") && allowed) {
      const twod::Tile tile{state.inspector_tile_cell[0], state.inspector_tile_cell[1],
                            state.inspector_tile_layer, state.inspector_tile_region,
                            state.inspector_tile_collision};
      if (value.Paint(std::span(&tile, 1)))
        commit(value);
      else
        state.inspector_error = "Tilemap cell coordinates or capacity are invalid.";
    }
    if (ImGui::Button("Erase cell##tilemap") && allowed) {
      const twod::Tile tile{state.inspector_tile_cell[0], state.inspector_tile_cell[1],
                            state.inspector_tile_layer, 0, false};
      if (value.Paint(std::span(&tile, 1)))
        commit(value);
    }
    ImGui::InputInt2("Chunk##tilemap", state.inspector_tile_chunk.data());
    if (ImGui::Button("Load chunk##tilemap") && allowed &&
        value.SetChunkLoaded({state.inspector_tile_chunk[0], state.inspector_tile_chunk[1]}, true))
      commit(value);
    if (ImGui::Button("Unload chunk##tilemap") && allowed &&
        value.SetChunkLoaded({state.inspector_tile_chunk[0], state.inspector_tile_chunk[1]}, false))
      commit(value);
    if (ImGui::Button("Remove Tilemap##tilemap") && allowed)
      commit(std::nullopt);
  }
  ImGui::EndDisabled();
}
