#include "Nexora/NetworkIntegration/ReplicatedWorld.h"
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
} // namespace nexora::network::integration
