using AnimatorKey = std::tuple<std::uint32_t, std::uint64_t, std::uint32_t, std::uint32_t>;
struct MachineBinding {
  AnimationStateMachine machine;
  bool automatic{true};
  std::shared_ptr<const Bytes> events;
  std::size_t graphBytes{};
  std::shared_ptr<const AnimationGraph> authored;
};
std::map<AnimatorKey, MachineBinding> machines;
std::optional<AnimatorKey> AnimatorTarget(const NexoraTwoDAnimatorTargetV1 *target) const {
  if (!target || target->reserved || target->kind > 1 || !target->identity)
    return {};
  const AnimatorKey key{target->kind, target->identity, target->index, target->generation};
  return AnimatorSprite(key) ? std::optional(key) : std::nullopt;
}
const Sprite *AnimatorSprite(const AnimatorKey &key) const {
  const auto [kind, identity, index, generation] = key;
  if (!kind) {
    if (index || generation || !Live(identity))
      return nullptr;
    return Scene(identity)->Find(identity);
  }
  const auto *instance = pool ? pool->Find({identity, index, generation}) : nullptr;
  return instance ? &instance->sprite : nullptr;
}
std::optional<Sprite> AnimatorSample(const AnimatorKey &key,
                                     const AnimationStateMachine &machine) const {
  const auto *current = AnimatorSprite(key);
  const auto sample = machine.Sample();
  if (!current || !sample)
    return {};
  auto sprite = *current;
  sprite.source = sample->source;
  if (!sample->source) {
    const auto state =
        std::ranges::find(machine.Graph().states, sample->state, &AnimationState::id);
    sprite.atlas = state->clip.atlas;
    sprite.region = sample->region;
  }
  return ValidateSprite(sprite) ? std::optional(sprite) : std::nullopt;
}
bool PublishAnimator(const AnimatorKey &key, const Sprite &sprite) {
  const auto [kind, identity, index, generation] = key;
  if (!kind)
    return Scene(identity)->Set(identity, sprite);
  auto *instance = pool ? pool->Find({identity, index, generation}) : nullptr;
  if (!instance)
    return false;
  instance->sprite = sprite;
  return true;
}
static Bytes AnimatorEvents(const StateMachineUpdate &update) {
  detail::Writer writer;
  writer.U32(static_cast<std::uint32_t>(update.transitions.size()));
  for (auto id : update.transitions)
    writer.U32(id);
  writer.U32(static_cast<std::uint32_t>(update.events.size()));
  for (const auto &event : update.events)
    writer.Text(event);
  return std::move(writer.bytes);
}
static NexoraTwoDAnimatorStateV1 AnimatorState(const StateMachineUpdate &sample) {
  return {sample.state,
          sample.region,
          sample.source ? sample.source->high : 0,
          sample.source ? sample.source->low : 0,
          std::uint32_t(sample.finished),
          0};
}
static int32_t AnimatorBytes(const Bytes &value, void *output, std::uint32_t capacity,
                             std::uint32_t *bytes) {
  if (!bytes || (!output && capacity))
    return Invalid;
  *bytes = static_cast<std::uint32_t>(value.size());
  if (!capacity)
    return Ok;
  if (capacity < value.size())
    return Unsupported;
  if (!value.empty())
    std::memcpy(output, value.data(), value.size());
  return Ok;
}
bool AdvanceMachines(double seconds, bool initializeOnly = false) {
  if (!std::isfinite(seconds) || seconds < 0)
    return false;
  auto staged = machines;
  std::vector<const SpriteScene *> scenes;
  if (game)
    scenes = game->SpriteScenes();
  else if (session) {
    for (const auto &instance : session->Instances())
      scenes.push_back(&instance.sprites);
  } else
    scenes.push_back(scene);
  for (const auto *metadata : scenes)
    for (const auto &[id, graph] : metadata->Animators()) {
      const AnimatorKey key{0, id, 0, 0};
      const auto old = staged.find(key);
      if (old != staged.end() && (!old->second.authored || old->second.authored == graph))
        continue;
      MachineBinding value;
      if (old != staged.end())
        value = old->second;
      if (old == staged.end() || value.machine.Graph().id != graph->id) {
        if (!value.machine.Bind(*graph))
          return false;
      } else if (!value.machine.Rebind(*graph))
        return false;
      value.authored = graph;
      value.graphBytes = EncodeAnimationGraph(*graph).size();
      value.events = std::make_shared<const Bytes>(AnimatorEvents(*value.machine.Sample()));
      staged.insert_or_assign(key, std::move(value));
    }
  std::erase_if(staged, [&](const auto &entry) {
    if (!AnimatorSprite(entry.first))
      return true;
    return entry.second.authored &&
           !Scene(std::get<1>(entry.first))->Animators().contains(std::get<1>(entry.first));
  });
  std::size_t graphBytes{};
  for (const auto &[key, binding] : staged) {
    static_cast<void>(key);
    graphBytes += binding.graphBytes;
  }
  if (staged.size() > 4096 || graphBytes > 64 * 1024 * 1024)
    return false;
  std::vector<std::pair<AnimatorKey, Sprite>> writes;
  std::size_t eventBytes{};
  for (auto it = staged.begin(); it != staged.end();) {
    if (!AnimatorSprite(it->first)) {
      it = staged.erase(it);
      continue;
    }
    if (it->second.automatic || initializeOnly) {
      const auto update =
          initializeOnly ? it->second.machine.Sample() : it->second.machine.Advance(seconds);
      const auto sprite = AnimatorSample(it->first, it->second.machine);
      if (!update || !sprite)
        return false;
      if (!initializeOnly)
        it->second.events = std::make_shared<const Bytes>(AnimatorEvents(*update));
      writes.emplace_back(it->first, *sprite);
    }
    if (it->second.events)
      eventBytes += it->second.events->size();
    if (eventBytes > 64 * 1024 * 1024)
      return false;
    ++it;
  }
  for (const auto &[key, sprite] : writes)
    if (!PublishAnimator(key, sprite))
      return false;
  machines.swap(staged);
  return true;
}
NexoraTwoDAnimatorApiV1 AnimatorApi() {
  NexoraTwoDAnimatorApiV1 api{};
  api.struct_size = sizeof(api);
  api.abi_version = 1;
  api.context = this;
  api.bind = [](void *p, const NexoraTwoDAnimatorTargetV1 *target, const void *data,
                uint32_t size) {
    return Call(p, [&](auto &s) -> int32_t {
      const auto key = s.AnimatorTarget(target);
      if (!key || (!data && size) || size > 8 * 1024 * 1024)
        return Invalid;
      if (!size) {
        s.machines.erase(*key);
        if (!target->kind)
          s.Scene(target->identity)->RemoveAnimator(target->identity);
        return Ok;
      }
      const auto graph = DecodeAnimationGraph({static_cast<const std::byte *>(data), size});
      if (!graph || (s.machines.size() >= 4096 && !s.machines.contains(*key)))
        return Invalid;
      std::size_t graphBytes = size;
      for (const auto &[other, binding] : s.machines)
        if (other != *key && s.AnimatorSprite(other))
          graphBytes += binding.graphBytes;
      if (graphBytes > 64 * 1024 * 1024)
        return Invalid;
      MachineBinding value;
      value.graphBytes = size;
      if (!value.machine.Bind(*graph))
        return Invalid;
      const auto sprite = s.AnimatorSample(*key, value.machine);
      if (!sprite)
        return Invalid;
      value.events = std::make_shared<const Bytes>(AnimatorEvents(*value.machine.Sample()));
      s.machines.insert_or_assign(*key, std::move(value));
      if (!s.PublishAnimator(*key, *sprite))
        return Lifecycle;
      if (!target->kind)
        s.animations.erase(target->identity);
      return Ok;
    });
  };
  api.set_parameter = [](void *p, const NexoraTwoDAnimatorTargetV1 *target, uint32_t id,
                         const NexoraTwoDAnimatorValueV1 *value) {
    return Call(p, [&](auto &s) -> int32_t {
      const auto key = s.AnimatorTarget(target);
      if (!key || !value || value->reserved || value->type > 3 || !std::isfinite(value->floating))
        return Invalid;
      const auto found = s.machines.find(*key);
      if (found == s.machines.end())
        return Invalid;
      auto &machine = found->second.machine;
      if (value->type == 2)
        return !value->integer && machine.Set(id, value->floating) ? Ok : Invalid;
      if (value->floating != 0 || (value->type != 1 && value->integer != 0 && value->integer != 1))
        return Invalid;
      if (value->type == 3)
        return (value->integer ? machine.Trigger(id) : machine.ResetTrigger(id)) ? Ok : Invalid;
      return machine.Set(id, value->type == 1 ? AnimationValue(value->integer)
                                              : AnimationValue(bool(value->integer)))
                 ? Ok
                 : Invalid;
    });
  };
  api.get_parameter = [](void *p, const NexoraTwoDAnimatorTargetV1 *target, uint32_t id,
                         NexoraTwoDAnimatorValueV1 *output) {
    return Call(p, [&](auto &s) -> int32_t {
      const auto key = s.AnimatorTarget(target);
      if (!key || !output || !s.machines.contains(*key))
        return Invalid;
      const auto &machine = s.machines.at(*key).machine;
      const auto value = machine.Get(id);
      if (!value)
        return Invalid;
      const auto parameter =
          std::ranges::find(machine.Graph().parameters, id, &AnimationParameter::id);
      NexoraTwoDAnimatorValueV1 result{};
      result.type = std::uint32_t(parameter->type);
      if (const auto *floating = std::get_if<double>(&*value))
        result.floating = *floating;
      else if (const auto *integer = std::get_if<std::int64_t>(&*value))
        result.integer = *integer;
      else
        result.integer = std::get<bool>(*value);
      *output = result;
      return Ok;
    });
  };
  api.set_playback = [](void *p, const NexoraTwoDAnimatorTargetV1 *target,
                        const NexoraTwoDAnimatorPlaybackV1 *value) {
    return Call(p, [&](auto &s) -> int32_t {
      const auto key = s.AnimatorTarget(target);
      if (!key || !value || value->reserved || value->flags > 3 || !s.machines.contains(*key))
        return Invalid;
      auto &binding = s.machines.at(*key);
      if (!binding.machine.SetSpeed(value->speed))
        return Invalid;
      binding.machine.Pause((value->flags & 1) != 0);
      binding.automatic = (value->flags & 2) != 0;
      return Ok;
    });
  };
  api.get_playback = [](void *p, const NexoraTwoDAnimatorTargetV1 *target,
                        NexoraTwoDAnimatorPlaybackV1 *output) {
    return Call(p, [&](auto &s) -> int32_t {
      const auto key = s.AnimatorTarget(target);
      if (!key || !output || !s.machines.contains(*key))
        return Invalid;
      const auto &binding = s.machines.at(*key);
      *output = {binding.machine.Speed(),
                 std::uint32_t(binding.machine.Paused()) | (std::uint32_t(binding.automatic) << 1),
                 0};
      return Ok;
    });
  };
  api.advance = [](void *p, const NexoraTwoDAnimatorTargetV1 *target, double seconds,
                   NexoraTwoDAnimatorStateV1 *output) {
    return Call(p, [&](auto &s) -> int32_t {
      const auto key = s.AnimatorTarget(target);
      if (!key || !output || !s.machines.contains(*key))
        return Invalid;
      auto candidate = s.machines.at(*key);
      const auto update = candidate.machine.Advance(seconds);
      const auto sprite = s.AnimatorSample(*key, candidate.machine);
      if (!update || !sprite)
        return Invalid;
      candidate.events = std::make_shared<const Bytes>(AnimatorEvents(*update));
      std::size_t totalEvents = candidate.events->size();
      for (const auto &[other, binding] : s.machines)
        if (other != *key && binding.events) {
          if (binding.events->size() > 64 * 1024 * 1024 - totalEvents)
            return Unsupported;
          totalEvents += binding.events->size();
        }
      if (!s.PublishAnimator(*key, *sprite))
        return Lifecycle;
      s.machines.at(*key) = std::move(candidate);
      *output = AnimatorState(*update);
      return Ok;
    });
  };
  api.read_state = [](void *p, const NexoraTwoDAnimatorTargetV1 *target,
                      NexoraTwoDAnimatorStateV1 *output) {
    return Call(p, [&](auto &s) -> int32_t {
      const auto key = s.AnimatorTarget(target);
      if (!key || !output || !s.machines.contains(*key))
        return Invalid;
      *output = AnimatorState(*s.machines.at(*key).machine.Sample());
      return Ok;
    });
  };
  api.save = [](void *p, const NexoraTwoDAnimatorTargetV1 *target, void *output, uint32_t capacity,
                uint32_t *bytes) {
    return Call(p, [&](auto &s) -> int32_t {
      const auto key = s.AnimatorTarget(target);
      if (!key || !s.machines.contains(*key))
        return Invalid;
      const auto &binding = s.machines.at(*key);
      detail::Writer writer;
      writer.U32(0x4241324e);
      writer.U32(1);
      writer.U32(binding.automatic);
      writer.Data(binding.machine.Save());
      return AnimatorBytes(writer.bytes, output, capacity, bytes);
    });
  };
  api.restore = [](void *p, const NexoraTwoDAnimatorTargetV1 *target, const void *data,
                   uint32_t size) {
    return Call(p, [&](auto &s) -> int32_t {
      const auto key = s.AnimatorTarget(target);
      if (!key || !data || size > 4096 || !s.machines.contains(*key))
        return Invalid;
      detail::Reader reader({static_cast<const std::byte *>(data), size});
      if (reader.U32() != 0x4241324e || reader.U32() != 1)
        return Invalid;
      const auto automatic = reader.U32();
      const auto payload = reader.Data(4096);
      auto candidate = s.machines.at(*key);
      if (automatic > 1 || !reader.Done() || !candidate.machine.Restore(payload))
        return Invalid;
      candidate.automatic = automatic;
      const auto sprite = s.AnimatorSample(*key, candidate.machine);
      candidate.events = std::make_shared<const Bytes>(AnimatorEvents(*candidate.machine.Sample()));
      if (!sprite || !s.PublishAnimator(*key, *sprite))
        return Invalid;
      s.machines.at(*key) = std::move(candidate);
      return Ok;
    });
  };
  api.read_events = [](void *p, const NexoraTwoDAnimatorTargetV1 *target, void *output,
                       uint32_t capacity, uint32_t *bytes) {
    return Call(p, [&](auto &s) -> int32_t {
      const auto key = s.AnimatorTarget(target);
      if (!key || !s.machines.contains(*key))
        return Invalid;
      return AnimatorBytes(*s.machines.at(*key).events, output, capacity, bytes);
    });
  };
  return api;
}
