bool ApplyRender(const NexoraTwoDRenderSettingsV1 &settings, Sprite &sprite) const {
  if (settings.reserved || settings.draw_mode > 2)
    return false;
  sprite.render = {static_cast<SpriteDrawMode>(settings.draw_mode),
                   {settings.target_size.x, settings.target_size.y},
                   settings.sorting_group};
  if (!ValidateSprite(sprite))
    return false;
  if (settings.sorting_group) {
    const auto *owner = Scene(settings.sorting_group);
    if (!owner || !Live(settings.sorting_group) || !owner->FindSortingGroup(settings.sorting_group))
      return false;
  }
  return true;
}
static NexoraTwoDRenderSettingsV1 RenderValue(const Sprite &sprite) {
  return {static_cast<std::uint32_t>(sprite.render.mode),
          0,
          {sprite.render.size.x, sprite.render.size.y},
          sprite.render.sortingGroup};
}
NexoraTwoDRenderApiV1 RenderApi() {
  NexoraTwoDRenderApiV1 api{};
  api.struct_size = sizeof(api);
  api.abi_version = 1;
  api.context = this;
  api.set_sprite = [](void *p, uint64_t id, const NexoraTwoDRenderSettingsV1 *settings) {
    return Call(p, [&](auto &s) -> int32_t {
      if (!s.Live(id) || !s.Scene(id)->Find(id))
        return Invalid;
      auto sprite = *s.Scene(id)->Find(id);
      const NexoraTwoDRenderSettingsV1 reset{0, 0, {1, 1}, 0};
      if (!s.ApplyRender(settings ? *settings : reset, sprite))
        return Invalid;
      if (sprite.render.sortingGroup && s.Scene(id) != s.Scene(sprite.render.sortingGroup))
        return Invalid;
      return s.SetSprite(id, &sprite, false);
    });
  };
  api.get_sprite = [](void *p, uint64_t id, NexoraTwoDRenderSettingsV1 *output) {
    return Call(p, [&](auto &s) -> int32_t {
      if (!output || !s.Live(id) || !s.Scene(id)->Find(id))
        return Invalid;
      *output = RenderValue(*s.Scene(id)->Find(id));
      return Ok;
    });
  };
  api.set_group = [](void *p, uint64_t id, const NexoraTwoDSortingGroupV1 *settings) {
    return Call(p, [&](auto &s) -> int32_t {
      if (!s.Live(id))
        return Invalid;
      auto *owner = s.Scene(id);
      if (!settings) {
        bool referenced{};
        if (s.pool)
          s.pool->ForEach([&](const Instance &value) {
            referenced = referenced || value.sprite.render.sortingGroup == id;
          });
        if (referenced)
          return Lifecycle;
        return owner->RemoveSortingGroup(id) ? Ok : Invalid;
      }
      if (settings->reserved || settings->flags > 1)
        return Invalid;
      std::size_t count = s.game ? s.game->SortingGroupCount() : owner->SortingGroups().size();
      if (s.session) {
        count = 0;
        for (const auto &instance : s.session->Instances())
          count += instance.sprites.SortingGroups().size();
      }
      if (count >= 4096 && !owner->FindSortingGroup(id))
        return Unsupported;
      if (!owner->SetSortingGroup(id, {settings->layer, settings->order, settings->flags != 0}))
        return Invalid;
      s.knownGroups.insert(id);
      return Ok;
    });
  };
  api.get_group = [](void *p, uint64_t id, NexoraTwoDSortingGroupV1 *output) {
    return Call(p, [&](auto &s) -> int32_t {
      if (!output || !s.Live(id))
        return Invalid;
      const auto *group = s.Scene(id)->FindSortingGroup(id);
      if (!group)
        return Invalid;
      *output = {group->layer, group->order, group->sortY ? 1U : 0U, 0};
      return Ok;
    });
  };
  api.read_instances = [](void *p, const NexoraTwoDInstanceHandle *handles, uint32_t count,
                          NexoraTwoDRenderSettingsV1 *output) {
    return Call(p, [&](auto &s) -> int32_t {
      if (!s.pool)
        return Unsupported;
      if (count > 100000 || (count && (!handles || !output)))
        return Invalid;
      if (!count)
        return Ok;
      std::vector<NexoraTwoDRenderSettingsV1> values;
      values.reserve(count);
      for (uint32_t i = 0; i < count; ++i) {
        const auto *value = s.pool->Find(Decode(handles[i]));
        if (!value)
          return Invalid;
        values.push_back(RenderValue(value->sprite));
      }
      std::copy(values.begin(), values.end(), output);
      return Ok;
    });
  };
  api.write_instances = [](void *p, const NexoraTwoDInstanceHandle *handles, uint32_t count,
                           const NexoraTwoDRenderSettingsV1 *settings) {
    return Call(p, [&](auto &s) -> int32_t {
      if (!s.pool)
        return Unsupported;
      if (count > 100000 || (count && (!handles || !settings)))
        return Invalid;
      std::vector<std::pair<Instance *, SpriteRenderSettings>> updates;
      std::set<std::uint32_t> seen;
      updates.reserve(count);
      for (uint32_t i = 0; i < count; ++i) {
        auto *target = s.pool->Find(Decode(handles[i]));
        if (!target || !seen.insert(handles[i].index).second)
          return Invalid;
        auto sprite = target->sprite;
        if (!s.ApplyRender(settings[i], sprite))
          return Invalid;
        updates.emplace_back(target, sprite.render);
      }
      for (const auto &[target, value] : updates)
        target->sprite.render = value;
      return Ok;
    });
  };
  return api;
}
static int32_t GetExtension(void *p, uint64_t kind, uint32_t version, void *output,
                            uint32_t capacity) noexcept {
  return Call(p, [&](auto &s) -> int32_t {
    if (version != 1)
      return Unsupported;
    if (kind == NEXORA_2D_EXTENSION_MASK) {
      if (capacity < sizeof(NexoraTwoDMaskApiV1))
        return Unsupported;
      if (!output)
        return Invalid;
      const auto api = s.MaskApi();
      std::memcpy(output, &api, sizeof(api));
      return Ok;
    }
    if (kind == NEXORA_2D_EXTENSION_ANIMATOR) {
      if (capacity < sizeof(NexoraTwoDAnimatorApiV1))
        return Unsupported;
      if (!output)
        return Invalid;
      const auto api = s.AnimatorApi();
      std::memcpy(output, &api, sizeof(api));
      return Ok;
    }
#if defined(NEXORA_HAS_PHYSICS_2D)
    if (kind == NEXORA_2D_EXTENSION_PHYSICS) {
      if (s.world->Kind() != runtime::WorldKind::Play || capacity < sizeof(NexoraPhysics2DApiV1))
        return Unsupported;
      if (!output)
        return Invalid;
      const auto api = s.PhysicsApi();
      std::memcpy(output, &api, sizeof(api));
      return Ok;
    }
#endif
    if (kind != NEXORA_2D_EXTENSION_RENDER)
      return Unsupported;
    if (!output)
      return Invalid;
    if (capacity < sizeof(NexoraTwoDRenderApiV1))
      return Unsupported;
    const auto api = s.RenderApi();
    std::memcpy(output, &api, sizeof(api));
    return Ok;
  });
}
