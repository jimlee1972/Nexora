static NexoraTwoDMaskV1 MaskValue(const SpriteMaskSettings &mask) {
  return {mask.source.high,
          mask.source.low,
          mask.cutoff,
          mask.opacity,
          unsigned(mask.soft) | (unsigned(mask.exclude) << 1) | (unsigned(mask.enabled) << 2) |
              (unsigned(mask.flipX) << 3) | (unsigned(mask.flipY) << 4),
          0};
}
static NexoraTwoDMaskReceiverV1 MaskValue(const SpriteMaskReceiver &receiver) {
  return {receiver.root, std::uint32_t(receiver.interaction), 0};
}
std::optional<SpriteMaskReceiver> MaskReceiver(const NexoraTwoDMaskReceiverV1 &value) const {
  if (value.reserved || value.interaction > 2 || (!value.interaction && value.root))
    return {};
  if (value.root) {
    const auto *maskScene = Live(value.root) ? Scene(value.root) : nullptr;
    if (!maskScene || !maskScene->Masks().contains(value.root))
      return {};
    const auto captured =
        detail::CollectSceneMasks(*world, maskScene->SceneId(), {}, maskScene->Masks());
    SpriteInstance witness;
    witness.id = 1;
    witness.sprite.mask = {static_cast<SpriteMaskInteraction>(value.interaction), value.root};
    if (!captured || !detail::PrepareSpriteMasks({captured->masks, {}}, std::span(&witness, 1)))
      return {};
  }
  return SpriteMaskReceiver{static_cast<SpriteMaskInteraction>(value.interaction), value.root};
}
NexoraTwoDMaskApiV1 MaskApi() {
  NexoraTwoDMaskApiV1 api{};
  api.struct_size = sizeof(api);
  api.abi_version = 1;
  api.context = this;
  api.set_mask = [](void *p, uint64_t id, const NexoraTwoDMaskV1 *value) {
    return Call(p, [&](auto &s) -> int32_t {
      if (!s.Live(id))
        return Invalid;
      auto *maskScene = s.Scene(id);
      if (!value) {
        bool referenced{};
        if (s.pool)
          s.pool->ForEach([&](const Instance &instance) {
            referenced = referenced || instance.sprite.mask.root == id;
          });
        if (referenced)
          return Lifecycle;
        return maskScene->RemoveMask(id) ? Ok : Invalid;
      }
      if (value->reserved || value->flags > 31)
        return Invalid;
      std::size_t count{};
      if (s.game)
        for (const auto *metadata : s.game->SpriteScenes())
          count += metadata->Masks().size();
      else if (s.session)
        for (const auto &instance : s.session->Instances())
          count += instance.sprites.Masks().size();
      else
        count = maskScene->Masks().size();
      if (count >= 4096 && !maskScene->Masks().contains(id))
        return Unsupported;
      const SpriteMaskSettings settings{{value->source_high, value->source_low},
                                        value->cutoff,
                                        value->opacity,
                                        (value->flags & 1) != 0,
                                        (value->flags & 2) != 0,
                                        (value->flags & 4) != 0,
                                        (value->flags & 8) != 0,
                                        (value->flags & 16) != 0};
      std::vector<SpriteMaskReceiver> receivers;
      if (s.pool)
        s.pool->ForEach([&](const Instance &instance) {
          const auto root = instance.sprite.mask.root;
          if (root && s.Scene(root) == maskScene)
            receivers.push_back(instance.sprite.mask);
        });
      if (!maskScene->SetMask(id, settings, receivers))
        return Invalid;
      s.knownMasks.insert(id);
      return Ok;
    });
  };
  api.get_mask = [](void *p, uint64_t id, NexoraTwoDMaskV1 *output) {
    return Call(p, [&](auto &s) -> int32_t {
      if (!output || !s.Live(id))
        return Invalid;
      const auto &masks = s.Scene(id)->Masks();
      const auto mask = masks.find(id);
      if (mask == masks.end())
        return Invalid;
      *output = MaskValue(mask->second);
      return Ok;
    });
  };
  api.set_receiver = [](void *p, uint64_t id, const NexoraTwoDMaskReceiverV1 *value) {
    return Call(p, [&](auto &s) -> int32_t {
      if (!s.Live(id) || !s.Scene(id)->Find(id))
        return Invalid;
      const auto receiver = value ? s.MaskReceiver(*value) : std::optional(SpriteMaskReceiver{});
      if (!receiver)
        return Invalid;
      auto sprite = *s.Scene(id)->Find(id);
      sprite.mask = *receiver;
      return s.Scene(id)->Set(id, sprite) ? Ok : Invalid;
    });
  };
  api.get_receiver = [](void *p, uint64_t id, NexoraTwoDMaskReceiverV1 *output) {
    return Call(p, [&](auto &s) -> int32_t {
      if (!output || !s.Live(id) || !s.Scene(id)->Find(id))
        return Invalid;
      *output = MaskValue(s.Scene(id)->Find(id)->mask);
      return Ok;
    });
  };
  api.read_instances = [](void *p, const NexoraTwoDInstanceHandle *handles, uint32_t count,
                          NexoraTwoDMaskReceiverV1 *output) {
    return Call(p, [&](auto &s) -> int32_t {
      if (!s.pool)
        return Unsupported;
      if ((!handles && count) || (!output && count) || count > 100000)
        return Invalid;
      std::vector<NexoraTwoDMaskReceiverV1> values;
      values.reserve(count);
      for (std::uint32_t i = 0; i < count; ++i) {
        const auto *instance = s.pool->Find(Decode(handles[i]));
        if (!instance)
          return Invalid;
        values.push_back(MaskValue(instance->sprite.mask));
      }
      if (count)
        std::copy(values.begin(), values.end(), output);
      return Ok;
    });
  };
  api.write_instances = [](void *p, const NexoraTwoDInstanceHandle *handles,
                           const NexoraTwoDMaskReceiverV1 *values, uint32_t count) {
    return Call(p, [&](auto &s) -> int32_t {
      if (!s.pool)
        return Unsupported;
      if ((!handles && count) || (!values && count) || count > 100000)
        return Invalid;
      std::set<std::tuple<std::uint64_t, std::uint32_t, std::uint32_t>> seen;
      std::vector<std::pair<Instance *, SpriteMaskReceiver>> staged;
      staged.reserve(count);
      for (std::uint32_t i = 0; i < count; ++i) {
        auto *instance = s.pool->Find(Decode(handles[i]));
        const auto receiver = s.MaskReceiver(values[i]);
        if (!instance || !receiver ||
            !seen.emplace(handles[i].owner, handles[i].index, handles[i].generation).second)
          return Invalid;
        staged.emplace_back(instance, *receiver);
      }
      for (const auto &[instance, receiver] : staged)
        instance->sprite.mask = receiver;
      return Ok;
    });
  };
  return api;
}
