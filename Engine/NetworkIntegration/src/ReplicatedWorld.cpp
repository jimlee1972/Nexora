#include "Nexora/NetworkIntegration/ReplicatedCapture.h"
#include "Nexora/NetworkIntegration/ReplicatedInterpolation.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <type_traits>
namespace nexora::network::integration {
namespace {
static_assert(sizeof(double) == 8 && std::numeric_limits<double>::is_iec559);
static_assert(std::is_nothrow_move_assignable_v<runtime::World>);
static_assert(std::is_nothrow_move_assignable_v<std::vector<ReplicatedEntityBinding>>);
static_assert(std::is_nothrow_move_constructible_v<ReplicatedWorldChanges>);
std::optional<runtime::Transform> ValidTransform(runtime::Transform value) noexcept {
  const std::array position{value.x, value.y, value.z};
  const std::array rotation{value.qx, value.qy, value.qz, value.qw};
  const std::array scale{value.sx, value.sy, value.sz};
  for (auto v : position)
    if (!std::isfinite(v) || std::abs(v) > 1e9)
      return {};
  for (auto v : rotation)
    if (!std::isfinite(v) || std::abs(v) > 1e6)
      return {};
  for (auto v : scale)
    if (!std::isfinite(v) || std::abs(v) < 1e-6 || std::abs(v) > 1e6)
      return {};
  return runtime::NormalizedTransform(value);
}
bool Less(NetworkEntityID a, NetworkEntityID b) noexcept {
  return a.index < b.index || (a.index == b.index && a.generation < b.generation);
}
const EntityViewRecord *Find(const EntityViewFrame &frame, NetworkEntityID id) noexcept {
  const auto p =
      std::lower_bound(frame.entities.begin(), frame.entities.end(), id,
                       [](const auto &record, auto value) { return Less(record.entity, value); });
  return p != frame.entities.end() && p->entity == id ? &*p : nullptr;
}
const ReplicatedEntityBinding *Find(std::span<const ReplicatedEntityBinding> bindings,
                                    NetworkEntityID id) noexcept {
  const auto p =
      std::lower_bound(bindings.begin(), bindings.end(), id, [](const auto &binding, auto value) {
        return Less(binding.network, value);
      });
  return p != bindings.end() && p->network == id ? &*p : nullptr;
}
ReplicatedWorldChanges Refused(EntityViewError error) {
  return {ReplicatedWorldError::ViewRejected, error, {}, {}, {}};
}
} // namespace
ReplicationSchema ReplicatedTransformSchema() {
  return {0x3152544e, 1, {{1, WireType::Bytes, FieldCompatibility::Required, {}, "transform"}}};
}
std::vector<std::byte> EncodeReplicatedTransform(const runtime::Transform &input) {
  const auto value = ValidTransform(input);
  if (!value)
    return {};
  const std::array components{value->x,  value->y,  value->z,  value->qx, value->qy,
                              value->qz, value->qw, value->sx, value->sy, value->sz};
  std::vector<std::byte> bytes;
  bytes.reserve(80);
  for (auto component : components) {
    const auto bits = std::bit_cast<std::uint64_t>(component);
    for (unsigned shift = 0; shift < 64; shift += 8)
      bytes.push_back(static_cast<std::byte>((bits >> shift) & 255U));
  }
  return bytes;
}
bool DecodeReplicatedTransform(std::span<const std::byte> bytes,
                               runtime::Transform &output) noexcept {
  if (bytes.size() != 80)
    return false;
  std::array<double, 10> components{};
  for (std::size_t i = 0; i < components.size(); ++i) {
    std::uint64_t bits = 0;
    for (unsigned n = 0; n < 8; ++n)
      bits |= std::to_integer<std::uint64_t>(bytes[i * 8 + n]) << (n * 8);
    components[i] = std::bit_cast<double>(bits);
  }
  const auto value =
      ValidTransform({components[0], components[1], components[2], components[3], components[4],
                      components[5], components[6], components[7], components[8], components[9]});
  if (!value)
    return false;
  output = *value;
  return true;
}
struct ReplicatedTransformWorld::Implementation final {
  EntityViewLimits limits;
  ReplicationSchema schema{ReplicatedTransformSchema()};
  EntityViewReceiver receiver;
  runtime::World world{runtime::WorldKind::Play};
  runtime::Id scene{};
  std::vector<ReplicatedEntityBinding> bindings;
  Implementation(std::uint64_t epoch, EntityViewLimits options)
      : limits(options), receiver(schema, epoch, options) {
    scene = world.LoadScene("Replicated Transform View", true);
    if (!world.Activate(scene))
      throw std::logic_error("replicated scene activation failed");
  }
};
ReplicatedTransformWorld::ReplicatedTransformWorld(std::uint64_t epoch, EntityViewLimits limits)
    : implementation_(std::make_unique<Implementation>(epoch, limits)) {}
ReplicatedTransformWorld::~ReplicatedTransformWorld() = default;
ReplicatedWorldChanges ReplicatedTransformWorld::Apply(std::span<const std::byte> bytes) {
  auto &state = *implementation_;
  EntityViewFrame candidate;
  const auto error = DecodeEntityViewFrame(state.schema, bytes, candidate, state.limits);
  if (error != EntityViewError::None)
    return Refused(error);
  const auto &old = state.receiver.Current();
  if (candidate.epoch != old.epoch)
    return Refused(EntityViewError::EpochMismatch);
  if (candidate.id <= old.id)
    return Refused(EntityViewError::StaleFrame);
  std::vector<runtime::Transform> transforms;
  transforms.reserve(candidate.entities.size());
  for (const auto &record : candidate.entities) {
    const auto field = std::find_if(record.fields.begin(), record.fields.end(),
                                    [](const auto &value) { return value.id == 1; });
    runtime::Transform transform;
    if (field == record.fields.end() || field->wire_type != WireType::Bytes ||
        !DecodeReplicatedTransform(field->payload, transform))
      return {ReplicatedWorldError::InvalidTransform, EntityViewError::None, {}, {}, {}};
    transforms.push_back(transform);
  }
  auto world = state.world;
  ReplicatedWorldChanges changes;
  runtime::WorldCommandBuffer departed;
  for (const auto &binding : state.bindings)
    if (!Find(candidate, binding.network)) {
      changes.departed.push_back(binding);
      departed.DestroyEntity(binding.local);
    }
  if (!departed.Apply(world))
    return {ReplicatedWorldError::WorldRejected, EntityViewError::None, {}, {}, {}};
  std::vector<ReplicatedEntityBinding> bindings;
  bindings.reserve(candidate.entities.size());
  std::vector<runtime::TransformWrite> writes;
  writes.reserve(candidate.entities.size());
  for (std::size_t i = 0; i < candidate.entities.size(); ++i) {
    const auto &record = candidate.entities[i];
    const auto *existing = Find(state.bindings, record.entity);
    const auto local = existing ? existing->local : world.CreateEntity(state.scene).id;
    const ReplicatedEntityBinding binding{record.entity, local};
    bindings.push_back(binding);
    writes.push_back({local, transforms[i]});
    if (!existing)
      changes.spawned.push_back(binding);
    else {
      const auto *before = Find(old, record.entity);
      if (!before)
        return {ReplicatedWorldError::WorldRejected, EntityViewError::None, {}, {}, {}};
      if (before->fields != record.fields || before->unknown_fields != record.unknown_fields)
        changes.updated.push_back(binding);
    }
  }
  if (!world.SetTransforms(writes))
    return {ReplicatedWorldError::WorldRejected, EntityViewError::None, {}, {}, {}};
  const auto admission = state.receiver.Apply(bytes);
  if (admission.error != EntityViewError::None)
    return Refused(admission.error);
  // Every potentially throwing operation is above this point. The owner is externally serialized.
  state.world = std::move(world);
  state.bindings = std::move(bindings);
  return changes;
}
bool ReplicatedTransformWorld::ResetEpoch(std::uint64_t epoch) {
  auto &state = *implementation_;
  if (epoch <= state.receiver.Current().epoch)
    return false;
  auto world = state.world;
  runtime::WorldCommandBuffer commands;
  for (const auto &binding : state.bindings)
    commands.DestroyEntity(binding.local);
  if (!commands.Apply(world))
    return false;
  if (!state.receiver.ResetEpoch(epoch))
    return false;
  state.world = std::move(world);
  state.bindings.clear();
  return true;
}
std::optional<runtime::Id> ReplicatedTransformWorld::Resolve(NetworkEntityID id) const noexcept {
  const auto *binding = Find(implementation_->bindings, id);
  return binding ? std::optional{binding->local} : std::nullopt;
}
std::optional<NetworkEntityID> ReplicatedTransformWorld::Resolve(runtime::Id id) const noexcept {
  for (const auto &binding : implementation_->bindings)
    if (binding.local == id)
      return binding.network;
  return {};
}
const runtime::World &ReplicatedTransformWorld::World() const noexcept {
  return implementation_->world;
}
runtime::Id ReplicatedTransformWorld::Scene() const noexcept { return implementation_->scene; }
std::span<const ReplicatedEntityBinding> ReplicatedTransformWorld::Bindings() const noexcept {
  return implementation_->bindings;
}
const EntityViewFrame &ReplicatedTransformWorld::Current() const noexcept {
  return implementation_->receiver.Current();
}
std::size_t ReplicatedTransformWorld::HistoryIndices() const noexcept {
  return implementation_->receiver.HistoryIndices();
}
namespace {
const ReplicatedPose *FindPose(std::span<const ReplicatedPose> poses,
                               ReplicatedEntityBinding binding) noexcept {
  const auto found =
      std::lower_bound(poses.begin(), poses.end(), binding.network,
                       [](const auto &pose, auto id) { return Less(pose.binding.network, id); });
  return found != poses.end() && found->binding == binding ? &*found : nullptr;
}
bool MirroredAcross(const runtime::Transform &a, const runtime::Transform &b) noexcept {
  return std::signbit(a.sx) != std::signbit(b.sx) || std::signbit(a.sy) != std::signbit(b.sy) ||
         std::signbit(a.sz) != std::signbit(b.sz);
}
std::optional<runtime::Transform> InterpolatePose(const runtime::Transform &a,
                                                  const runtime::Transform &b, double t) noexcept {
  if (t <= 0)
    return a;
  if (t >= 1)
    return b;
  std::array left{a.qx, a.qy, a.qz, a.qw}, right{b.qx, b.qy, b.qz, b.qw};
  double dot = 0;
  for (unsigned i = 0; i < 4; ++i)
    dot += left[i] * right[i];
  if (dot < 0) {
    dot = -dot;
    for (auto &value : right)
      value = -value;
  }
  dot = std::clamp(dot, 0.0, 1.0);
  std::array<double, 4> rotation{};
  if (dot > 0.9995) {
    for (unsigned i = 0; i < 4; ++i)
      rotation[i] = std::lerp(left[i], right[i], t);
  } else {
    const auto angle = std::acos(dot), denominator = std::sin(angle);
    const auto wa = std::sin((1 - t) * angle) / denominator, wb = std::sin(t * angle) / denominator;
    for (unsigned i = 0; i < 4; ++i)
      rotation[i] = wa * left[i] + wb * right[i];
  }
  return runtime::NormalizedTransform({std::lerp(a.x, b.x, t), std::lerp(a.y, b.y, t),
                                       std::lerp(a.z, b.z, t), rotation[0], rotation[1],
                                       rotation[2], rotation[3], std::lerp(a.sx, b.sx, t),
                                       std::lerp(a.sy, b.sy, t), std::lerp(a.sz, b.sz, t)});
}
} // namespace
struct ReplicatedTransformInterpolation::Implementation final {
  struct Frame final {
    std::uint64_t timestamp{}, id{};
    std::vector<ReplicatedPose> poses;
  };
  static_assert(std::is_nothrow_assignable_v<std::optional<Frame> &, Frame &&>);
  const ReplicatedTransformWorld *source;
  std::uint64_t epoch;
  std::size_t capacity, count{}, start{};
  std::array<std::optional<Frame>, 32> frames;
  Implementation(const ReplicatedTransformWorld &owner, ReplicatedInterpolationOptions options)
      : source(&owner), epoch(owner.Current().epoch), capacity(options.maximum_frames) {
    if (capacity < 2 || capacity > 32)
      throw std::invalid_argument("invalid replicated interpolation capacity");
  }
  const Frame &At(std::size_t offset) const noexcept {
    return *frames[(start + offset) % capacity];
  }
};
ReplicatedTransformInterpolation::ReplicatedTransformInterpolation(
    const ReplicatedTransformWorld &source, ReplicatedInterpolationOptions options)
    : implementation_(std::make_unique<Implementation>(source, options)) {}
ReplicatedTransformInterpolation::~ReplicatedTransformInterpolation() = default;
ReplicatedInterpolationError ReplicatedTransformInterpolation::Capture(std::uint64_t timestamp) {
  using Error = ReplicatedInterpolationError;
  auto &state = *implementation_;
  const auto &view = state.source->Current();
  if (view.epoch != state.epoch)
    return Error::EpochMismatch;
  if (!view.id)
    return Error::NoPublishedFrame;
  if (state.count && view.id <= state.At(state.count - 1).id)
    return Error::StaleFrame;
  if (state.count && timestamp <= state.At(state.count - 1).timestamp)
    return Error::InvalidTimestamp;
  const auto bindings = state.source->Bindings();
  if (bindings.size() != view.entities.size() || bindings.size() > 64)
    return Error::InvalidSource;
  const auto poses = state.source->World().SceneWorldPoses(state.source->Scene());
  if (!poses || poses->size() != bindings.size())
    return Error::InvalidSource;
  Implementation::Frame frame{timestamp, view.id, {}};
  frame.poses.reserve(bindings.size());
  for (const auto &binding : bindings) {
    const auto found = std::find_if(poses->begin(), poses->end(),
                                    [&](const auto &pose) { return pose.id == binding.local; });
    if (found == poses->end() || !ValidTransform(found->transform))
      return Error::InvalidSource;
    frame.poses.push_back({binding, found->transform});
  }
  // All potentially throwing work is above. Optional frame move-assignment is proven noexcept.
  state.frames[(state.start + state.count) % state.capacity] = std::move(frame);
  if (state.count == state.capacity)
    state.start = (state.start + 1) % state.capacity;
  else
    ++state.count;
  return Error::None;
}
ReplicatedPoseSample ReplicatedTransformInterpolation::Sample(std::uint64_t timestamp) const {
  using Error = ReplicatedInterpolationError;
  const auto &state = *implementation_;
  ReplicatedPoseSample result;
  result.epoch = state.epoch;
  result.requested_timestamp = timestamp;
  if (state.source->Current().epoch != state.epoch) {
    result.error = Error::EpochMismatch;
    return result;
  }
  if (!state.count) {
    result.error = Error::NoFrames;
    return result;
  }
  const auto &latest = state.At(state.count - 1);
  result.frame = latest.id;
  if (state.source->Current().id != latest.id) {
    result.error = Error::SourceNotCaptured;
    return result;
  }
  const auto *left = &state.At(0), *right = left;
  if (timestamp <= left->timestamp)
    result.clamped = timestamp < left->timestamp;
  else if (timestamp >= latest.timestamp) {
    left = right = &latest;
    result.clamped = timestamp > latest.timestamp;
  } else
    for (std::size_t i = 1; i < state.count; ++i) {
      right = &state.At(i);
      if (timestamp <= right->timestamp) {
        left = &state.At(i - 1);
        break;
      }
    }
  result.left_timestamp = left->timestamp;
  result.right_timestamp = right->timestamp;
  const double weight =
      right->timestamp == left->timestamp
          ? 0.0
          : std::clamp(static_cast<double>(timestamp - left->timestamp) /
                           static_cast<double>(right->timestamp - left->timestamp),
                       0.0, 1.0);
  result.entities.reserve(latest.poses.size());
  for (const auto &current : latest.poses) {
    const auto *a = FindPose(left->poses, current.binding),
               *b = FindPose(right->poses, current.binding);
    if (!a || !b || MirroredAcross(a->transform, b->transform)) {
      result.entities.push_back(current);
      ++result.snapped_entities;
      continue;
    }
    const auto transform = InterpolatePose(a->transform, b->transform, weight);
    if (!transform) {
      result.error = Error::InvalidSource;
      result.entities.clear();
      return result;
    }
    result.entities.push_back({current.binding, *transform});
  }
  return result;
}
bool ReplicatedTransformInterpolation::ResetEpoch(std::uint64_t epoch) noexcept {
  auto &state = *implementation_;
  if (epoch <= state.epoch || epoch != state.source->Current().epoch)
    return false;
  for (auto &frame : state.frames)
    frame.reset();
  state.count = state.start = 0;
  state.epoch = epoch;
  return true;
}
ReplicatedInterpolationState ReplicatedTransformInterpolation::State() const noexcept {
  const auto &state = *implementation_;
  if (!state.count)
    return {state.epoch, 0, 0, 0, 0, state.capacity};
  return {state.epoch,           state.At(state.count - 1).id,
          state.At(0).timestamp, state.At(state.count - 1).timestamp,
          state.count,           state.capacity};
}
ReplicatedCaptureResult CaptureReplicatedTransformView(
    const runtime::World &source, runtime::Id scene, const ServerEntityMap &mapping,
    std::span<const runtime::Id> candidates, const IInterestProvider &interest, ConnectionID viewer,
    std::uint64_t epoch, std::uint64_t frame, EntityViewFrame &output, EntityViewLimits limits) {
  using Error = ReplicatedCaptureError;
  static_assert(std::is_nothrow_move_assignable_v<EntityViewFrame>);
  if (limits.maximum_bytes < 40 || limits.maximum_bytes > 65536 || !limits.maximum_entities ||
      limits.maximum_entities > 64 || !limits.maximum_fields || limits.maximum_fields > 256 ||
      limits.maximum_history_indices < limits.maximum_entities ||
      limits.maximum_history_indices > 4096)
    return {Error::ViewRejected, EntityViewError::InvalidLimits};
  if (!viewer || !epoch || !frame)
    return {Error::ViewRejected, EntityViewError::Malformed};
  if (source.Kind() != runtime::WorldKind::Play || candidates.size() > 4096)
    return {Error::InvalidSource};
  const auto *record = source.FindScene(scene);
  if (!record || record->state != runtime::SceneState::Active || record->entities.size() > 4096)
    return {Error::InvalidSource};
  std::array<runtime::Id, 4096> identities{};
  std::copy(candidates.begin(), candidates.end(), identities.begin());
  const auto end = identities.begin() + candidates.size();
  std::sort(identities.begin(), end);
  if ((!candidates.empty() && !identities[0]) || std::adjacent_find(identities.begin(), end) != end)
    return {Error::InvalidSource};
  auto poses = source.SceneWorldPoses(scene);
  if (!poses)
    return {Error::InvalidSource};
  std::sort(poses->begin(), poses->end(), [](const auto &a, const auto &b) { return a.id < b.id; });
  std::vector<EntityViewRecord> records;
  records.reserve(candidates.size());
  for (auto local : candidates) {
    const auto network = mapping.Resolve(local);
    const auto pose = std::lower_bound(poses->begin(), poses->end(), local,
                                       [](const auto &value, auto id) { return value.id < id; });
    if (!network || !network->IsValid() || mapping.Resolve(*network) != local ||
        pose == poses->end() || pose->id != local)
      return {Error::InvalidSource};
    auto bytes = EncodeReplicatedTransform(pose->transform);
    if (bytes.empty())
      return {Error::InvalidTransform};
    records.push_back({*network, {{1, WireType::Bytes, std::move(bytes)}}, {}});
  }
  EntityViewFrame captured;
  const auto error = BuildEntityViewFrame(ReplicatedTransformSchema(), epoch, frame, records,
                                          interest, viewer, captured, limits);
  if (error != EntityViewError::None)
    return {Error::ViewRejected, error};
  output = std::move(captured);
  return {};
}
} // namespace nexora::network::integration
