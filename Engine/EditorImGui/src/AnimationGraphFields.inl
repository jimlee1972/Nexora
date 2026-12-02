template <typename ClipPicker>
bool DrawAnimationGraphFields(twod::AnimationGraph &graph, const twod::Clip *defaultClip,
                              const ClipPicker &clipPicker) {
  bool changed{};
  const auto nextId = [](const auto &items) {
    std::uint32_t id = 1;
    while (std::ranges::any_of(items, [&](const auto &item) { return item.id == id; }))
      ++id;
    return id;
  };
  const auto statePicker = [&](const char *label, std::uint32_t &id, bool any) {
    bool edited{};
    const auto name = id ? std::to_string(id) : "Any State";
    if (ImGui::BeginCombo(label, name.c_str())) {
      if (any && ImGui::Selectable("Any State", !id)) {
        id = 0;
        edited = true;
      }
      for (const auto &choice : graph.states)
        if (ImGui::Selectable(std::to_string(choice.id).c_str(), id == choice.id)) {
          id = choice.id;
          edited = true;
        }
      ImGui::EndCombo();
    }
    return edited;
  };
  changed |= statePicker("Entry state##animator2d", graph.entry, false);
  if (ImGui::TreeNode("States##animator2d")) {
    std::uint32_t remove{};
    for (auto &node : graph.states) {
      ImGui::PushID(static_cast<int>(node.id));
      if (ImGui::TreeNode("State", "State %u", node.id)) {
        changed |= clipPicker("Clip", node.clip);
        changed |= ImGui::InputDouble("Speed", &node.speed, .1, 1);
        ImGui::BeginDisabled(graph.states.size() == 1);
        if (ImGui::Button("Remove state"))
          remove = node.id;
        ImGui::EndDisabled();
        ImGui::TreePop();
      }
      ImGui::PopID();
    }
    if (remove) {
      std::erase_if(graph.states, [&](const auto &node) { return node.id == remove; });
      std::erase_if(graph.transitions,
                    [&](const auto &edge) { return edge.from == remove || edge.to == remove; });
      if (graph.entry == remove)
        graph.entry = graph.states.front().id;
      changed = true;
    }
    ImGui::BeginDisabled(graph.states.size() >= 256 || !defaultClip);
    if (ImGui::Button("Add state") && graph.states.size() < 256 && defaultClip != nullptr) {
      graph.states.push_back({nextId(graph.states), *defaultClip, 1});
      changed = true;
    }
    ImGui::EndDisabled();
    ImGui::TreePop();
  }
  if (ImGui::TreeNode("Parameters##animator2d")) {
    std::uint32_t remove{};
    for (auto &parameter : graph.parameters) {
      ImGui::PushID(static_cast<int>(parameter.id));
      if (ImGui::TreeNode("Parameter", "Parameter %u", parameter.id)) {
        int type = static_cast<int>(parameter.type);
        if (ImGui::Combo("Type", &type, "Boolean\0Integer\0Float\0Trigger\0")) {
          parameter.type = static_cast<twod::AnimationParameterType>(type);
          parameter.initial = type == 1   ? twod::AnimationValue(std::int64_t(0))
                              : type == 2 ? twod::AnimationValue(0.0)
                                          : twod::AnimationValue(false);
          for (auto &edge : graph.transitions)
            for (auto &condition : edge.conditions)
              if (condition.parameter == parameter.id) {
                condition.comparison = twod::AnimationComparison::Equal;
                condition.value = type == 3 ? twod::AnimationValue(true) : parameter.initial;
              }
          changed = true;
        }
        if (auto *boolean = std::get_if<bool>(&parameter.initial); boolean && type != 3)
          changed |= ImGui::Checkbox("Default", boolean);
        else if (auto *integer = std::get_if<std::int64_t>(&parameter.initial))
          changed |= ImGui::InputScalar("Default", ImGuiDataType_S64, integer);
        else if (auto *floating = std::get_if<double>(&parameter.initial))
          changed |= ImGui::InputDouble("Default", floating);
        if (type == 3)
          ImGui::TextDisabled("Triggers start unset and are consumed by the winning transition.");
        if (ImGui::Button("Remove parameter"))
          remove = parameter.id;
        ImGui::TreePop();
      }
      ImGui::PopID();
    }
    if (remove) {
      std::erase_if(graph.parameters,
                    [&](const auto &parameter) { return parameter.id == remove; });
      for (auto &edge : graph.transitions)
        std::erase_if(edge.conditions,
                      [&](const auto &condition) { return condition.parameter == remove; });
      changed = true;
    }
    ImGui::BeginDisabled(graph.parameters.size() >= 128);
    if (ImGui::Button("Add parameter") && graph.parameters.size() < 128) {
      graph.parameters.push_back(
          {nextId(graph.parameters), twod::AnimationParameterType::Boolean, false});
      changed = true;
    }
    ImGui::EndDisabled();
    ImGui::TreePop();
  }
  if (ImGui::TreeNode("Transitions##animator2d")) {
    std::uint32_t remove{};
    for (auto &edge : graph.transitions) {
      ImGui::PushID(static_cast<int>(edge.id));
      if (ImGui::TreeNode("Transition", "Transition %u", edge.id)) {
        changed |= statePicker("From", edge.from, true);
        changed |= statePicker("To", edge.to, false);
        changed |= ImGui::InputInt("Priority", &edge.priority);
        bool exit = edge.exitTime.has_value();
        if (ImGui::Checkbox("Has exit time", &exit)) {
          edge.exitTime = exit ? std::optional(1.0) : std::nullopt;
          changed = true;
        }
        if (edge.exitTime)
          changed |= ImGui::InputDouble("Normalized exit time", &*edge.exitTime, .1, 1);
        changed |= ImGui::Checkbox("Require finished Clip", &edge.requireFinished);
        std::optional<std::size_t> removeCondition;
        for (std::size_t i = 0; i < edge.conditions.size(); ++i) {
          ImGui::PushID(static_cast<int>(i));
          auto &condition = edge.conditions[i];
          if (ImGui::BeginCombo("Parameter", std::to_string(condition.parameter).c_str())) {
            for (const auto &parameter : graph.parameters)
              if (ImGui::Selectable(std::to_string(parameter.id).c_str(),
                                    condition.parameter == parameter.id)) {
                condition.parameter = parameter.id;
                condition.comparison = twod::AnimationComparison::Equal;
                condition.value = parameter.type == twod::AnimationParameterType::Trigger
                                      ? twod::AnimationValue(true)
                                      : parameter.initial;
                changed = true;
              }
            ImGui::EndCombo();
          }
          const auto parameter = std::ranges::find(graph.parameters, condition.parameter,
                                                   &twod::AnimationParameter::id);
          if (parameter != graph.parameters.end()) {
            const auto type = parameter->type;
            if (type == twod::AnimationParameterType::Trigger)
              ImGui::TextDisabled("Trigger is set");
            else {
              int comparison = static_cast<int>(condition.comparison);
              changed |= ImGui::Combo(
                  "Comparison", &comparison,
                  type == twod::AnimationParameterType::Boolean
                      ? "Equal\0Not equal\0"
                      : "Equal\0Not equal\0Less\0Less or equal\0Greater\0Greater or equal\0");
              condition.comparison = static_cast<twod::AnimationComparison>(comparison);
              if (auto *booleanValue = std::get_if<bool>(&condition.value))
                changed |= ImGui::Checkbox("Value", booleanValue);
              else if (auto *integerValue = std::get_if<std::int64_t>(&condition.value))
                changed |= ImGui::InputScalar("Value", ImGuiDataType_S64, integerValue);
              else if (auto *floatValue = std::get_if<double>(&condition.value))
                changed |= ImGui::InputDouble("Value", floatValue);
            }
          }
          if (ImGui::Button("Remove condition"))
            removeCondition = i;
          ImGui::PopID();
        }
        if (removeCondition) {
          edge.conditions.erase(edge.conditions.begin() + *removeCondition);
          changed = true;
        }
        ImGui::BeginDisabled(graph.parameters.empty() || edge.conditions.size() >= 32);
        if (ImGui::Button("Add condition") && !graph.parameters.empty() &&
            edge.conditions.size() < 32) {
          const auto &parameter = graph.parameters.front();
          edge.conditions.push_back({parameter.id, twod::AnimationComparison::Equal,
                                     parameter.type == twod::AnimationParameterType::Trigger
                                         ? twod::AnimationValue(true)
                                         : parameter.initial});
          changed = true;
        }
        ImGui::EndDisabled();
        if (ImGui::Button("Remove transition"))
          remove = edge.id;
        ImGui::TreePop();
      }
      ImGui::PopID();
    }
    if (remove) {
      std::erase_if(graph.transitions, [&](const auto &edge) { return edge.id == remove; });
      changed = true;
    }
    ImGui::BeginDisabled(graph.transitions.size() >= 1024);
    if (ImGui::Button("Add transition") && graph.transitions.size() < 1024) {
      graph.transitions.push_back(
          {nextId(graph.transitions),
           graph.states.front().id,
           graph.states.size() > 1 ? graph.states[1].id : graph.states.front().id,
           0,
           1.0,
           false,
           {}});
      changed = true;
    }
    ImGui::EndDisabled();
    ImGui::TreePop();
  }
  return changed;
}
