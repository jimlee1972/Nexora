#include "Nexora/Network/SnapshotStream.h"
#include <algorithm>
#include <array>
#include <stdexcept>
#include <type_traits>
#include <utility>
namespace nexora::network {
namespace {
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
  s.ready = std::move(ready);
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
} // namespace nexora::network
