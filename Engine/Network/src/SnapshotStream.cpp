#include "Nexora/Network/SnapshotStream.h"
#include "Nexora/Network/EntityViewFanout.h"
#include "Nexora/Network/EntityViewStream.h"
#include "Nexora/Network/PeerEntityViewStream.h"
#include "Nexora/Network/ReliableEntityEvents.h"
#include "Nexora/Network/RpcDispatch.h"
#include "Nexora/Network/RpcFanout.h"
#include <algorithm>
#include <array>
#include <limits>
#include <stdexcept>
#include <type_traits>
#include <utility>
namespace nexora::network {
namespace {
// Publish only through the event's proven move operations. Some standard libraries do not
// annotate optional's converting assignment noexcept even when these operations cannot throw.
// emplace performs only T's move construction; the engaged path performs only move assignment.
template <class T> void PublishOwnedValue(std::optional<T> &destination, T &&value) noexcept {
  static_assert(std::is_nothrow_move_constructible_v<T> && std::is_nothrow_move_assignable_v<T> &&
                std::is_nothrow_destructible_v<T>);
  if (destination)
    *destination = std::move(value);
  else
    destination.emplace(std::move(value));
}
constexpr std::array AckMagic{std::byte{'N'}, std::byte{'R'}, std::byte{'A'}, std::byte{'1'}};
constexpr std::array RequestMagic{std::byte{'N'}, std::byte{'R'}, std::byte{'R'}, std::byte{'1'}};
constexpr std::array DataMagic{std::byte{'N'}, std::byte{'D'}, std::byte{'P'}, std::byte{'1'}};
bool Magic(std::span<const std::byte> b, const std::array<std::byte, 4> &m) {
  return b.size() >= m.size() && std::equal(m.begin(), m.end(), b.begin());
}
std::array<std::byte, 12> Control(bool request, std::uint64_t id) {
  std::array<std::byte, 12> b{};
  const auto &magic = request ? RequestMagic : AckMagic;
  std::copy(magic.begin(), magic.end(), b.begin());
  for (unsigned n = 0; n < 8; ++n)
    b[4 + n] = static_cast<std::byte>((id >> (8 * n)) & 255U);
  return b;
}
std::uint64_t Identity(std::span<const std::byte> b) {
  std::uint64_t id = 0;
  for (unsigned n = 0; n < 8; ++n)
    id |= std::to_integer<std::uint64_t>(b[4 + n]) << (8 * n);
  return id;
}
// Bound input traversal and copies before the general standalone codecs allocate. Encoded PRSN
// consists of28 header bytes and7 TLV bytes per field, plus opaque payloads.
bool Bounded(const Snapshot &snapshot, std::size_t fields, std::size_t bytes, std::size_t &charge) {
  if (!snapshot.id || snapshot.fields.size() > fields ||
      snapshot.unknown_fields.size() > fields - snapshot.fields.size() || bytes < 28)
    return false;
  charge = 28;
  auto add = [&](const auto &values) {
    for (const auto &field : values) {
      if (bytes - charge < 7 || field.payload.size() > bytes - charge - 7)
        return false;
      charge += 7 + field.payload.size();
    }
    return true;
  };
  return add(snapshot.fields) && add(snapshot.unknown_fields);
}
} // namespace
struct SnapshotReplicationStream::Implementation final {
  struct Retained final {
    Snapshot snapshot;
    std::size_t charge{};
  };
  static_assert(std::is_nothrow_move_constructible_v<Snapshot> &&
                std::is_nothrow_move_assignable_v<Snapshot> &&
                std::is_nothrow_move_constructible_v<Retained> &&
                std::is_nothrow_move_assignable_v<Retained>);
  ReliableMessageChannel &channel;
  ReplicationSchema schema;
  SnapshotStreamOptions options;
  std::uint64_t epoch{}, last_submitted{}, acknowledged{}, last_received{};
  std::size_t tx_bytes{}, rx_bytes{};
  bool force_full{true};
  std::vector<Retained> tx, rx;
  std::optional<Snapshot> ready;
  static ReplicationSchema Checked(const ReplicationSchema &schema, SnapshotStreamOptions o) {
    // A full packet containing one empty required TLV needs at least78 bytes. A TX budget for
    // two maximum wire sizes allows an acknowledged baseline plus a maximum pending snapshot.
    if (o.maximum_wire_bytes < 78 || o.maximum_wire_bytes > 65536 || !o.maximum_fields ||
        o.maximum_fields > 256 || o.maximum_transmit_snapshots < 2 ||
        o.maximum_transmit_snapshots > 8 || !o.maximum_receive_baselines ||
        o.maximum_receive_baselines > 8 || o.maximum_retained_bytes < 2 * o.maximum_wire_bytes ||
        o.maximum_retained_bytes > 131072)
      throw std::invalid_argument("invalid snapshot stream bounds");
    if (!schema.IsValid() || schema.Fields().size() > o.maximum_fields)
      throw std::invalid_argument("invalid snapshot stream schema");
    for (const auto &field : schema.Fields())
      if (field.wire_type < WireType::Unsigned || field.wire_type > WireType::Bytes ||
          field.compatibility > FieldCompatibility::Required || field.name.size() > 64)
        throw std::invalid_argument("invalid snapshot stream schema field");
    return schema;
  }
  Implementation(ReliableMessageChannel &c, const ReplicationSchema &s, SnapshotStreamOptions o)
      : channel(c), schema(Checked(s, o)), options(o), epoch(c.Epoch()) {
    if (o.maximum_wire_bytes > c.MaximumMessageBytes())
      throw std::invalid_argument("snapshot stream exceeds borrowed channel bound");
    // The acknowledged baseline shares both the TX slot cap and canonical byte cap.
    tx.reserve(o.maximum_transmit_snapshots);
    rx.reserve(o.maximum_receive_baselines);
  }
  bool Current() const noexcept { return epoch == channel.Epoch(); }
  DeltaWireLimits Limits() const noexcept {
    return {options.maximum_wire_bytes, options.maximum_fields};
  }
  std::size_t SnapshotBytes() const noexcept {
    return options.maximum_wire_bytes - DeltaWireHeaderBytes - 5;
  }
  static auto Find(std::vector<Retained> &records, std::uint64_t id) {
    return std::find_if(records.begin(), records.end(),
                        [&](const auto &r) { return r.snapshot.id == id; });
  }
};
SnapshotReplicationStream::SnapshotReplicationStream(ReliableMessageChannel &channel,
                                                     const ReplicationSchema &schema,
                                                     SnapshotStreamOptions options)
    : implementation_(std::make_unique<Implementation>(channel, schema, options)) {}
SnapshotReplicationStream::~SnapshotReplicationStream() = default;
SnapshotSubmitResult SnapshotReplicationStream::Submit(const Snapshot &snapshot) {
  using Result = SnapshotSubmitResult;
  auto &s = *implementation_;
  if (!s.Current())
    return Result::EpochMismatch;
  std::size_t charge = 0;
  if (snapshot.id <= s.last_submitted ||
      !Bounded(snapshot, s.options.maximum_fields, s.SnapshotBytes(), charge))
    return Result::InvalidSnapshot;
  if (s.tx.size() >= s.options.maximum_transmit_snapshots ||
      charge > s.options.maximum_retained_bytes - s.tx_bytes)
    return Result::Backpressure;
  auto full = EncodeDelta(s.schema, snapshot, nullptr);
  auto full_wire = EncodeDeltaPacket(s.schema, full, s.Limits());
  if (full_wire.empty())
    return Result::InvalidSnapshot;
  Snapshot canonical;
  if (DecodeDelta(s.schema, full, nullptr, canonical) != DeltaError::None)
    return Result::InvalidSnapshot;
  const auto found = Implementation::Find(s.tx, s.acknowledged);
  const Snapshot *baseline = found == s.tx.end() || s.force_full ? nullptr : &found->snapshot;
  auto wire =
      baseline ? EncodeDeltaPacket(s.schema, EncodeDelta(s.schema, canonical, baseline), s.Limits())
               : std::move(full_wire);
  // Sparse overhead can exceed a tightly lowered full-packet bound. The already validated full
  // representation remains a valid explicitly bounded fallback.
  if (wire.empty())
    wire = std::move(full_wire);
  if (wire.empty())
    return Result::InvalidSnapshot;
  s.tx.push_back({std::move(canonical), charge}); // reserved; vector/Snapshot moves do not allocate
  bool admitted = false;
  try {
    admitted = s.channel.Queue(wire);
  } catch (...) {
    s.tx.pop_back();
    throw;
  }
  if (!admitted) {
    s.tx.pop_back();
    return Result::Backpressure;
  }
  s.tx_bytes += charge;
  s.last_submitted = snapshot.id;
  s.force_full = false;
  return Result::Accepted;
}
SnapshotConsumeResult SnapshotReplicationStream::Consume(const ReliableMessage &message) {
  using Result = SnapshotConsumeResult;
  auto &s = *implementation_;
  if (!s.Current() || message.epoch != s.epoch)
    return Result::EpochMismatch;
  if (!message.id)
    return Result::Malformed;
  const auto bytes = std::span<const std::byte>(message.bytes);
  if (Magic(bytes, AckMagic) || Magic(bytes, RequestMagic)) {
    if (bytes.size() != 12)
      return Result::Malformed;
    const auto id = Identity(bytes);
    if (!id || id > s.last_submitted)
      return Result::Malformed;
    const auto found = Implementation::Find(s.tx, id);
    if (id <= s.acknowledged || found == s.tx.end())
      return Result::Ignored;
    if (Magic(bytes, RequestMagic)) {
      s.force_full = true;
      return Result::FullRequested;
    }
    s.acknowledged = id;
    for (auto i = s.tx.begin(); i != found; ++i)
      s.tx_bytes -= i->charge;
    s.tx.erase(s.tx.begin(), found);
    return Result::Acknowledged;
  }
  if (!Magic(bytes, DataMagic))
    return Result::Malformed;
  DeltaPacket packet;
  if (DecodeDeltaPacket(s.schema, bytes, packet, s.Limits()) != DeltaWireError::None)
    return Result::Malformed;
  if (packet.snapshot_id <= s.last_received)
    return Result::Ignored;
  if (s.ready)
    return Result::Backpressure;
  const auto baseline = Implementation::Find(s.rx, packet.baseline_id);
  const Snapshot *old = baseline == s.rx.end() ? nullptr : &baseline->snapshot;
  Snapshot decoded;
  const auto result = DecodeDelta(s.schema, packet, old, decoded);
  if (result == DeltaError::BaselineMissing) {
    const auto request = Control(true, packet.snapshot_id);
    if (!s.channel.Queue(request))
      return Result::Backpressure;
    return Result::BaselineMissing;
  }
  if (result != DeltaError::None)
    return Result::Malformed;
  std::size_t charge = 0;
  if (!Bounded(decoded, s.options.maximum_fields, s.SnapshotBytes(), charge))
    return Result::Malformed;
  // Stage both independent owners before an external ACK admission. The receiver may apply a
  // sparse packet with a bounded <=64KiB baseline plus <=64KiB changed input during staging.
  Snapshot ready = decoded;
  const auto ack = Control(false, packet.snapshot_id);
  if (!s.channel.Queue(ack))
    return Result::Backpressure;
  // All operations following external admission are reserved moves/erase/primitive changes.
  while (s.rx.size() >= s.options.maximum_receive_baselines ||
         charge > s.options.maximum_retained_bytes - s.rx_bytes) {
    s.rx_bytes -= s.rx.front().charge;
    s.rx.erase(s.rx.begin());
  }
  s.rx.push_back({std::move(decoded), charge});
  s.rx_bytes += charge;
  PublishOwnedValue(s.ready, std::move(ready));
  s.last_received = packet.snapshot_id;
  return Result::SnapshotReady;
}
std::optional<Snapshot> SnapshotReplicationStream::TakeReady() {
  auto &s = *implementation_;
  if (!s.Current())
    return {};
  auto result = std::move(s.ready);
  s.ready.reset();
  return result;
}
bool SnapshotReplicationStream::AbandonPending() noexcept {
  auto &s = *implementation_;
  if (!s.Current())
    return false;
  std::erase_if(s.tx, [&](const auto &r) {
    if (r.snapshot.id == s.acknowledged)
      return false;
    s.tx_bytes -= r.charge;
    return true;
  });
  s.force_full = true;
  return true;
}
bool SnapshotReplicationStream::Reset(std::uint64_t epoch) noexcept {
  auto &s = *implementation_;
  if (epoch <= s.epoch || epoch != s.channel.Epoch())
    return false;
  s.tx.clear();
  s.rx.clear();
  s.ready.reset();
  s.tx_bytes = s.rx_bytes = 0;
  s.last_submitted = s.acknowledged = s.last_received = 0;
  s.force_full = true;
  s.epoch = epoch;
  return true;
}
std::uint64_t SnapshotReplicationStream::Epoch() const noexcept { return implementation_->epoch; }
std::uint64_t SnapshotReplicationStream::AcknowledgedBaseline() const noexcept {
  return implementation_->acknowledged;
}
std::size_t SnapshotReplicationStream::PendingSnapshots() const noexcept {
  const auto &s = *implementation_;
  return s.tx.size() - (s.acknowledged ? 1U : 0U);
}
std::size_t SnapshotReplicationStream::TransmitBytes() const noexcept {
  return implementation_->tx_bytes;
}
std::size_t SnapshotReplicationStream::ReceiveBytes() const noexcept {
  return implementation_->rx_bytes;
}
bool SnapshotReplicationStream::NeedsFullSnapshot() const noexcept {
  return implementation_->force_full || !implementation_->acknowledged;
}
namespace {
EntityViewStreamOptions CheckedViewStreamOptions(EntityViewStreamOptions options) {
  auto &view = options.views;
  auto &snapshots = options.snapshots;
  if (view.maximum_bytes < 40 || view.maximum_bytes > 65536 || !view.maximum_entities ||
      view.maximum_entities > 64 || !view.maximum_fields || view.maximum_fields > 256 ||
      view.maximum_history_indices < view.maximum_entities || view.maximum_history_indices > 4096 ||
      snapshots.maximum_wire_bytes < 78 || snapshots.maximum_wire_bytes > 65536 ||
      snapshots.maximum_fields < 65 || snapshots.maximum_fields > 256)
    throw std::invalid_argument("invalid entity view stream bounds");
  view.maximum_bytes = snapshots.maximum_wire_bytes =
      std::min(view.maximum_bytes, snapshots.maximum_wire_bytes);
  if (view.maximum_bytes < 106)
    throw std::invalid_argument("entity view stream cannot fit empty EVS1");
  return options;
}
ReplicationSchema CheckedViewStreamSchema(const ReplicationSchema &schema,
                                          EntityViewLimits limits) {
  if (!schema.IsValid() || schema.Fields().size() > limits.maximum_fields)
    throw std::invalid_argument("invalid entity view stream schema");
  for (const auto &field : schema.Fields())
    if (field.name.size() > 64 || field.wire_type < WireType::Unsigned ||
        field.wire_type > WireType::Bytes || field.compatibility > FieldCompatibility::Required)
      throw std::invalid_argument("invalid entity view stream field");
  return schema;
}
} // namespace
struct EntityViewReplicationStream::Implementation final {
  // optional's move assignment guarantees no-throw value construction/assignment. libc++ does
  // not annotate the equivalent converting operator=(T&&), so inspect the move operation.
  static_assert(std::is_nothrow_move_assignable_v<EntityViewChanges>);
  static_assert(
      std::is_nothrow_assignable_v<std::optional<Snapshot> &, std::optional<Snapshot> &&>);
  static_assert(noexcept(PublishOwnedValue(std::declval<std::optional<EntityViewStreamEvent> &>(),
                                           std::declval<EntityViewStreamEvent &&>())));
  static_assert(std::is_nothrow_move_constructible_v<std::optional<EntityViewStreamEvent>>);
  EntityViewStreamOptions options;
  ReplicationSchema schema;
  ReliableMessageChannel &channel;
  SnapshotReplicationStream snapshots;
  EntityViewReceiver receiver;
  std::optional<Snapshot> pending;
  std::optional<EntityViewStreamEvent> event;
  std::uint64_t last_submitted{};
  Implementation(ReliableMessageChannel &c, const ReplicationSchema &s, EntityViewStreamOptions o)
      : options(CheckedViewStreamOptions(o)), schema(CheckedViewStreamSchema(s, options.views)),
        channel(c), snapshots(c, EntityViewSnapshotSchema(), options.snapshots),
        receiver(schema, c.Epoch(), options.views) {}
  bool Current() const noexcept { return channel.Epoch() == snapshots.Epoch(); }
};
EntityViewReplicationStream::EntityViewReplicationStream(ReliableMessageChannel &channel,
                                                         const ReplicationSchema &schema,
                                                         EntityViewStreamOptions options)
    : implementation_(std::make_unique<Implementation>(channel, schema, options)) {}
EntityViewReplicationStream::~EntityViewReplicationStream() = default;
EntityViewSubmitResult EntityViewReplicationStream::Submit(const EntityViewFrame &view) {
  auto &state = *implementation_;
  if (!state.Current() || view.epoch != state.snapshots.Epoch())
    return {SnapshotSubmitResult::EpochMismatch, EntityViewError::EpochMismatch};
  if (!view.id)
    return {SnapshotSubmitResult::InvalidSnapshot, EntityViewError::Malformed};
  if (view.id <= state.last_submitted)
    return {SnapshotSubmitResult::InvalidSnapshot, EntityViewError::StaleFrame};
  Snapshot converted;
  const auto error = EncodeEntityViewSnapshot(state.schema, view, converted, state.options.views);
  if (error != EntityViewError::None)
    return {SnapshotSubmitResult::InvalidSnapshot, error};
  const auto status = state.snapshots.Submit(converted);
  if (status == SnapshotSubmitResult::Accepted)
    state.last_submitted = view.id;
  return {status, status == SnapshotSubmitResult::InvalidSnapshot ? EntityViewError::Malformed
                  : status == SnapshotSubmitResult::EpochMismatch ? EntityViewError::EpochMismatch
                                                                  : EntityViewError::None};
}
SnapshotConsumeResult EntityViewReplicationStream::Consume(const ReliableMessage &message) {
  return implementation_->snapshots.Consume(message);
}
EntityViewPumpResult EntityViewReplicationStream::PumpViews() {
  auto &state = *implementation_;
  if (!state.Current())
    return EntityViewPumpResult::EpochMismatch;
  if (state.event)
    return EntityViewPumpResult::Backpressure;
  if (!state.pending)
    state.pending = state.snapshots.TakeReady();
  if (!state.pending)
    return EntityViewPumpResult::Empty;
  EntityViewStreamEvent event;
  event.epoch = state.snapshots.Epoch();
  event.snapshot_id = state.pending->id;
  event.error =
      DecodeEntityViewSnapshot(state.schema, *state.pending, event.view, state.options.views);
  if (event.error == EntityViewError::None) {
    const auto wire = EncodeEntityViewFrame(state.schema, event.view, state.options.views);
    if (wire.empty())
      event.error = EntityViewError::Malformed;
    else {
      event.stage = EntityViewEventStage::Admission;
      event.changes = state.receiver.Apply(wire);
      event.error = event.changes.error;
    }
  }
  if (event.stage == EntityViewEventStage::Conversion)
    event.changes.error = event.error;
  const bool accepted = event.error == EntityViewError::None;
  // No throwing operations after receiver publication: owning event moves and raw reset only.
  PublishOwnedValue(state.event, std::move(event));
  state.pending.reset();
  return accepted ? EntityViewPumpResult::Published : EntityViewPumpResult::Rejected;
}
std::optional<EntityViewStreamEvent> EntityViewReplicationStream::TakeEvent() noexcept {
  auto &state = *implementation_;
  auto event = std::move(state.event);
  state.event.reset();
  return event;
}
bool EntityViewReplicationStream::Reset(std::uint64_t epoch) noexcept {
  auto &state = *implementation_;
  if (epoch <= state.snapshots.Epoch() || epoch != state.channel.Epoch() ||
      epoch <= state.receiver.Current().epoch)
    return false;
  if (!state.snapshots.Reset(epoch))
    return false;
  // Same bound epoch is maintained by this owner; the already checked strict reset cannot refuse.
  (void)state.receiver.ResetEpoch(epoch);
  state.pending.reset();
  state.event.reset();
  state.last_submitted = 0;
  return true;
}
bool EntityViewReplicationStream::AbandonPending() noexcept {
  return implementation_->snapshots.AbandonPending();
}
const EntityViewFrame &EntityViewReplicationStream::Current() const noexcept {
  return implementation_->receiver.Current();
}
std::size_t EntityViewReplicationStream::HistoryIndices() const noexcept {
  return implementation_->receiver.HistoryIndices();
}
std::uint64_t EntityViewReplicationStream::Epoch() const noexcept {
  return implementation_->snapshots.Epoch();
}
std::uint64_t EntityViewReplicationStream::LastSubmitted() const noexcept {
  return implementation_->last_submitted;
}
std::uint64_t EntityViewReplicationStream::AcknowledgedBaseline() const noexcept {
  return implementation_->snapshots.AcknowledgedBaseline();
}
std::size_t EntityViewReplicationStream::PendingSnapshots() const noexcept {
  return implementation_->snapshots.PendingSnapshots();
}
std::size_t EntityViewReplicationStream::TransmitBytes() const noexcept {
  return implementation_->snapshots.TransmitBytes();
}
std::size_t EntityViewReplicationStream::ReceiveBytes() const noexcept {
  return implementation_->snapshots.ReceiveBytes();
}
bool EntityViewReplicationStream::NeedsFullSnapshot() const noexcept {
  return implementation_->snapshots.NeedsFullSnapshot();
}
bool EntityViewReplicationStream::HasPendingView() const noexcept {
  return implementation_->pending.has_value();
}
namespace {
PeerEntityViewStreamOptions CheckedPeerOptions(PeerEntityViewStreamOptions options,
                                               ConnectionID viewer) {
  if (!viewer)
    throw std::invalid_argument("invalid policy viewer");
  options.stream = CheckedViewStreamOptions(options.stream);
  const auto maximum_charge =
      options.stream.views.maximum_bytes + 16 + 16 * options.stream.views.maximum_entities;
  if (options.maximum_policy_bytes < 2 * maximum_charge || options.maximum_policy_bytes > 262144)
    throw std::invalid_argument("invalid policy metadata budget");
  return options;
}
std::vector<EntityViewFieldPolicy>
CheckedPeerPolicies(const ReplicationSchema &schema,
                    std::span<const EntityViewFieldPolicy> policies, ConnectionID viewer,
                    std::uint64_t epoch, EntityViewLimits limits) {
  PeerEntityView checked;
  if (BuildPeerEntityView(schema, {epoch, 1, {}}, {}, policies, viewer, 0, nullptr, checked, limits)
          .error != EntityViewPolicyError::None)
    throw std::invalid_argument("invalid complete peer field policies");
  return {policies.begin(), policies.end()};
}
// Input is the complete canonical known-field output of BuildPeerEntityView. No allocation,
// traversal outside existing64-entity/256-field/64KiB bounds or allocator/RSS accounting.
std::size_t PeerCharge(const PeerEntityView &candidate) noexcept {
  std::size_t charge = 16 + 40 + 16 * candidate.ownership.size();
  for (const auto &record : candidate.view.entities) {
    charge += 12 + 28;
    for (const auto &field : record.fields)
      charge += 7 + field.payload.size();
  }
  return charge;
}
} // namespace
struct PeerEntityViewReplicationStream::Implementation final {
  struct Retained final {
    PeerEntityView profile;
    std::size_t charge{};
  };
  static_assert(std::is_nothrow_move_constructible_v<Retained> &&
                std::is_nothrow_move_assignable_v<Retained>);
  PeerEntityViewStreamOptions options;
  ReplicationSchema schema;
  std::vector<EntityViewFieldPolicy> policies;
  const ConnectionID viewer;
  ReliableMessageChannel &channel;
  EntityViewReplicationStream stream;
  std::vector<Retained> retained;
  std::size_t bytes{};
  Implementation(ReliableMessageChannel &c, const ReplicationSchema &s,
                 std::span<const EntityViewFieldPolicy> p, ConnectionID v,
                 PeerEntityViewStreamOptions o)
      : options(CheckedPeerOptions(o, v)), schema(CheckedViewStreamSchema(s, options.stream.views)),
        policies(CheckedPeerPolicies(schema, p, v, c.Epoch(), options.stream.views)), viewer(v),
        channel(c), stream(c, schema, options.stream) {
    retained.reserve(options.stream.snapshots.maximum_transmit_snapshots);
  }
  const PeerEntityView *Confirmed() const noexcept {
    const auto ack = stream.AcknowledgedBaseline();
    const auto found = std::find_if(retained.begin(), retained.end(),
                                    [&](const auto &r) { return r.profile.view.id == ack; });
    return found == retained.end() ? nullptr : &found->profile;
  }
  void Prune(bool abandon) noexcept {
    const auto ack = stream.AcknowledgedBaseline();
    std::erase_if(retained, [&](const auto &record) {
      if (abandon ? record.profile.view.id != ack : record.profile.view.id < ack) {
        bytes -= record.charge;
        return true;
      }
      return false;
    });
  }
};
PeerEntityViewReplicationStream::PeerEntityViewReplicationStream(
    ReliableMessageChannel &channel, const ReplicationSchema &schema,
    std::span<const EntityViewFieldPolicy> policies, ConnectionID viewer,
    PeerEntityViewStreamOptions options)
    : implementation_(
          std::make_unique<Implementation>(channel, schema, policies, viewer, options)) {}
PeerEntityViewReplicationStream::~PeerEntityViewReplicationStream() = default;
PeerEntityViewSubmitResult
PeerEntityViewReplicationStream::Submit(const EntityViewFrame &source,
                                        std::span<const EntityViewOwnership> ownership) {
  auto &state = *implementation_;
  if (state.channel.Epoch() != state.stream.Epoch() || source.epoch != state.stream.Epoch())
    return {SnapshotSubmitResult::EpochMismatch, {}, EntityViewError::EpochMismatch};
  if (!source.id || source.id <= state.stream.LastSubmitted())
    return {SnapshotSubmitResult::InvalidSnapshot,
            {},
            source.id ? EntityViewError::StaleFrame : EntityViewError::Malformed};
  if (state.retained.size() >= state.options.stream.snapshots.maximum_transmit_snapshots)
    return {SnapshotSubmitResult::Backpressure};
  const auto ack = state.stream.AcknowledgedBaseline();
  const auto *confirmed = state.Confirmed();
  if (ack && !confirmed)
    return {SnapshotSubmitResult::InvalidSnapshot, {EntityViewPolicyError::InvalidBaseline}};
  PeerEntityView candidate;
  const auto policy =
      BuildPeerEntityView(state.schema, source, ownership, state.policies, state.viewer, ack,
                          confirmed, candidate, state.options.stream.views);
  if (policy.error != EntityViewPolicyError::None)
    return {SnapshotSubmitResult::InvalidSnapshot, policy};
  const auto charge = PeerCharge(candidate);
  if (charge > state.options.maximum_policy_bytes - state.bytes)
    return {SnapshotSubmitResult::Backpressure};
  const auto submitted = state.stream.Submit(candidate.view);
  if (submitted.status == SnapshotSubmitResult::Accepted) {
    // Reserved slot and proven nonthrowing record move: backend admission cannot be followed
    // by an allocation exception or partial policy-cache publication.
    state.retained.push_back({std::move(candidate), charge});
    state.bytes += charge;
  }
  return {submitted.status, {}, submitted.error};
}
SnapshotConsumeResult PeerEntityViewReplicationStream::Consume(const ReliableMessage &message) {
  auto &state = *implementation_;
  const auto result = state.stream.Consume(message);
  if (result == SnapshotConsumeResult::Acknowledged)
    state.Prune(false);
  return result;
}
EntityViewPumpResult PeerEntityViewReplicationStream::PumpViews() {
  return implementation_->stream.PumpViews();
}
std::optional<EntityViewStreamEvent> PeerEntityViewReplicationStream::TakeEvent() noexcept {
  return implementation_->stream.TakeEvent();
}
bool PeerEntityViewReplicationStream::Reset(std::uint64_t epoch) noexcept {
  auto &state = *implementation_;
  if (!state.stream.Reset(epoch))
    return false;
  state.retained.clear();
  state.bytes = 0;
  return true;
}
bool PeerEntityViewReplicationStream::AbandonPending() noexcept {
  auto &state = *implementation_;
  if (!state.stream.AbandonPending())
    return false;
  state.Prune(true);
  return true;
}
const PeerEntityView *PeerEntityViewReplicationStream::AcknowledgedView() const noexcept {
  return implementation_->Confirmed();
}
ConnectionID PeerEntityViewReplicationStream::Viewer() const noexcept {
  return implementation_->viewer;
}
std::size_t PeerEntityViewReplicationStream::PolicySnapshots() const noexcept {
  return implementation_->retained.size();
}
std::size_t PeerEntityViewReplicationStream::PolicyBytes() const noexcept {
  return implementation_->bytes;
}
const EntityViewFrame &PeerEntityViewReplicationStream::Current() const noexcept {
  return implementation_->stream.Current();
}
std::size_t PeerEntityViewReplicationStream::HistoryIndices() const noexcept {
  return implementation_->stream.HistoryIndices();
}
std::uint64_t PeerEntityViewReplicationStream::Epoch() const noexcept {
  return implementation_->stream.Epoch();
}
std::uint64_t PeerEntityViewReplicationStream::LastSubmitted() const noexcept {
  return implementation_->stream.LastSubmitted();
}
std::uint64_t PeerEntityViewReplicationStream::AcknowledgedBaseline() const noexcept {
  return implementation_->stream.AcknowledgedBaseline();
}
std::size_t PeerEntityViewReplicationStream::PendingSnapshots() const noexcept {
  return implementation_->stream.PendingSnapshots();
}
std::size_t PeerEntityViewReplicationStream::TransmitBytes() const noexcept {
  return implementation_->stream.TransmitBytes();
}
std::size_t PeerEntityViewReplicationStream::ReceiveBytes() const noexcept {
  return implementation_->stream.ReceiveBytes();
}
bool PeerEntityViewReplicationStream::NeedsFullSnapshot() const noexcept {
  return implementation_->stream.NeedsFullSnapshot();
}
bool PeerEntityViewReplicationStream::HasPendingView() const noexcept {
  return implementation_->stream.HasPendingView();
}
namespace {
FanoutBeginResult FanoutShape(const EntityViewFanoutOffer &offer, std::size_t &charge) {
  using Result = FanoutBeginResult;
  if (!offer.peer || !offer.source || !offer.source->epoch || !offer.source->id)
    return Result::InvalidOffer;
  const auto &view = *offer.source;
  if (view.entities.size() > 64 || offer.ownership.size() > 64)
    return Result::Capacity;
  if (view.entities.size() != offer.ownership.size())
    return Result::InvalidOffer;
  std::array<const EntityViewRecord *, 64> records{};
  std::array<const EntityViewOwnership *, 64> owners{};
  std::size_t bytes = 40;
  for (std::size_t i = 0; i < view.entities.size(); ++i) {
    const auto &record = view.entities[i];
    if (!record.entity.IsValid() || !offer.ownership[i].entity.IsValid())
      return Result::InvalidOffer;
    records[i] = &record;
    owners[i] = &offer.ownership[i];
    if (record.fields.size() > 256 || record.unknown_fields.size() > 256 - record.fields.size())
      return Result::Capacity;
    if (bytes > 65536 - 40)
      return Result::Capacity;
    bytes += 12 + 28;
    std::array<std::uint16_t, 256> fields{};
    std::size_t count = 0;
    for (const auto *values : {&record.fields, &record.unknown_fields})
      for (const auto &field : *values) {
        if (!field.id || field.wire_type < WireType::Unsigned || field.wire_type > WireType::Bytes)
          return Result::InvalidOffer;
        fields[count++] = field.id;
        if (bytes > 65536 - 7 || field.payload.size() > 65536 - bytes - 7)
          return Result::Capacity;
        bytes += 7 + field.payload.size();
      }
    std::sort(fields.begin(), fields.begin() + count);
    if (std::adjacent_find(fields.begin(), fields.begin() + count) != fields.begin() + count)
      return Result::InvalidOffer;
  }
  const auto count = view.entities.size();
  std::sort(records.begin(), records.begin() + count,
            [](auto a, auto b) { return a->entity.index < b->entity.index; });
  std::sort(owners.begin(), owners.begin() + count,
            [](auto a, auto b) { return a->entity.index < b->entity.index; });
  for (std::size_t i = 0; i < count; ++i)
    if (records[i]->entity != owners[i]->entity ||
        (i && records[i - 1]->entity.index == records[i]->entity.index))
      return Result::InvalidOffer;
  charge = bytes + 16 + 16 * count;
  return Result::Accepted;
}
} // namespace
struct EntityViewFanout::Implementation final {
  struct Pending final {
    PeerEntityViewReplicationStream *peer{};
    std::uint64_t viewer{};
    EntityViewFrame source;
    std::vector<EntityViewOwnership> ownership;
    std::size_t charge{};
    std::uint32_t attempts{};
    bool done{};
  };
  static_assert(std::is_nothrow_move_assignable_v<std::vector<Pending>>);
  static_assert(std::is_nothrow_copy_assignable_v<EntityViewFanoutEvent>);
  static_assert(std::is_nothrow_move_constructible_v<std::optional<EntityViewFanoutEvent>>);
  static_assert(std::is_nothrow_destructible_v<Pending>);
  static_assert(noexcept(PublishOwnedValue(std::declval<std::optional<EntityViewFanoutEvent> &>(),
                                           std::declval<EntityViewFanoutEvent &&>())));
  EntityViewFanoutOptions options;
  std::vector<Pending> pending;
  std::optional<EntityViewFanoutEvent> event;
  std::uint64_t cycle{};
  std::size_t remaining{}, bytes{}, cursor{};
  explicit Implementation(EntityViewFanoutOptions o) : options(o) {
    if (!o.maximum_offers || o.maximum_offers > 64 || o.maximum_source_bytes < 56 ||
        o.maximum_source_bytes > 4260864 || !o.maximum_attempts || o.maximum_attempts > 65535)
      throw std::invalid_argument("invalid entity view fanout bounds");
  }
};
EntityViewFanout::EntityViewFanout(EntityViewFanoutOptions options)
    : implementation_(std::make_unique<Implementation>(options)) {}
EntityViewFanout::~EntityViewFanout() = default;
FanoutBeginResult EntityViewFanout::Begin(std::uint64_t cycle,
                                          std::span<const EntityViewFanoutOffer> offers) {
  auto &s = *implementation_;
  if (s.remaining || s.event)
    return FanoutBeginResult::Busy;
  if (!cycle || cycle <= s.cycle)
    return FanoutBeginResult::InvalidCycle;
  if (offers.empty())
    return FanoutBeginResult::InvalidOffer;
  if (offers.size() > s.options.maximum_offers)
    return FanoutBeginResult::Capacity;
  std::array<std::size_t, 64> charges{};
  std::size_t bytes = 0;
  for (std::size_t i = 0; i < offers.size(); ++i) {
    const auto result = FanoutShape(offers[i], charges[i]);
    if (result != FanoutBeginResult::Accepted)
      return result;
    for (std::size_t prior = 0; prior < i; ++prior)
      if (offers[prior].peer == offers[i].peer ||
          offers[prior].peer->Viewer() == offers[i].peer->Viewer())
        return FanoutBeginResult::InvalidOffer;
    if (charges[i] > s.options.maximum_source_bytes - bytes)
      return FanoutBeginResult::Capacity;
    bytes += charges[i];
  }
  std::vector<Implementation::Pending> pending;
  pending.reserve(offers.size());
  for (std::size_t i = 0; i < offers.size(); ++i)
    pending.push_back({offers[i].peer,
                       offers[i].peer->Viewer(),
                       *offers[i].source,
                       {offers[i].ownership.begin(), offers[i].ownership.end()},
                       charges[i]});
  // All source copying completed; publish only nonthrowing vector/primitive moves.
  s.pending = std::move(pending);
  s.cycle = cycle;
  s.remaining = offers.size();
  s.bytes = bytes;
  s.cursor = 0;
  return FanoutBeginResult::Accepted;
}
FanoutPumpResult EntityViewFanout::Pump() {
  auto &s = *implementation_;
  if (s.event)
    return FanoutPumpResult::Backpressure;
  if (!s.remaining)
    return FanoutPumpResult::Empty;
  std::size_t at = s.cursor;
  while (s.pending[at].done)
    at = (at + 1) % s.pending.size();
  auto &pending = s.pending[at];
  EntityViewFanoutEvent event{s.cycle,           pending.viewer,        pending.source.epoch,
                              pending.source.id, pending.peer->Epoch(), pending.attempts + 1};
  event.result = pending.peer->Submit(pending.source, pending.ownership);
  event.retry = event.result.status == SnapshotSubmitResult::Backpressure &&
                event.attempt < s.options.maximum_attempts;
  // Peer admission has returned. Everything below is scalar, destruction or statically proven
  // nonthrowing event publication; no later allocation can strand an admitted target.
  pending.attempts = event.attempt;
  s.cursor = (at + 1) % s.pending.size();
  if (!event.retry) {
    pending.done = true;
    pending.source.entities.clear();
    pending.ownership.clear();
    s.bytes -= pending.charge;
    --s.remaining;
  }
  PublishOwnedValue(s.event, std::move(event));
  if (!s.remaining) {
    s.pending.clear();
    s.cursor = 0;
  }
  return FanoutPumpResult::Published;
}
std::optional<EntityViewFanoutEvent> EntityViewFanout::TakeEvent() noexcept {
  auto &s = *implementation_;
  auto event = std::move(s.event);
  s.event.reset();
  return event;
}
bool EntityViewFanout::Cancel() noexcept {
  auto &s = *implementation_;
  if (!s.remaining)
    return false;
  s.pending.clear();
  s.remaining = s.bytes = s.cursor = 0;
  return true;
}
std::uint64_t EntityViewFanout::LastCycle() const noexcept { return implementation_->cycle; }
std::size_t EntityViewFanout::Remaining() const noexcept { return implementation_->remaining; }
std::size_t EntityViewFanout::SourceBytes() const noexcept { return implementation_->bytes; }
bool EntityViewFanout::HasEvent() const noexcept { return implementation_->event.has_value(); }
} // namespace nexora::network

namespace nexora::network {
namespace {
constexpr std::array EventMagic{std::byte{'N'}, std::byte{'R'}, std::byte{'E'}, std::byte{'1'}};
constexpr std::array EventCommitMagic{std::byte{'N'}, std::byte{'R'}, std::byte{'C'},
                                      std::byte{'1'}};
void EventPut(std::span<std::byte> bytes, std::size_t offset, std::uint64_t value,
              unsigned count) noexcept {
  for (unsigned n = 0; n < count; ++n)
    bytes[offset + n] = static_cast<std::byte>((value >> (8 * n)) & 255U);
}
std::uint64_t EventGet(std::span<const std::byte> bytes, std::size_t offset,
                       unsigned count) noexcept {
  std::uint64_t value = 0;
  for (unsigned n = 0; n < count; ++n)
    value |= std::to_integer<std::uint64_t>(bytes[offset + n]) << (8 * n);
  return value;
}
ReliableEntityEventOptions CheckedEventOptions(ReliableEntityEventOptions o,
                                               const ReliableMessageChannel &channel) {
  if (o.maximum_wire_bytes < 60 || o.maximum_wire_bytes > 65536 ||
      o.maximum_wire_bytes > channel.MaximumMessageBytes() || !o.maximum_fields ||
      o.maximum_fields > 256 || !o.maximum_pending_events || o.maximum_pending_events > 8 ||
      o.maximum_pending_bytes < o.maximum_wire_bytes || o.maximum_pending_bytes > 524288)
    throw std::invalid_argument("invalid reliable entity event bounds");
  return o;
}
ReplicationSchema CheckedEventSchema(const ReplicationSchema &schema, std::size_t fields) {
  if (!schema.IsValid() || schema.Fields().size() > fields)
    throw std::invalid_argument("invalid reliable entity event schema");
  for (const auto &field : schema.Fields())
    if (field.name.size() > 64 || field.wire_type < WireType::Unsigned ||
        field.wire_type > WireType::Bytes || field.compatibility > FieldCompatibility::Required)
      throw std::invalid_argument("invalid reliable entity event field");
  return schema;
}
bool ValidEventFields(const ReplicationSchema &schema, const Snapshot &snapshot) {
  std::array<std::uint16_t, 256> ids{};
  std::size_t count = 0;
  for (const auto *values : {&snapshot.fields, &snapshot.unknown_fields})
    for (const auto &field : *values) {
      if (!field.id || field.wire_type < WireType::Unsigned || field.wire_type > WireType::Bytes)
        return false;
      if (const auto *known = schema.Find(field.id); known && known->wire_type != field.wire_type)
        return false;
      ids[count++] = field.id;
    }
  std::sort(ids.begin(), ids.begin() + count);
  if (std::adjacent_find(ids.begin(), ids.begin() + count) != ids.begin() + count)
    return false;
  for (const auto &field : schema.Fields())
    if (field.compatibility == FieldCompatibility::Required &&
        !std::binary_search(ids.begin(), ids.begin() + count, field.id))
      return false;
  return true;
}
} // namespace
struct ReliableEntityEventStream::Implementation final {
  struct Pending final {
    std::uint64_t id;
    std::size_t bytes;
  };
  static_assert(std::is_nothrow_move_constructible_v<ReliableEntityEvent>);
  static_assert(noexcept(PublishOwnedValue(std::declval<std::optional<ReliableEntityEvent> &>(),
                                           std::declval<ReliableEntityEvent &&>())));
  static_assert(std::is_nothrow_move_assignable_v<Pending> &&
                std::is_nothrow_destructible_v<Pending>);
  ReliableMessageChannel &channel;
  ReliableEntityEventOptions options;
  ReplicationSchema schema;
  std::vector<Pending> pending;
  std::optional<ReliableEntityEvent> event;
  std::uint64_t epoch, submitted{}, received{}, committed{}, acknowledged{}, commit_id{};
  std::size_t tx_bytes{}, rx_bytes{};
  Implementation(ReliableMessageChannel &c, const ReplicationSchema &s,
                 ReliableEntityEventOptions o)
      : channel(c), options(CheckedEventOptions(o, c)),
        schema(CheckedEventSchema(s, options.maximum_fields)), epoch(c.Epoch()) {
    pending.reserve(options.maximum_pending_events);
  }
};
ReliableEntityEventStream::ReliableEntityEventStream(ReliableMessageChannel &channel,
                                                     const ReplicationSchema &schema,
                                                     ReliableEntityEventOptions options)
    : implementation_(std::make_unique<Implementation>(channel, schema, options)) {}
ReliableEntityEventStream::~ReliableEntityEventStream() = default;
EntityEventSubmitResult ReliableEntityEventStream::Submit(const ReliableEntityEvent &event) {
  using Result = EntityEventSubmitResult;
  auto &s = *implementation_;
  if (event.epoch != s.epoch || s.channel.Epoch() != s.epoch)
    return Result::EpochMismatch;
  std::size_t payload_bytes = 0;
  if (!event.id || event.id <= s.submitted || event.payload.id != event.id ||
      !event.target.IsValid() ||
      !Bounded(event.payload, s.options.maximum_fields, s.options.maximum_wire_bytes - 32,
               payload_bytes) ||
      !ValidEventFields(s.schema, event.payload))
    return Result::InvalidEvent;
  if (s.pending.size() >= s.options.maximum_pending_events ||
      payload_bytes + 32 > s.options.maximum_pending_bytes - s.tx_bytes)
    return Result::Backpressure;
  const auto payload = EncodeSnapshot(s.schema, event.payload);
  if (payload.empty() || payload.size() != payload_bytes)
    return Result::InvalidEvent;
  std::vector<std::byte> wire(32 + payload.size());
  std::copy(EventMagic.begin(), EventMagic.end(), wire.begin());
  EventPut(wire, 4, s.epoch, 8);
  EventPut(wire, 12, event.id, 8);
  EventPut(wire, 20, event.target.index, 4);
  EventPut(wire, 24, event.target.generation, 4);
  EventPut(wire, 28, payload.size(), 4);
  std::copy(payload.begin(), payload.end(), wire.begin() + 32);
  if (!s.channel.Queue(wire))
    return Result::Backpressure;
  // Reserved scalar metadata only; no throwing operation follows channel publication.
  s.pending.push_back({event.id, wire.size()});
  s.tx_bytes += wire.size();
  s.submitted = event.id;
  return Result::Accepted;
}
EntityEventConsumeResult ReliableEntityEventStream::Consume(const ReliableMessage &message) {
  using Result = EntityEventConsumeResult;
  auto &s = *implementation_;
  if (message.epoch != s.epoch || s.channel.Epoch() != s.epoch)
    return Result::EpochMismatch;
  const std::span<const std::byte> bytes(message.bytes);
  if (Magic(bytes, EventCommitMagic)) {
    if (bytes.size() != 20 || !EventGet(bytes, 12, 8))
      return Result::Malformed;
    if (EventGet(bytes, 4, 8) != s.epoch)
      return Result::EpochMismatch;
    const auto id = EventGet(bytes, 12, 8);
    const auto found =
        std::find_if(s.pending.begin(), s.pending.end(), [&](const auto &p) { return p.id == id; });
    if (found == s.pending.end())
      return Result::IgnoredAcknowledgement;
    s.tx_bytes -= found->bytes;
    s.pending.erase(found);
    s.acknowledged = std::max(s.acknowledged, id);
    return Result::Acknowledged;
  }
  if (!Magic(bytes, EventMagic) || bytes.size() < 60 ||
      bytes.size() > s.options.maximum_wire_bytes || EventGet(bytes, 28, 4) != bytes.size() - 32 ||
      !EventGet(bytes, 12, 8))
    return Result::Malformed;
  if (EventGet(bytes, 4, 8) != s.epoch)
    return Result::EpochMismatch;
  const auto id = EventGet(bytes, 12, 8);
  const NetworkEntityID target{static_cast<std::uint32_t>(EventGet(bytes, 20, 4)),
                               static_cast<std::uint32_t>(EventGet(bytes, 24, 4))};
  if (!target.IsValid())
    return Result::Malformed;
  if (id <= s.received)
    return Result::StaleEvent;
  if (s.commit_id)
    return Result::Backpressure;
  // Preflight PRSN field/payload shape before the standalone decoder can allocate.
  const auto payload = bytes.subspan(32);
  if (payload.size() < 28 || EventGet(payload, 26, 2) > s.options.maximum_fields ||
      EventGet(payload, 4, 4) != s.schema.ID() || EventGet(payload, 8, 2) != s.schema.Version() ||
      EventGet(payload, 10, 8) != s.schema.Hash())
    return Result::PayloadRejected;
  std::size_t cursor = 28, count = 0;
  while (cursor < payload.size()) {
    if (payload.size() - cursor < 7 || ++count > s.options.maximum_fields)
      return Result::PayloadRejected;
    const auto length = EventGet(payload, cursor + 3, 4);
    cursor += 7;
    if (length > payload.size() - cursor)
      return Result::PayloadRejected;
    cursor += static_cast<std::size_t>(length);
  }
  Snapshot decoded;
  if (DecodeSnapshot(s.schema, payload, decoded) != SnapshotError::None || decoded.id != id)
    return Result::PayloadRejected;
  ReliableEntityEvent event{s.epoch, id, target, std::move(decoded)};
  PublishOwnedValue(s.event, std::move(event));
  s.received = s.commit_id = id;
  s.rx_bytes = bytes.size();
  return Result::EventReady;
}
std::optional<ReliableEntityEvent> ReliableEntityEventStream::TakeEvent() noexcept {
  auto &s = *implementation_;
  auto result = std::move(s.event);
  s.event.reset();
  return result;
}
EntityEventCommitResult ReliableEntityEventStream::Commit(std::uint64_t epoch, std::uint64_t id) {
  using Result = EntityEventCommitResult;
  auto &s = *implementation_;
  if (epoch != s.epoch || s.channel.Epoch() != s.epoch)
    return Result::EpochMismatch;
  if (!id || id != s.commit_id || s.event)
    return Result::InvalidState;
  std::array<std::byte, 20> wire{};
  std::copy(EventCommitMagic.begin(), EventCommitMagic.end(), wire.begin());
  EventPut(wire, 4, s.epoch, 8);
  EventPut(wire, 12, id, 8);
  if (!s.channel.Queue(wire))
    return Result::Backpressure;
  s.committed = id;
  s.commit_id = 0;
  s.rx_bytes = 0;
  return Result::Accepted;
}
bool ReliableEntityEventStream::Reset(std::uint64_t epoch) noexcept {
  auto &s = *implementation_;
  if (epoch <= s.epoch || !s.channel.Reset(epoch))
    return false;
  s.pending.clear();
  s.event.reset();
  s.epoch = epoch;
  s.submitted = s.received = s.committed = s.acknowledged = s.commit_id = 0;
  s.tx_bytes = s.rx_bytes = 0;
  return true;
}
std::uint64_t ReliableEntityEventStream::Epoch() const noexcept { return implementation_->epoch; }
std::uint64_t ReliableEntityEventStream::LastSubmitted() const noexcept {
  return implementation_->submitted;
}
std::uint64_t ReliableEntityEventStream::LastReceived() const noexcept {
  return implementation_->received;
}
std::uint64_t ReliableEntityEventStream::LastCommitted() const noexcept {
  return implementation_->committed;
}
std::uint64_t ReliableEntityEventStream::LastAcknowledged() const noexcept {
  return implementation_->acknowledged;
}
std::uint64_t ReliableEntityEventStream::PendingCommit() const noexcept {
  return implementation_->commit_id;
}
std::size_t ReliableEntityEventStream::PendingEvents() const noexcept {
  return implementation_->pending.size();
}
std::size_t ReliableEntityEventStream::TransmitBytes() const noexcept {
  return implementation_->tx_bytes;
}
std::size_t ReliableEntityEventStream::ReceiveBytes() const noexcept {
  return implementation_->rx_bytes;
}
bool ReliableEntityEventStream::HasEvent() const noexcept {
  return implementation_->event.has_value();
}
} // namespace nexora::network

namespace nexora::network {
const ReplicationSchema &RpcEnvelopeSchema() {
  static const ReplicationSchema schema{
      0x31435052,
      1,
      {{1, WireType::Unsigned, FieldCompatibility::Required, {}, "method"},
       {2, WireType::Unsigned, FieldCompatibility::Required, {}, "registry"},
       {3, WireType::Bytes, FieldCompatibility::Required, {}, "arguments"}}};
  return schema;
}
namespace {
RpcOptions CheckedRpcOptions(const ReliableMessageChannel &channel, RpcRole role, RpcOptions o) {
  if ((role != RpcRole::Client && role != RpcRole::Server) || o.maximum_wire_bytes < 125 ||
      o.maximum_wire_bytes > 65536 || o.maximum_wire_bytes > channel.MaximumMessageBytes() ||
      o.maximum_argument_bytes < 28 || o.maximum_argument_bytes > o.maximum_wire_bytes - 97 ||
      !o.maximum_argument_fields || o.maximum_argument_fields > 256 || !o.maximum_pending_calls ||
      o.maximum_pending_calls > 8 || o.maximum_pending_bytes < o.maximum_wire_bytes ||
      o.maximum_pending_bytes > 524288)
    throw std::invalid_argument("invalid RPC role/options/channel capacity");
  return o;
}
std::vector<RpcMethod> CheckedRpcMethods(std::span<const RpcMethod> methods, std::size_t fields) {
  if (methods.empty() || methods.size() > 64)
    throw std::invalid_argument("invalid RPC method count");
  std::array<const RpcMethod *, 64> sorted{};
  std::size_t total = 0;
  for (std::size_t n = 0; n < methods.size(); ++n) {
    const auto &method = methods[n];
    if (!method.id || !method.argument_contract ||
        method.direction < RpcDirection::ClientToServer || method.direction > RpcDirection::Both ||
        !method.arguments.IsValid() || method.arguments.Fields().size() > fields ||
        method.arguments.Fields().size() > 1024 - total)
      throw std::invalid_argument("invalid RPC method/schema/registry capacity");
    total += method.arguments.Fields().size();
    for (const auto &field : method.arguments.Fields())
      if (field.name.size() > 64 || field.wire_type < WireType::Unsigned ||
          field.wire_type > WireType::Bytes || field.compatibility > FieldCompatibility::Required)
        throw std::invalid_argument("invalid RPC argument field");
    sorted[n] = &method;
  }
  std::sort(sorted.begin(), sorted.begin() + methods.size(),
            [](const auto *a, const auto *b) { return a->id < b->id; });
  for (std::size_t n = 1; n < methods.size(); ++n)
    if (sorted[n - 1]->id == sorted[n]->id)
      throw std::invalid_argument("duplicate RPC method");
  std::vector<RpcMethod> owned;
  owned.reserve(methods.size());
  for (std::size_t n = 0; n < methods.size(); ++n)
    owned.push_back(*sorted[n]);
  return owned;
}
std::uint64_t RpcRegistryHash(std::span<const RpcMethod> methods, const RpcOptions &o) noexcept {
  std::uint64_t hash = 14695981039346656037ULL;
  auto append = [&](std::uint64_t value, unsigned bytes) {
    for (unsigned n = 0; n < bytes; ++n) {
      hash ^= (value >> (8 * n)) & 255U;
      hash *= 1099511628211ULL;
    }
  };
  append(0x31435052, 4);
  append(1, 2);
  append(o.maximum_argument_bytes, 4);
  append(o.maximum_argument_fields, 2);
  append(methods.size(), 2);
  for (const auto &method : methods) {
    append(method.id, 2);
    append(static_cast<unsigned>(method.direction), 1);
    append(method.requires_ownership ? 1U : 0U, 1);
    append(method.argument_contract, 8);
    append(method.arguments.ID(), 4);
    append(method.arguments.Version(), 2);
    append(method.arguments.Hash(), 8);
  }
  return hash;
}
bool RpcAllowed(RpcDirection direction, RpcRole sender) noexcept {
  return direction == RpcDirection::Both ||
         (sender == RpcRole::Client && direction == RpcDirection::ClientToServer) ||
         (sender == RpcRole::Server && direction == RpcDirection::ServerToClient);
}
RpcConsumeResult RpcResult(EntityEventConsumeResult r) noexcept {
  switch (r) {
  case EntityEventConsumeResult::EventReady:
    return RpcConsumeResult::CallReady;
  case EntityEventConsumeResult::Acknowledged:
    return RpcConsumeResult::Acknowledged;
  case EntityEventConsumeResult::IgnoredAcknowledgement:
    return RpcConsumeResult::IgnoredAcknowledgement;
  case EntityEventConsumeResult::StaleEvent:
    return RpcConsumeResult::StaleCall;
  case EntityEventConsumeResult::Backpressure:
    return RpcConsumeResult::Backpressure;
  case EntityEventConsumeResult::Malformed:
    return RpcConsumeResult::Malformed;
  case EntityEventConsumeResult::PayloadRejected:
    return RpcConsumeResult::ArgumentsRejected;
  case EntityEventConsumeResult::EpochMismatch:
    return RpcConsumeResult::EpochMismatch;
  }
  return RpcConsumeResult::Malformed;
}
SnapshotField RpcUnsigned(std::uint16_t id, std::uint64_t value) {
  SnapshotField field{id, WireType::Unsigned, std::vector<std::byte>(8)};
  EventPut(field.payload, 0, value, 8);
  return field;
}
struct RpcEnvelope final {
  std::uint16_t method{};
  std::uint64_t registry{};
  std::span<const std::byte> arguments;
};
bool RpcEnvelopeBytes(std::span<const std::byte> bytes, std::uint64_t id,
                      const ReplicationSchema &schema, RpcEnvelope &out) noexcept {
  if (bytes.size() < 93 || EventGet(bytes, 0, 4) != 0x4e535250 ||
      EventGet(bytes, 4, 4) != schema.ID() || EventGet(bytes, 8, 2) != schema.Version() ||
      EventGet(bytes, 10, 8) != schema.Hash() || EventGet(bytes, 18, 8) != id ||
      EventGet(bytes, 26, 2) != 3)
    return false;
  // Canonical fixed TLVs1/2 each have an8-byte unsigned payload; TLV3 contains nested PRSN.
  for (std::size_t n = 0; n < 2; ++n) {
    const auto at = 28 + 15 * n;
    if (EventGet(bytes, at, 2) != n + 1 || EventGet(bytes, at + 2, 1) != 1 ||
        EventGet(bytes, at + 3, 4) != 8)
      return false;
  }
  const auto method = EventGet(bytes, 35, 8);
  if (!method || method > 65535 || EventGet(bytes, 58, 2) != 3 || EventGet(bytes, 60, 1) != 3 ||
      EventGet(bytes, 61, 4) != bytes.size() - 65)
    return false;
  out = {static_cast<std::uint16_t>(method), EventGet(bytes, 50, 8), bytes.subspan(65)};
  return true;
}
bool RpcArgumentBytes(const ReplicationSchema &schema, std::span<const std::byte> bytes,
                      std::uint64_t id, const RpcOptions &o) noexcept {
  if (bytes.size() < 28 || bytes.size() > o.maximum_argument_bytes ||
      EventGet(bytes, 0, 4) != 0x4e535250 || EventGet(bytes, 4, 4) != schema.ID() ||
      EventGet(bytes, 8, 2) != schema.Version() || EventGet(bytes, 10, 8) != schema.Hash() ||
      EventGet(bytes, 18, 8) != id || EventGet(bytes, 26, 2) > o.maximum_argument_fields)
    return false;
  const auto declared = EventGet(bytes, 26, 2);
  std::array<std::uint16_t, 256> ids{};
  std::size_t count = 0, at = 28;
  std::uint16_t previous = 0;
  while (at < bytes.size()) {
    if (bytes.size() - at < 7 || count >= declared)
      return false;
    const auto field_id = EventGet(bytes, at, 2), type = EventGet(bytes, at + 2, 1),
               length = EventGet(bytes, at + 3, 4);
    if (!field_id || field_id <= previous || type < 1 || type > 3)
      return false;
    const auto *field = schema.Find(static_cast<std::uint16_t>(field_id));
    if (field && static_cast<unsigned>(field->wire_type) != type)
      return false;
    previous = static_cast<std::uint16_t>(field_id);
    ids[count++] = previous;
    at += 7;
    if (length > bytes.size() - at)
      return false;
    at += static_cast<std::size_t>(length);
  }
  if (count != declared)
    return false;
  for (const auto &field : schema.Fields())
    if (field.compatibility == FieldCompatibility::Required &&
        !std::binary_search(ids.begin(), ids.begin() + count, field.id))
      return false;
  return true;
}
} // namespace
namespace {
std::vector<RpcAdmissionRule> CheckedRpcAdmissionRules(std::span<const RpcMethod> methods,
                                                       std::span<const RpcAdmissionRule> rules) {
  if (rules.size() > 65)
    throw std::invalid_argument("unbounded RPC admission rules");
  if (rules.empty())
    return {};
  for (std::size_t n = 0; n < rules.size(); ++n) {
    const auto &rule = rules[n];
    if (!rule.calls.per_second || rule.calls.per_second > 65535 || !rule.calls.burst ||
        rule.calls.burst > 65535 || !rule.bytes.per_second || rule.bytes.per_second > 4194304 ||
        rule.bytes.burst < 125 || rule.bytes.burst > 4194304)
      throw std::invalid_argument("invalid RPC admission rate");
    if (rule.method && std::none_of(methods.begin(), methods.end(),
                                    [&](const auto &method) { return method.id == rule.method; }))
      throw std::invalid_argument("unregistered RPC admission method");
    for (std::size_t prior = 0; prior < n; ++prior)
      if (rules[prior].method == rule.method)
        throw std::invalid_argument("duplicate RPC admission scope");
  }
  std::vector<RpcAdmissionRule> owned(rules.begin(), rules.end());
  std::sort(owned.begin(), owned.end(),
            [](const auto &a, const auto &b) { return a.method < b.method; });
  return owned;
}
void RpcRefill(RpcAdmissionRate rate, std::uint32_t &credits, std::uint16_t &fraction,
               std::uint64_t elapsed) noexcept {
  if (credits == rate.burst) {
    fraction = 0;
    return;
  }
  const auto debt = (std::uint64_t{rate.burst} - credits) * 1000 - fraction;
  const auto needed = (debt + rate.per_second - 1) / rate.per_second;
  if (elapsed >= needed) {
    credits = rate.burst;
    fraction = 0;
    return;
  }
  // elapsed<ceil(debt/rate), so this product+fraction is below missing*1000<=4194304000.
  const auto scaled = elapsed * rate.per_second + fraction;
  credits += static_cast<std::uint32_t>(scaled / 1000);
  fraction = static_cast<std::uint16_t>(scaled % 1000);
}
std::uint64_t RpcSaturatingAdd(std::uint64_t value, std::uint64_t increment) noexcept {
  const auto maximum = std::numeric_limits<std::uint64_t>::max();
  return increment > maximum - value ? maximum : value + increment;
}
} // namespace
struct RpcDispatchStream::Implementation final {
  ReliableMessageChannel &channel;
  const RpcRole role;
  const RpcOptions options;
  const std::vector<RpcMethod> methods;
  const std::uint64_t registry;
  const std::vector<RpcAdmissionRule> rules;
  std::array<RpcAdmissionState, 65> admission{};
  std::uint64_t admission_clock{};
  ReliableEntityEventStream events;
  std::optional<RpcCall> call;
  Implementation(ReliableMessageChannel &c, RpcRole r, RpcOptions o, std::vector<RpcMethod> m,
                 std::vector<RpcAdmissionRule> rates)
      : channel(c), role(r), options(o), methods(std::move(m)),
        registry(RpcRegistryHash(methods, o)), rules(std::move(rates)),
        events(c, RpcEnvelopeSchema(),
               {o.maximum_wire_bytes, 3, o.maximum_pending_calls, o.maximum_pending_bytes}) {
    ResetAdmission();
  }
  std::size_t RuleIndex(std::uint16_t method) const noexcept {
    const auto found =
        std::lower_bound(rules.begin(), rules.end(), method,
                         [](const auto &rule, auto value) { return rule.method < value; });
    return found != rules.end() && found->method == method
               ? static_cast<std::size_t>(found - rules.begin())
               : rules.size();
  }
  void ResetAdmission() noexcept {
    admission_clock = 0;
    for (std::size_t n = 0; n < rules.size(); ++n)
      admission[n] = {rules[n].method, rules[n].calls.burst, rules[n].bytes.burst, 0, 0, 0, 0};
  }
  bool CanAdmit(std::uint16_t method, std::size_t bytes) const noexcept {
    for (const auto scope : {std::uint16_t{0}, method}) {
      const auto n = RuleIndex(scope);
      if (n < rules.size() && (!admission[n].call_credits || admission[n].byte_credits < bytes))
        return false;
    }
    return true;
  }
  void Debit(std::uint16_t method, std::size_t bytes) noexcept {
    for (const auto scope : {std::uint16_t{0}, method}) {
      const auto n = RuleIndex(scope);
      if (n == rules.size())
        continue;
      auto &state = admission[n];
      --state.call_credits;
      state.byte_credits -= static_cast<std::uint32_t>(bytes);
      state.admitted_calls = RpcSaturatingAdd(state.admitted_calls, 1);
      state.admitted_bytes = RpcSaturatingAdd(state.admitted_bytes, bytes);
    }
  }
};
RpcDispatchStream::RpcDispatchStream(ReliableMessageChannel &channel, RpcRole role,
                                     std::span<const RpcMethod> methods, RpcOptions options)
    : RpcDispatchStream(channel, role, methods, options, {}) {}
RpcDispatchStream::RpcDispatchStream(ReliableMessageChannel &channel, RpcRole role,
                                     std::span<const RpcMethod> methods, RpcOptions options,
                                     std::span<const RpcAdmissionRule> rules) {
  const auto checked = CheckedRpcOptions(channel, role, options);
  auto owned = CheckedRpcMethods(methods, checked.maximum_argument_fields);
  auto rates = CheckedRpcAdmissionRules(owned, rules);
  implementation_ =
      std::make_unique<Implementation>(channel, role, checked, std::move(owned), std::move(rates));
}
RpcDispatchStream::~RpcDispatchStream() = default;
RpcSubmitResult RpcDispatchStream::Submit(const RpcCall &call) {
  auto &s = *implementation_;
  if (call.epoch != s.events.Epoch() || s.channel.Epoch() != s.events.Epoch())
    return RpcSubmitResult::EpochMismatch;
  if (call.registry != s.registry)
    return RpcSubmitResult::WrongRegistry;
  const auto *method = FindMethod(call.method);
  if (!method)
    return RpcSubmitResult::UnknownMethod;
  if (!RpcAllowed(method->direction, s.role))
    return RpcSubmitResult::DirectionDenied;
  std::size_t charge{};
  if (!call.id || call.id <= s.events.LastSubmitted() || !call.target.IsValid() ||
      call.arguments.id != call.id ||
      !Bounded(call.arguments, s.options.maximum_argument_fields, s.options.maximum_argument_bytes,
               charge) ||
      !ValidEventFields(method->arguments, call.arguments))
    return RpcSubmitResult::InvalidCall;
  if (s.events.PendingEvents() >= s.options.maximum_pending_calls ||
      charge + 97 > s.options.maximum_pending_bytes - s.events.TransmitBytes())
    return RpcSubmitResult::Backpressure;
  auto arguments = EncodeSnapshot(method->arguments, call.arguments);
  if (arguments.empty() || arguments.size() != charge)
    return RpcSubmitResult::InvalidCall;
  Snapshot envelope{call.id, {}, {}};
  envelope.fields.reserve(3);
  envelope.fields.push_back(RpcUnsigned(1, call.method));
  envelope.fields.push_back(RpcUnsigned(2, s.registry));
  envelope.fields.push_back({3, WireType::Bytes, std::move(arguments)});
  const ReliableEntityEvent event{call.epoch, call.id, call.target, std::move(envelope)};
  const auto result = s.events.Submit(event);
  if (result == EntityEventSubmitResult::Accepted)
    return RpcSubmitResult::Accepted;
  if (result == EntityEventSubmitResult::Backpressure)
    return RpcSubmitResult::Backpressure;
  if (result == EntityEventSubmitResult::EpochMismatch)
    return RpcSubmitResult::EpochMismatch;
  return RpcSubmitResult::InvalidCall;
}
RpcConsumeResult RpcDispatchStream::Consume(const ReliableMessage &message, bool owns) {
  auto &s = *implementation_;
  if (message.epoch != s.events.Epoch() || s.channel.Epoch() != s.events.Epoch())
    return RpcConsumeResult::EpochMismatch;
  if (!message.id)
    return RpcConsumeResult::Malformed;
  const std::span<const std::byte> bytes(message.bytes);
  if (!Magic(bytes, EventMagic))
    return RpcResult(s.events.Consume(message));
  if (bytes.size() < 60 || bytes.size() > s.options.maximum_wire_bytes ||
      EventGet(bytes, 28, 4) != bytes.size() - 32 || !EventGet(bytes, 12, 8))
    return RpcConsumeResult::Malformed;
  if (EventGet(bytes, 4, 8) != s.events.Epoch())
    return RpcConsumeResult::EpochMismatch;
  const auto id = EventGet(bytes, 12, 8);
  const NetworkEntityID target{static_cast<std::uint32_t>(EventGet(bytes, 20, 4)),
                               static_cast<std::uint32_t>(EventGet(bytes, 24, 4))};
  if (!target.IsValid())
    return RpcConsumeResult::Malformed;
  if (id <= s.events.LastReceived() || s.events.PendingCommit())
    return RpcResult(s.events.Consume(message));
  RpcEnvelope envelope;
  if (!RpcEnvelopeBytes(bytes.subspan(32), id, RpcEnvelopeSchema(), envelope))
    return RpcConsumeResult::Malformed;
  if (envelope.registry != s.registry)
    return RpcConsumeResult::WrongRegistry;
  const auto *method = FindMethod(envelope.method);
  if (!method)
    return RpcConsumeResult::UnknownMethod;
  const auto remote = s.role == RpcRole::Client ? RpcRole::Server : RpcRole::Client;
  if (!RpcAllowed(method->direction, remote))
    return RpcConsumeResult::DirectionDenied;
  if (method->requires_ownership && !owns)
    return RpcConsumeResult::OwnershipDenied;
  if (!RpcArgumentBytes(method->arguments, envelope.arguments, id, s.options))
    return RpcConsumeResult::ArgumentsRejected;
  if (!s.CanAdmit(envelope.method, bytes.size()))
    return RpcConsumeResult::RateLimited;
  Snapshot arguments;
  if (DecodeSnapshot(method->arguments, envelope.arguments, arguments) != SnapshotError::None ||
      arguments.id != id)
    return RpcConsumeResult::ArgumentsRejected;
  RpcCall staged{s.events.Epoch(), id, s.registry, envelope.method, target, std::move(arguments)};
  const auto result = s.events.Consume(message);
  if (result != EntityEventConsumeResult::EventReady)
    return RpcResult(result);
  // Reliable admission is the last fallible operation. The wrapper owns the decoded arguments;
  // discard the outer event without exposing an early host Commit before TakeCall below.
  static_assert(std::is_nothrow_move_constructible_v<RpcCall> &&
                noexcept(PublishOwnedValue(std::declval<std::optional<RpcCall> &>(),
                                           std::declval<RpcCall &&>())));
  (void)s.events.TakeEvent();
  PublishOwnedValue(s.call, std::move(staged));
  s.Debit(envelope.method, bytes.size());
  return RpcConsumeResult::CallReady;
}
std::optional<RpcCall> RpcDispatchStream::TakeCall() noexcept {
  auto &s = *implementation_;
  auto call = std::move(s.call);
  s.call.reset();
  return call;
}
EntityEventCommitResult RpcDispatchStream::Commit(std::uint64_t epoch, std::uint64_t id) {
  auto &s = *implementation_;
  if (epoch != s.events.Epoch() || s.channel.Epoch() != s.events.Epoch())
    return EntityEventCommitResult::EpochMismatch;
  if (s.call)
    return EntityEventCommitResult::InvalidState;
  return s.events.Commit(epoch, id);
}
bool RpcDispatchStream::Reset(std::uint64_t epoch) noexcept {
  auto &s = *implementation_;
  if (!s.events.Reset(epoch))
    return false;
  s.call.reset();
  s.ResetAdmission();
  return true;
}
bool RpcDispatchStream::AdvanceAdmissionClock(std::uint64_t milliseconds) noexcept {
  auto &s = *implementation_;
  if (milliseconds < s.admission_clock)
    return false;
  const auto elapsed = milliseconds - s.admission_clock;
  if (!elapsed)
    return true;
  for (std::size_t n = 0; n < s.rules.size(); ++n) {
    auto &state = s.admission[n];
    RpcRefill(s.rules[n].calls, state.call_credits, state.call_fraction, elapsed);
    RpcRefill(s.rules[n].bytes, state.byte_credits, state.byte_fraction, elapsed);
  }
  s.admission_clock = milliseconds;
  return true;
}
std::uint64_t RpcDispatchStream::AdmissionClock() const noexcept {
  return implementation_->admission_clock;
}
std::span<const RpcAdmissionRule> RpcDispatchStream::AdmissionRules() const noexcept {
  return implementation_->rules;
}
std::optional<RpcAdmissionState>
RpcDispatchStream::AdmissionState(std::uint16_t method) const noexcept {
  const auto &s = *implementation_;
  const auto index = s.RuleIndex(method);
  return index == s.rules.size() ? std::nullopt : std::optional{s.admission[index]};
}
RpcRole RpcDispatchStream::Role() const noexcept { return implementation_->role; }
std::uint64_t RpcDispatchStream::RegistryHash() const noexcept { return implementation_->registry; }
std::span<const RpcMethod> RpcDispatchStream::Methods() const noexcept {
  return implementation_->methods;
}
const RpcMethod *RpcDispatchStream::FindMethod(std::uint16_t id) const noexcept {
  const auto &methods = implementation_->methods;
  const auto found =
      std::lower_bound(methods.begin(), methods.end(), id,
                       [](const auto &method, auto value) { return method.id < value; });
  return found != methods.end() && found->id == id ? &*found : nullptr;
}
const RpcOptions &RpcDispatchStream::Options() const noexcept { return implementation_->options; }
std::uint64_t RpcDispatchStream::Epoch() const noexcept { return implementation_->events.Epoch(); }
std::uint64_t RpcDispatchStream::LastSubmitted() const noexcept {
  return implementation_->events.LastSubmitted();
}
std::uint64_t RpcDispatchStream::LastReceived() const noexcept {
  return implementation_->events.LastReceived();
}
std::uint64_t RpcDispatchStream::LastCommitted() const noexcept {
  return implementation_->events.LastCommitted();
}
std::uint64_t RpcDispatchStream::LastAcknowledged() const noexcept {
  return implementation_->events.LastAcknowledged();
}
std::uint64_t RpcDispatchStream::PendingCommit() const noexcept {
  return implementation_->events.PendingCommit();
}
std::size_t RpcDispatchStream::PendingCalls() const noexcept {
  return implementation_->events.PendingEvents();
}
std::size_t RpcDispatchStream::TransmitBytes() const noexcept {
  return implementation_->events.TransmitBytes();
}
std::size_t RpcDispatchStream::ReceiveBytes() const noexcept {
  return implementation_->events.ReceiveBytes();
}
bool RpcDispatchStream::HasCall() const noexcept { return implementation_->call.has_value(); }

namespace {
RpcFanoutOptions CheckedRpcFanoutOptions(RpcFanoutOptions o) {
  if (!o.maximum_offers || o.maximum_offers > 64 || o.maximum_source_bytes < 125 ||
      o.maximum_source_bytes > 4194304 || !o.maximum_attempts || o.maximum_attempts > 65535)
    throw std::invalid_argument("invalid RPC fanout bounds");
  return o;
}
RpcFanoutBeginResult RpcOfferShape(const RpcFanoutOffer &offer, std::size_t &charge) {
  if (!offer.peer || !offer.peer_id || !offer.source)
    return RpcFanoutBeginResult::InvalidOffer;
  const auto &call = *offer.source;
  if (!call.epoch || !call.id || !call.registry || !call.method || !call.target.IsValid() ||
      call.arguments.id != call.id)
    return RpcFanoutBeginResult::InvalidOffer;
  if (!Bounded(call.arguments, 256, 65439, charge))
    return RpcFanoutBeginResult::Capacity;
  std::array<std::uint16_t, 256> ids{};
  std::size_t count = 0;
  for (const auto *fields : {&call.arguments.fields, &call.arguments.unknown_fields})
    for (const auto &field : *fields) {
      if (!field.id || field.wire_type < WireType::Unsigned || field.wire_type > WireType::Bytes)
        return RpcFanoutBeginResult::InvalidOffer;
      ids[count++] = field.id;
    }
  std::sort(ids.begin(), ids.begin() + count);
  if (std::adjacent_find(ids.begin(), ids.begin() + count) != ids.begin() + count)
    return RpcFanoutBeginResult::InvalidOffer;
  charge += 97;
  return RpcFanoutBeginResult::Accepted;
}
} // namespace
struct RpcFanout::Implementation final {
  struct Pending final {
    RpcDispatchStream *peer{};
    ConnectionID peer_id{};
    RpcCall source;
    std::size_t charge{};
    std::uint32_t attempts{};
    bool done{};
  };
  static_assert(std::is_nothrow_move_assignable_v<std::vector<Pending>> &&
                std::is_nothrow_default_constructible_v<RpcCall> &&
                std::is_nothrow_move_assignable_v<RpcCall> &&
                std::is_nothrow_destructible_v<Pending> &&
                noexcept(PublishOwnedValue(std::declval<std::optional<RpcFanoutEvent> &>(),
                                           std::declval<RpcFanoutEvent &&>())) &&
                std::is_nothrow_move_constructible_v<std::optional<RpcFanoutEvent>>);
  const RpcFanoutOptions options;
  std::vector<Pending> pending;
  std::optional<RpcFanoutEvent> event;
  std::uint64_t cycle{};
  std::size_t remaining{}, bytes{}, cursor{};
  explicit Implementation(RpcFanoutOptions o) : options(o) {}
};
RpcFanout::RpcFanout(RpcFanoutOptions o)
    : implementation_(std::make_unique<Implementation>(CheckedRpcFanoutOptions(o))) {}
RpcFanout::~RpcFanout() = default;
RpcFanoutBeginResult RpcFanout::Begin(std::uint64_t cycle, std::span<const RpcFanoutOffer> offers) {
  auto &s = *implementation_;
  if (s.remaining || s.event)
    return RpcFanoutBeginResult::Busy;
  if (!cycle || cycle <= s.cycle)
    return RpcFanoutBeginResult::InvalidCycle;
  if (offers.empty())
    return RpcFanoutBeginResult::InvalidOffer;
  if (offers.size() > s.options.maximum_offers)
    return RpcFanoutBeginResult::Capacity;
  std::array<std::size_t, 64> charges{};
  std::size_t bytes = 0;
  for (std::size_t i = 0; i < offers.size(); ++i) {
    const auto result = RpcOfferShape(offers[i], charges[i]);
    if (result != RpcFanoutBeginResult::Accepted)
      return result;
    for (std::size_t prior = 0; prior < i; ++prior)
      if (offers[prior].peer == offers[i].peer || offers[prior].peer_id == offers[i].peer_id)
        return RpcFanoutBeginResult::InvalidOffer;
    if (charges[i] > s.options.maximum_source_bytes - bytes)
      return RpcFanoutBeginResult::Capacity;
    bytes += charges[i];
  }
  std::vector<Implementation::Pending> pending;
  pending.reserve(offers.size());
  for (std::size_t i = 0; i < offers.size(); ++i)
    pending.push_back({offers[i].peer, offers[i].peer_id, *offers[i].source, charges[i]});
  s.pending = std::move(pending);
  s.cycle = cycle;
  s.remaining = offers.size();
  s.bytes = bytes;
  s.cursor = 0;
  return RpcFanoutBeginResult::Accepted;
}
RpcFanoutPumpResult RpcFanout::Pump() {
  auto &s = *implementation_;
  if (s.event)
    return RpcFanoutPumpResult::Backpressure;
  if (!s.remaining)
    return RpcFanoutPumpResult::Empty;
  std::size_t at = s.cursor;
  while (s.pending[at].done)
    at = (at + 1) % s.pending.size();
  auto &pending = s.pending[at];
  const auto &call = pending.source;
  RpcFanoutEvent event{s.cycle,     pending.peer_id, call.epoch,
                       call.id,     call.registry,   pending.peer->Epoch(),
                       call.target, call.method,     pending.attempts + 1};
  event.result = pending.peer->Submit(call);
  event.retry =
      event.result == RpcSubmitResult::Backpressure && event.attempt < s.options.maximum_attempts;
  // Admission has returned: only statically proven no-throw publication, scalar changes and
  // destruction remain. No later allocation can strand an admitted target.
  pending.attempts = event.attempt;
  s.cursor = (at + 1) % s.pending.size();
  if (!event.retry) {
    pending.done = true;
    pending.source = {};
    pending.peer = nullptr;
    s.bytes -= pending.charge;
    --s.remaining;
  }
  PublishOwnedValue(s.event, std::move(event));
  if (!s.remaining) {
    s.pending.clear();
    s.cursor = 0;
  }
  return RpcFanoutPumpResult::Published;
}
std::optional<RpcFanoutEvent> RpcFanout::TakeEvent() noexcept {
  auto &s = *implementation_;
  auto event = std::move(s.event);
  s.event.reset();
  return event;
}
bool RpcFanout::Cancel() noexcept {
  auto &s = *implementation_;
  if (!s.remaining)
    return false;
  s.pending.clear();
  s.remaining = s.bytes = s.cursor = 0;
  return true;
}
const RpcFanoutOptions &RpcFanout::Options() const noexcept { return implementation_->options; }
std::uint64_t RpcFanout::LastCycle() const noexcept { return implementation_->cycle; }
std::size_t RpcFanout::Remaining() const noexcept { return implementation_->remaining; }
std::size_t RpcFanout::SourceBytes() const noexcept { return implementation_->bytes; }
bool RpcFanout::HasEvent() const noexcept { return implementation_->event.has_value(); }
} // namespace nexora::network
