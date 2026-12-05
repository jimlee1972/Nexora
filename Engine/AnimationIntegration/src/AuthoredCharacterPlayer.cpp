#include "Nexora/AnimationIntegration/AuthoredCharacterPlayer.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <type_traits>
#include <utility>
namespace nexora::animation::integration {
namespace {
bool Finite(runtime::SimulationVector v) {
  return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}
bool Time(const AuthoredCharacterClip &clip, double seconds) {
  return std::isfinite(seconds) && seconds >= 0 &&
         (clip.looping ? seconds < clip.duration : seconds <= clip.duration);
}
double Phase(const AuthoredCharacterClip &clip, double seconds) {
  if (!clip.looping)
    return std::clamp(seconds, 0.0, clip.duration);
  double result = std::fmod(seconds, clip.duration);
  if (result < 0)
    result += clip.duration;
  return result >= clip.duration ? 0 : result;
}
std::optional<std::vector<JointPose>> Sample(const AuthoredCharacterClip &clip, double seconds) {
  return clip.poses.Sample((Phase(clip, seconds) / clip.duration) *
                           double(clip.poses.FrameCount() - 1));
}
struct LayerInfo final {
  std::uint64_t id{};
  double duration{};
  bool looping{};
  std::uint32_t frames{};
};
struct LayerState final {
  double time{};
  float weight{};
  bool active{};
};
struct Catalog final {
  std::uint64_t generation{}, skeleton{};
  std::vector<AuthoredCharacterClip> clips;
  std::vector<LayerInfo> layers;
  AdditivePoseMixer mixer;
  AuthoredCharacterConfig config;
  const AuthoredCharacterClip *Find(std::uint64_t id) const {
    const auto found = std::ranges::lower_bound(clips, id, {}, &AuthoredCharacterClip::id);
    return found == clips.end() || found->id != id ? nullptr : &*found;
  }
};
std::optional<AuthoredSyncEntry> SyncEntry(const AuthoredCharacterClip &current, double time,
                                           const AuthoredCharacterClip &selected,
                                           AuthoredClipSync policy) {
  if (!current.looping || !selected.looping)
    return std::nullopt;
  if (current.id == selected.id)
    return AuthoredSyncEntry{current.id, time, time,
                             policy == AuthoredClipSync::MarkersOrPhase &&
                                 !current.sync_markers.empty()};
  std::array<SyncGroupMember, 2> members{
      {{current.id, current.duration, time, 1, {}}, {selected.id, selected.duration, 0, 0, {}}}};
  if (policy == AuthoredClipSync::MarkersOrPhase) {
    members[0].markers = current.sync_markers;
    members[1].markers = selected.sync_markers;
  }
  SyncGroup group;
  if (!group.SetMembers(members))
    return std::nullopt;
  const auto samples = group.Update(0);
  if (!samples)
    return std::nullopt;
  const auto found = std::ranges::find(*samples, selected.id, &SyncGroupSample::clip);
  if (found == samples->end())
    return std::nullopt;
  return AuthoredSyncEntry{current.id, time, found->time, found->marker_synced};
}
double Phase(const LayerInfo &layer, double time) {
  if (!layer.looping)
    return std::clamp(time, 0.0, layer.duration);
  double result = std::fmod(time, layer.duration);
  if (result < 0)
    result += layer.duration;
  return result >= layer.duration ? 0 : result;
}
std::optional<std::vector<JointPose>> Target(const Catalog &catalog,
                                             const AuthoredCharacterClip &clip, double time,
                                             std::span<const LayerState> layers, double offset) {
  auto base = Sample(clip, time);
  if (!base)
    return std::nullopt;
  std::array<AdditivePoseSample, AuthoredCharacterPlayer::MaximumLayers> samples{};
  std::size_t count = 0;
  for (std::size_t i = 0; i < layers.size(); ++i) {
    if (!layers[i].active)
      continue;
    const auto &info = catalog.layers[i];
    samples[count++] = {
        info.id, (Phase(info, layers[i].time + offset) / info.duration) * double(info.frames - 1),
        layers[i].weight};
  }
  if (!count)
    return base;
  return catalog.mixer.Evaluate(catalog.skeleton, *base, std::span(samples).first(count));
}
std::vector<AuthoredLayerFrame> LayerFrames(const Catalog &catalog,
                                            std::span<const LayerState> layers) {
  std::vector<AuthoredLayerFrame> output;
  for (std::size_t i = 0; i < layers.size(); ++i)
    if (layers[i].active) {
      const auto &info = catalog.layers[i];
      output.push_back({info.id, layers[i].time, layers[i].weight,
                        !info.looping && layers[i].time == info.duration});
    }
  return output;
}
static_assert(std::is_nothrow_copy_assignable_v<runtime::CharacterState>);
static_assert(std::is_nothrow_move_constructible_v<AuthoredCharacterFrame>);
} // namespace
struct AuthoredCharacterPlayer::Implementation final {
  std::shared_ptr<const Catalog> catalog;
  CharacterPoseRuntime pose;
  runtime::StandardCharacterMotor motor;
  std::optional<CharacterPoseFrame> visible;
  std::optional<std::uint64_t> last_tick;
  std::uint64_t clip{};
  double time{}, history_seconds{};
  std::vector<LayerState> layers;
};
AuthoredCharacterPlayer::AuthoredCharacterPlayer() = default;
AuthoredCharacterPlayer::~AuthoredCharacterPlayer() = default;
AuthoredCharacterPlayer::AuthoredCharacterPlayer(AuthoredCharacterPlayer &&) noexcept = default;
AuthoredCharacterPlayer &
AuthoredCharacterPlayer::operator=(AuthoredCharacterPlayer &&) noexcept = default;
std::unique_ptr<AuthoredCharacterPlayer> AuthoredCharacterPlayer::Clone() const {
  auto result = std::make_unique<AuthoredCharacterPlayer>();
  if (implementation_)
    result->implementation_ = std::make_unique<Implementation>(*implementation_);
  return result;
}
bool AuthoredCharacterPlayer::Bind(std::uint64_t generation, std::uint64_t skeleton,
                                   std::span<const std::int32_t> parents,
                                   std::span<const math::Matrix4> inverse_bind,
                                   std::span<const AuthoredCharacterClip> clips,
                                   AuthoredCharacterConfig config, math::Vector3 root_translation,
                                   std::span<const AuthoredCharacterLayer> layers) {
  if (!generation || generation <= Generation() || clips.empty() || clips.size() > MaximumClips ||
      layers.size() > MaximumLayers || !std::isfinite(config.maximum_step_seconds) ||
      config.maximum_step_seconds < 1e-6 || config.maximum_step_seconds > 1 ||
      !config.maximum_events || config.maximum_events > ClipEventTrack::MaximumEvents)
    return false;
  std::size_t samples = 0, keys = 0;
  std::vector<SyncGroupMember> sync_members;
  sync_members.reserve(clips.size());
  for (const auto &clip : clips) {
    if (!clip.id || !std::isfinite(clip.duration) || clip.duration < 1e-6 ||
        clip.duration > 86400 || clip.poses.JointCount() != parents.size() ||
        !clip.poses.FrameCount() || (clip.root && clip.root->Duration() != clip.duration) ||
        (clip.root_source != AuthoredRootSource::SeparateTrack &&
         clip.root_source != AuthoredRootSource::CompressedPoseTranslation) ||
        (clip.root_source == AuthoredRootSource::CompressedPoseTranslation && clip.root) ||
        clip.sync_markers.size() > MaximumSyncMarkers ||
        (!clip.looping && !clip.sync_markers.empty()) ||
        (clip.events &&
         (clip.events->Duration() != clip.duration || clip.events->Looping() != clip.looping)))
      return false;
    for (const auto &marker : clip.sync_markers)
      if (marker.name.empty() || marker.name.size() > MaximumSyncMarkerBytes)
        return false;
    sync_members.push_back({clip.id, clip.duration, 0, 1, clip.sync_markers});
    const auto count = std::size_t(clip.poses.JointCount()) * clip.poses.FrameCount();
    if (count > MaximumSamples - samples)
      return false;
    samples += count;
    if (clip.events) {
      if (clip.events->KeyCount() > MaximumEventKeys - keys)
        return false;
      keys += clip.events->KeyCount();
    }
  }
  SyncGroup marker_validation;
  if (!marker_validation.SetMembers(sync_members))
    return false;
  auto next = std::make_unique<Implementation>();
  if (!next->pose.Bind(skeleton, parents, inverse_bind, root_translation))
    return false;
  auto catalog = std::make_shared<Catalog>();
  catalog->clips.assign(clips.begin(), clips.end());
  std::ranges::sort(catalog->clips, {}, &AuthoredCharacterClip::id);
  if (std::ranges::adjacent_find(catalog->clips, {}, &AuthoredCharacterClip::id) !=
      catalog->clips.end())
    return false;
  for (auto &clip : catalog->clips) {
    if (clip.root_source != AuthoredRootSource::CompressedPoseTranslation)
      continue;
    RootTranslationTrack root;
    if (!root.BuildFromPoseStorage(clip.duration, clip.poses))
      return false;
    clip.root = std::move(root);
  }
  std::vector<AdditivePoseLayer> additive;
  for (const auto &layer : layers) {
    if (!std::isfinite(layer.duration) || layer.duration < 1e-6 || layer.duration > 86400 ||
        layer.additive.poses.JointCount() != parents.size())
      return false;
    const auto count =
        std::size_t(layer.additive.poses.JointCount()) * layer.additive.poses.FrameCount();
    if (count > MaximumSamples - samples)
      return false;
    samples += count;
    additive.push_back(layer.additive);
    catalog->layers.push_back(
        {layer.additive.id, layer.duration, layer.looping, layer.additive.poses.FrameCount()});
  }
  if (!additive.empty() && !catalog->mixer.Bind(skeleton, additive))
    return false;
  next->layers.resize(layers.size());
  catalog->generation = generation;
  catalog->skeleton = skeleton;
  catalog->config = config;
  next->catalog = std::move(catalog);
  next->last_tick = LastTick();
  implementation_ = std::move(next);
  return true;
}
void AuthoredCharacterPlayer::Reset() noexcept {
  if (!implementation_)
    return;
  std::ranges::fill(implementation_->layers, LayerState{});
  implementation_->pose.ResetHistory();
  implementation_->motor = {};
  implementation_->visible.reset();
  implementation_->clip = 0;
  implementation_->time = implementation_->history_seconds = 0;
}
bool AuthoredCharacterPlayer::Seek(double clip_seconds) {
  if (!implementation_)
    return false;
  const auto *clip = implementation_->catalog->Find(implementation_->clip);
  if (!clip || !Time(*clip, clip_seconds))
    return false;
  std::ranges::fill(implementation_->layers, LayerState{});
  implementation_->pose.ResetHistory();
  implementation_->motor = {};
  implementation_->visible.reset();
  implementation_->time = clip_seconds;
  implementation_->history_seconds = 0;
  return true;
}
std::uint64_t AuthoredCharacterPlayer::Generation() const noexcept {
  return implementation_ ? implementation_->catalog->generation : 0;
}
std::optional<std::uint64_t> AuthoredCharacterPlayer::CurrentClip() const noexcept {
  return implementation_ && implementation_->clip ? std::optional{implementation_->clip}
                                                  : std::nullopt;
}
double AuthoredCharacterPlayer::CurrentTime() const noexcept {
  return implementation_ ? implementation_->time : 0;
}
std::optional<std::uint64_t> AuthoredCharacterPlayer::LastTick() const noexcept {
  return implementation_ ? implementation_->last_tick : std::nullopt;
}
std::optional<AuthoredCharacterFrame> AuthoredCharacterPlayer::Tick(
    runtime::CharacterState &state, const AuthoredClipCommand &command, std::uint64_t tick,
    double seconds, double yaw, const runtime::PhysicsWorld &physics,
    const runtime::CharacterController &controller, bool ground_ready,
    runtime::SimulationVector external_velocity, std::span<const AuthoredLayerCommand> layers) {
  if (!implementation_ || layers.size() > MaximumLayers || !std::isfinite(seconds) || seconds < 0 ||
      seconds > implementation_->catalog->config.maximum_step_seconds || !std::isfinite(yaw) ||
      !Finite(state.position) || !Finite(state.velocity) || !Finite(external_velocity) ||
      (LastTick() && tick <= *LastTick()) ||
      (!implementation_->visible && (!ground_ready || seconds != 0)) ||
      !std::isfinite(command.transition_seconds) || command.transition_seconds < 0 ||
      command.transition_seconds > 60 || command.synchronization > AuthoredClipSync::MarkersOrPhase)
    return std::nullopt;
  const auto *selected = implementation_->catalog->Find(command.clip);
  if (!selected || !Time(*selected, command.start_seconds))
    return std::nullopt;
  if (command.synchronization != AuthoredClipSync::None &&
      (!selected->looping || !implementation_->visible ||
       !implementation_->catalog->Find(implementation_->clip)->looping))
    return std::nullopt;
  std::array<const AuthoredLayerCommand *, MaximumLayers> commands{};
  for (const auto &command_layer : layers) {
    const auto &infos = implementation_->catalog->layers;
    const auto found = std::ranges::find(infos, command_layer.layer, &LayerInfo::id);
    if (found == infos.end() || !std::isfinite(command_layer.start_seconds) ||
        command_layer.start_seconds < 0 ||
        (found->looping ? command_layer.start_seconds >= found->duration
                        : command_layer.start_seconds > found->duration) ||
        !std::isfinite(command_layer.weight) || command_layer.weight < 0 ||
        command_layer.weight > 1)
      return std::nullopt;
    const auto index = std::size_t(found - infos.begin());
    if (commands[index])
      return std::nullopt;
    commands[index] = &command_layer;
  }
  auto next = std::make_unique<Implementation>(*implementation_);
  auto candidate = state;
  if (!ground_ready) {
    AuthoredCharacterFrame output;
    output.tick = tick;
    output.clip = next->clip;
    output.clip_seconds = next->time;
    output.pose = *next->visible;
    const auto *current = next->catalog->Find(next->clip);
    output.completed = !current->looping && next->time == current->duration;
    output.streaming_pending = true;
    output.layers = LayerFrames(*next->catalog, next->layers);
    candidate.velocity = {};
    next->motor = {};
    output.movement = controller.Move(candidate, {}, physics, false);
    next->last_tick = tick;
    implementation_ = std::move(next);
    state = candidate;
    return output;
  }
  for (std::size_t i = 0; i < next->layers.size(); ++i) {
    auto &layer = next->layers[i];
    const auto *input = commands[i];
    if (!input) {
      layer = {};
      continue;
    }
    if (!layer.active || input->restart)
      layer.time = input->start_seconds;
    layer.active = true;
    layer.weight = input->weight;
    const auto &info = next->catalog->layers[i];
    const double end =
        info.looping ? layer.time + seconds : std::min(info.duration, layer.time + seconds);
    if (!std::isfinite(end) || (seconds > 0 && layer.time < info.duration && end <= layer.time))
      return std::nullopt;
  }
  const bool switched = next->clip != command.clip || command.restart;
  std::optional<AuthoredSyncEntry> synchronization;
  if (switched) {
    if (command.synchronization != AuthoredClipSync::None) {
      synchronization = SyncEntry(*next->catalog->Find(next->clip), next->time, *selected,
                                  command.synchronization);
      if (!synchronization)
        return std::nullopt;
    }
    next->time = command.start_seconds;
    if (synchronization)
      next->time = synchronization->incoming_seconds;
    next->clip = command.clip;
    if (next->visible && command.transition_seconds > 0) {
      const auto target = Target(*next->catalog, *selected, next->time, next->layers, 0);
      std::optional<std::vector<JointPose>> previous;
      if (next->history_seconds > 0 && next->pose.HasVelocityHistory())
        previous = Target(*next->catalog, *selected, next->time - next->history_seconds,
                          next->layers, -next->history_seconds);
      if (!target ||
          ((next->history_seconds > 0 && next->pose.HasVelocityHistory()) && !previous) ||
          !next->pose.BeginTransition(next->catalog->skeleton, *target,
                                      previous ? std::span<const JointPose>(*previous)
                                               : std::span<const JointPose>{},
                                      command.transition_seconds))
        return std::nullopt;
    } else {
      next->pose.ResetHistory();
      next->history_seconds = 0;
    }
  }
  const double end =
      selected->looping ? next->time + seconds : std::min(selected->duration, next->time + seconds);
  if (!std::isfinite(end) || (seconds > 0 && next->time < selected->duration && end <= next->time))
    return std::nullopt;
  auto target = Target(*next->catalog, *selected, end, next->layers, seconds);
  if (!target)
    return std::nullopt;
  auto pose = next->pose.Update(next->catalog->skeleton, *target, seconds);
  if (!pose)
    return std::nullopt;
  math::Vector3 delta{};
  if (selected->root) {
    const auto motion = selected->root->Displacement(next->time, end, selected->looping);
    if (!motion)
      return std::nullopt;
    delta = *motion;
  }
  std::vector<ClipEventOccurrence> events;
  if (selected->events) {
    auto occurrences =
        selected->events->Collect(next->time, end, next->catalog->config.maximum_events);
    if (!occurrences)
      return std::nullopt;
    events = std::move(*occurrences);
  }
  const double cosine = std::cos(yaw), sine = std::sin(yaw);
  runtime::SimulationVector world_delta{cosine * delta.x + sine * delta.z, delta.y,
                                        -sine * delta.x + cosine * delta.z};
  runtime::CharacterMoveResult movement;
  if (seconds > 0) {
    const auto moved = next->motor.TickRootMotion(candidate, world_delta, external_velocity,
                                                  seconds, physics, controller);
    if (!moved)
      return std::nullopt;
    movement = *moved;
  } else
    movement.ground = candidate.ground;
  AuthoredCharacterFrame output{tick,
                                selected->id,
                                Phase(*selected, end),
                                std::move(*pose),
                                world_delta,
                                movement,
                                std::move(events),
                                switched,
                                !selected->looping && end == selected->duration,
                                false,
                                {}};
  for (std::size_t i = 0; i < next->layers.size(); ++i)
    if (next->layers[i].active)
      next->layers[i].time = Phase(next->catalog->layers[i], next->layers[i].time + seconds);
  output.layers = LayerFrames(*next->catalog, next->layers);
  output.synchronization = synchronization;
  next->visible = output.pose;
  if (seconds > 0)
    next->history_seconds = seconds;
  next->time = output.clip_seconds;
  next->last_tick = tick;
  implementation_ = std::move(next);
  state = candidate;
  return output;
}
} // namespace nexora::animation::integration
