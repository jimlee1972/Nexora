#include "Nexora/Network/EntityView.h"
#include "Nexora/Network/EntityViewPolicy.h"
#include "Nexora/Network/EntityViewSnapshot.h"
#include "Nexora/Network/FloatingQuantization.h"
#include "Nexora/Network/InterestSnapshot.h"
#include "Nexora/Network/QuantizedReplication.h"
#include <bit>
#include <stdexcept>
#include <type_traits>

#include <algorithm>
#include <array>
#include <iterator>
#include <limits>
#include <ranges>
#include <unordered_set>

namespace nexora::network {
namespace {
constexpr std::uint32_t kSnapshotMagic = 0x4e535250; // "PRSN" in little endian.
constexpr std::uint32_t kDeltaMagic = 0x544c444e;    // "NDLT" in little endian.

template <typename T> void Write(std::vector<std::byte> &out, T value) {
  for (std::size_t i = 0; i < sizeof(T); ++i) {
    out.push_back(static_cast<std::byte>((value >> (i * 8)) & 0xff));
  }
}

template <typename T> bool Read(std::span<const std::byte> bytes, std::size_t &offset, T &value) {
  if (offset > bytes.size() || bytes.size() - offset < sizeof(T)) {
    return false;
  }
  value = 0;
  for (std::size_t i = 0; i < sizeof(T); ++i) {
    value |= static_cast<T>(std::to_integer<std::uint8_t>(bytes[offset++])) << (i * 8);
  }
  return true;
}

void HashByte(std::uint64_t &hash, std::uint8_t value) {
  hash ^= value;
  hash *= 1099511628211ull;
}

template <typename T> void HashValue(std::uint64_t &hash, T value) {
  for (std::size_t i = 0; i < sizeof(T); ++i) {
    HashByte(hash, static_cast<std::uint8_t>((value >> (i * 8)) & 0xff));
  }
}

bool EntityLess(NetworkEntityID a, NetworkEntityID b) {
  return a.index < b.index || (a.index == b.index && a.generation < b.generation);
}

std::vector<SnapshotField> CanonicalFields(const Snapshot &snapshot) {
  auto fields = snapshot.fields;
  fields.insert(fields.end(), snapshot.unknown_fields.begin(), snapshot.unknown_fields.end());
  std::sort(fields.begin(), fields.end(), [](const auto &a, const auto &b) { return a.id < b.id; });
  return fields;
}
} // namespace

ReplicationSchema::ReplicationSchema(std::uint32_t schema_id, std::uint16_t version,
                                     std::vector<ReplicationField> fields)
    : schema_id_(schema_id), version_(version), fields_(std::move(fields)) {
  std::sort(fields_.begin(), fields_.end(),
            [](const auto &a, const auto &b) { return a.id < b.id; });
  valid_ = schema_id_ != 0 && version_ != 0 && !fields_.empty();
  std::uint16_t previous{};
  for (const auto &field : fields_) {
    valid_ = valid_ && field.id != 0 && field.id != previous && !field.name.empty();
    if (field.quantization) {
      valid_ = valid_ && field.wire_type != WireType::Bytes && field.quantization->bits > 0 &&
               field.quantization->bits <= 63 &&
               field.quantization->minimum <= field.quantization->maximum;
    }
    previous = field.id;
  }
  if (!valid_) {
    return;
  }
  hash_ = 14695981039346656037ull;
  HashValue(hash_, schema_id_);
  HashValue(hash_, version_);
  for (const auto &field : fields_) {
    HashValue(hash_, field.id);
    HashByte(hash_, static_cast<std::uint8_t>(field.wire_type));
    HashByte(hash_, static_cast<std::uint8_t>(field.compatibility));
    HashByte(hash_, field.quantization.has_value());
    if (field.quantization) {
      HashValue(hash_, static_cast<std::uint64_t>(field.quantization->minimum));
      HashValue(hash_, static_cast<std::uint64_t>(field.quantization->maximum));
      HashByte(hash_, field.quantization->bits);
    }
  }
}

const ReplicationField *ReplicationSchema::Find(std::uint16_t id) const noexcept {
  const auto found =
      std::lower_bound(fields_.begin(), fields_.end(), id,
                       [](const auto &field, auto value) { return field.id < value; });
  return found != fields_.end() && found->id == id ? &*found : nullptr;
}

bool ReplicationSchema::IsBackwardCompatibleWith(const ReplicationSchema &older) const noexcept {
  if (!valid_ || !older.valid_ || schema_id_ != older.schema_id_ || version_ < older.version_) {
    return false;
  }
  for (const auto &old : older.fields_) {
    const auto *field = Find(old.id);
    if (!field || field->wire_type != old.wire_type || field->quantization != old.quantization) {
      return false;
    }
  }
  return std::all_of(fields_.begin(), fields_.end(), [&older](const auto &field) {
    return older.Find(field.id) || field.compatibility == FieldCompatibility::Optional;
  });
}

std::vector<std::byte> EncodeSnapshot(const ReplicationSchema &schema, const Snapshot &snapshot) {
  if (!schema.IsValid()) {
    return {};
  }
  const auto fields = CanonicalFields(snapshot);
  if (fields.size() > std::numeric_limits<std::uint16_t>::max()) {
    return {};
  }
  std::vector<std::byte> out;
  Write(out, kSnapshotMagic);
  Write(out, schema.ID());
  Write(out, schema.Version());
  Write(out, schema.Hash());
  Write(out, snapshot.id);
  Write(out, static_cast<std::uint16_t>(fields.size()));
  std::uint16_t previous{};
  for (const auto &field : fields) {
    if (field.id == 0 || field.id == previous ||
        field.payload.size() > std::numeric_limits<std::uint32_t>::max()) {
      return {};
    }
    if (const auto *known = schema.Find(field.id); known && known->wire_type != field.wire_type) {
      return {};
    }
    Write(out, field.id);
    Write(out, static_cast<std::uint8_t>(field.wire_type));
    Write(out, static_cast<std::uint32_t>(field.payload.size()));
    out.insert(out.end(), field.payload.begin(), field.payload.end());
    previous = field.id;
  }
  return out;
}

SnapshotError DecodeSnapshot(const ReplicationSchema &schema, std::span<const std::byte> encoded,
                             Snapshot &snapshot) {
  if (!schema.IsValid()) {
    return SnapshotError::InvalidSchema;
  }
  std::size_t offset{};
  std::uint32_t magic{}, schema_id{};
  std::uint16_t version{}, count{};
  std::uint64_t encoded_hash{}, id{};
  if (!Read(encoded, offset, magic) || !Read(encoded, offset, schema_id) ||
      !Read(encoded, offset, version) || !Read(encoded, offset, encoded_hash) ||
      !Read(encoded, offset, id) || !Read(encoded, offset, count) || magic != kSnapshotMagic ||
      schema_id != schema.ID() || version == 0) {
    return SnapshotError::WrongSchema;
  }
  (void)encoded_hash; // Exposed in the header for handshake/capture diagnostics; compatibility is
                      // field based.
  Snapshot decoded{id, {}, {}};
  std::uint16_t previous{};
  for (std::uint16_t index = 0; index < count; ++index) {
    std::uint16_t field_id{};
    std::uint8_t wire{};
    std::uint32_t size{};
    if (!Read(encoded, offset, field_id) || !Read(encoded, offset, wire) ||
        !Read(encoded, offset, size) || field_id == 0 || field_id <= previous ||
        offset > encoded.size() || encoded.size() - offset < size || wire < 1 || wire > 3) {
      return field_id == previous ? SnapshotError::DuplicateField : SnapshotError::Malformed;
    }
    SnapshotField field{field_id,
                        static_cast<WireType>(wire),
                        {encoded.begin() + static_cast<std::ptrdiff_t>(offset),
                         encoded.begin() + static_cast<std::ptrdiff_t>(offset + size)}};
    offset += size;
    if (const auto *known = schema.Find(field_id)) {
      if (known->wire_type != field.wire_type) {
        return SnapshotError::WireTypeMismatch;
      }
      decoded.fields.push_back(std::move(field));
    } else {
      decoded.unknown_fields.push_back(std::move(field));
    }
    previous = field_id;
  }
  if (offset != encoded.size()) {
    return SnapshotError::Malformed;
  }
  for (const auto &field : schema.Fields()) {
    if (field.compatibility == FieldCompatibility::Required &&
        std::none_of(decoded.fields.begin(), decoded.fields.end(),
                     [&field](const auto &value) { return value.id == field.id; })) {
      return SnapshotError::MissingRequiredField;
    }
  }
  snapshot = std::move(decoded);
  return SnapshotError::None;
}

DeltaPacket EncodeDelta(const ReplicationSchema &schema, const Snapshot &snapshot,
                        const Snapshot *baseline) {
  auto full = [&] {
    DeltaPacket packet{snapshot.id, 0, true, {}};
    Write(packet.bytes, kDeltaMagic);
    Write(packet.bytes, std::uint8_t{1});
    auto bytes = EncodeSnapshot(schema, snapshot);
    packet.bytes.insert(packet.bytes.end(), bytes.begin(), bytes.end());
    return packet;
  };
  if (!baseline)
    return full();
  const auto fields = CanonicalFields(snapshot);
  const auto old_fields = CanonicalFields(*baseline);
  // The legacy bitset addresses schema fields only. Preserve any changed foreign data by using
  // its existing full representation, including fields supplied in either public input vector.
  auto foreign = [&schema](const SnapshotField &field) { return schema.Find(field.id) == nullptr; };
  if (!std::ranges::equal(fields | std::views::filter(foreign),
                          old_fields | std::views::filter(foreign)))
    return full();
  DeltaPacket packet{snapshot.id, baseline->id, false, {}};
  Write(packet.bytes, kDeltaMagic);
  Write(packet.bytes, std::uint8_t{0});
  const auto bit_bytes = (schema.Fields().size() + 7) / 8;
  Write(packet.bytes, static_cast<std::uint16_t>(bit_bytes));
  const auto bit_offset = packet.bytes.size();
  packet.bytes.resize(packet.bytes.size() + bit_bytes);
  for (std::size_t index = 0; index < schema.Fields().size(); ++index) {
    const auto id = schema.Fields()[index].id;
    const auto current =
        std::find_if(fields.begin(), fields.end(), [id](const auto &f) { return f.id == id; });
    const auto old = std::find_if(old_fields.begin(), old_fields.end(),
                                  [id](const auto &f) { return f.id == id; });
    if ((current == fields.end()) != (old == old_fields.end()) ||
        (current != fields.end() && *current != *old)) {
      packet.bytes[bit_offset + index / 8] |= static_cast<std::byte>(1u << (index % 8));
      Write(packet.bytes, static_cast<std::uint8_t>(current != fields.end()));
      if (current != fields.end()) {
        Write(packet.bytes, static_cast<std::uint32_t>(current->payload.size()));
        packet.bytes.insert(packet.bytes.end(), current->payload.begin(), current->payload.end());
      }
    }
  }
  return packet;
}

DeltaError DecodeDelta(const ReplicationSchema &schema, const DeltaPacket &packet,
                       const Snapshot *baseline, Snapshot &snapshot) {
  std::size_t offset{};
  std::uint32_t magic{};
  std::uint8_t full{};
  if (!Read(std::span{packet.bytes}, offset, magic) ||
      !Read(std::span{packet.bytes}, offset, full) || magic != kDeltaMagic || full > 1 ||
      static_cast<bool>(full) != packet.full_snapshot) {
    return DeltaError::Malformed;
  }
  if (full) {
    auto error = DecodeSnapshot(schema, std::span{packet.bytes}.subspan(offset), snapshot);
    return error == SnapshotError::None ? DeltaError::None : DeltaError::SnapshotRejected;
  }
  if (!baseline || baseline->id != packet.baseline_id) {
    return DeltaError::BaselineMissing;
  }
  std::uint16_t bit_bytes{};
  const auto expected = (schema.Fields().size() + 7) / 8;
  if (!Read(std::span{packet.bytes}, offset, bit_bytes) || bit_bytes != expected ||
      offset + bit_bytes > packet.bytes.size()) {
    return DeltaError::Malformed;
  }
  const auto bits = std::span{packet.bytes}.subspan(offset, bit_bytes);
  offset += bit_bytes;
  auto decoded = *baseline;
  decoded.id = packet.snapshot_id;
  for (std::size_t index = 0; index < schema.Fields().size(); ++index) {
    if ((std::to_integer<std::uint8_t>(bits[index / 8]) & (1u << (index % 8))) == 0) {
      continue;
    }
    std::uint8_t present{};
    if (!Read(std::span{packet.bytes}, offset, present) || present > 1) {
      return DeltaError::Malformed;
    }
    const auto id = schema.Fields()[index].id;
    std::erase_if(decoded.fields, [id](const auto &field) { return field.id == id; });
    if (present) {
      std::uint32_t size{};
      if (!Read(std::span{packet.bytes}, offset, size) || offset + size > packet.bytes.size()) {
        return DeltaError::Malformed;
      }
      decoded.fields.push_back(
          {id,
           schema.Fields()[index].wire_type,
           {packet.bytes.begin() + static_cast<std::ptrdiff_t>(offset),
            packet.bytes.begin() + static_cast<std::ptrdiff_t>(offset + size)}});
      offset += size;
    }
  }
  if (offset != packet.bytes.size()) {
    return DeltaError::Malformed;
  }
  std::sort(decoded.fields.begin(), decoded.fields.end(),
            [](const auto &a, const auto &b) { return a.id < b.id; });
  for (const auto &field : schema.Fields()) {
    if (field.compatibility == FieldCompatibility::Required &&
        std::none_of(decoded.fields.begin(), decoded.fields.end(),
                     [&field](const auto &value) { return value.id == field.id; })) {
      return DeltaError::SnapshotRejected;
    }
  }
  snapshot = std::move(decoded);
  return DeltaError::None;
}

namespace {
constexpr std::uint32_t kDeltaWireMagic = 0x3150444e; // NDP1, canonical little endian.
DeltaWireError WireSchema(const ReplicationSchema &schema, DeltaWireLimits limits) {
  if (!limits.maximum_bytes || limits.maximum_bytes > 65536 || !limits.maximum_fields ||
      limits.maximum_fields > 256)
    return DeltaWireError::InvalidLimits;
  if (!schema.IsValid())
    return DeltaWireError::InvalidSchema;
  if (schema.Fields().size() > limits.maximum_fields)
    return DeltaWireError::Capacity;
  for (const auto &field : schema.Fields())
    if (field.wire_type < WireType::Unsigned || field.wire_type > WireType::Bytes ||
        field.compatibility > FieldCompatibility::Required)
      return DeltaWireError::InvalidSchema;
  return DeltaWireError::None;
}
DeltaWireError WirePayload(const ReplicationSchema &schema, std::span<const std::byte> bytes,
                           std::uint64_t snapshot, std::uint64_t baseline, DeltaWireLimits limits,
                           bool &is_full) {
  using Error = DeltaWireError;
  std::size_t offset = 0;
  std::uint32_t magic{};
  std::uint8_t full{};
  if (!snapshot || !Read(bytes, offset, magic) || magic != kDeltaMagic ||
      !Read(bytes, offset, full) || full > 1 ||
      (full ? baseline != 0 : !baseline || baseline == snapshot))
    return Error::Malformed;
  is_full = full != 0;
  if (full) {
    std::uint32_t schema_id{};
    std::uint16_t version{}, count{};
    std::uint64_t hash{}, id{};
    if (!Read(bytes, offset, magic) || magic != kSnapshotMagic || !Read(bytes, offset, schema_id) ||
        !Read(bytes, offset, version) || !Read(bytes, offset, hash) || !Read(bytes, offset, id) ||
        !Read(bytes, offset, count))
      return Error::Malformed;
    if (schema_id != schema.ID() || version != schema.Version() || hash != schema.Hash())
      return Error::WrongSchema;
    if (id != snapshot)
      return Error::Malformed;
    if (count > limits.maximum_fields)
      return Error::Capacity;
    std::array<std::uint16_t, 256> seen{};
    std::uint16_t previous = 0;
    for (std::size_t index = 0; index < count; ++index) {
      std::uint16_t field_id{};
      std::uint8_t wire{};
      std::uint32_t length{};
      if (!Read(bytes, offset, field_id) || !field_id || field_id <= previous ||
          !Read(bytes, offset, wire) || wire < 1 || wire > 3 || !Read(bytes, offset, length) ||
          length > bytes.size() - offset)
        return Error::Malformed;
      const auto *known = schema.Find(field_id);
      if (known && known->wire_type != static_cast<WireType>(wire))
        return Error::Malformed;
      previous = seen[index] = field_id;
      offset += length;
    }
    for (const auto &field : schema.Fields())
      if (field.compatibility == FieldCompatibility::Required &&
          std::find(seen.begin(), seen.begin() + count, field.id) == seen.begin() + count)
        return Error::Malformed;
  } else {
    std::uint16_t bit_bytes{};
    const auto expected = (schema.Fields().size() + 7) / 8;
    if (!Read(bytes, offset, bit_bytes) || bit_bytes != expected ||
        bit_bytes > bytes.size() - offset)
      return Error::Malformed;
    const auto bits = bytes.subspan(offset, bit_bytes);
    offset += bit_bytes;
    const auto used = schema.Fields().size() % 8;
    if (used && (std::to_integer<unsigned>(bits.back()) & (255U << used)))
      return Error::Malformed;
    for (std::size_t index = 0; index < schema.Fields().size(); ++index) {
      if (!(std::to_integer<unsigned>(bits[index / 8]) & (1U << (index % 8))))
        continue;
      std::uint8_t present{};
      if (!Read(bytes, offset, present) || present > 1 ||
          (!present && schema.Fields()[index].compatibility == FieldCompatibility::Required))
        return Error::Malformed;
      if (present) {
        std::uint32_t length{};
        if (!Read(bytes, offset, length) || length > bytes.size() - offset)
          return Error::Malformed;
        offset += length;
      }
    }
  }
  return offset == bytes.size() ? Error::None : Error::Malformed;
}
} // namespace
std::vector<std::byte> EncodeDeltaPacket(const ReplicationSchema &schema, const DeltaPacket &packet,
                                         DeltaWireLimits limits) {
  if (WireSchema(schema, limits) != DeltaWireError::None ||
      limits.maximum_bytes < DeltaWireHeaderBytes ||
      packet.bytes.size() > limits.maximum_bytes - DeltaWireHeaderBytes)
    return {};
  bool full = false;
  if (WirePayload(schema, packet.bytes, packet.snapshot_id, packet.baseline_id, limits, full) !=
          DeltaWireError::None ||
      full != packet.full_snapshot)
    return {};
  std::vector<std::byte> result;
  result.reserve(DeltaWireHeaderBytes + packet.bytes.size());
  Write(result, kDeltaWireMagic);
  Write(result, schema.ID());
  Write(result, schema.Version());
  Write(result, schema.Hash());
  Write(result, packet.snapshot_id);
  Write(result, packet.baseline_id);
  Write(result, static_cast<std::uint32_t>(packet.bytes.size()));
  result.insert(result.end(), packet.bytes.begin(), packet.bytes.end());
  return result;
}
DeltaWireError DecodeDeltaPacket(const ReplicationSchema &schema, std::span<const std::byte> bytes,
                                 DeltaPacket &packet, DeltaWireLimits limits) {
  const auto error = WireSchema(schema, limits);
  if (error != DeltaWireError::None)
    return error;
  if (bytes.size() > limits.maximum_bytes)
    return DeltaWireError::Capacity;
  std::size_t offset = 0;
  std::uint32_t magic{}, schema_id{}, size{};
  std::uint16_t version{};
  std::uint64_t hash{}, snapshot{}, baseline{};
  if (!Read(bytes, offset, magic) || magic != kDeltaWireMagic || !Read(bytes, offset, schema_id) ||
      !Read(bytes, offset, version) || !Read(bytes, offset, hash) ||
      !Read(bytes, offset, snapshot) || !Read(bytes, offset, baseline) ||
      !Read(bytes, offset, size) || size != bytes.size() - offset)
    return DeltaWireError::Malformed;
  if (schema_id != schema.ID() || version != schema.Version() || hash != schema.Hash())
    return DeltaWireError::WrongSchema;
  const auto payload = bytes.subspan(offset);
  bool full = false;
  const auto validation = WirePayload(schema, payload, snapshot, baseline, limits, full);
  if (validation != DeltaWireError::None)
    return validation;
  DeltaPacket decoded{snapshot, baseline, full, {payload.begin(), payload.end()}};
  packet = std::move(decoded);
  return DeltaWireError::None;
}

void BaselineStore::Insert(Snapshot snapshot) {
  std::erase_if(snapshots_, [&snapshot](const auto &item) { return item.id == snapshot.id; });
  snapshots_.push_back(std::move(snapshot));
  while (snapshots_.size() > capacity_) {
    snapshots_.erase(snapshots_.begin());
  }
}

const Snapshot *BaselineStore::Find(std::uint64_t id) const noexcept {
  const auto found = std::find_if(snapshots_.begin(), snapshots_.end(),
                                  [id](const auto &snapshot) { return snapshot.id == id; });
  return found == snapshots_.end() ? nullptr : &*found;
}

InterestChanges InterestManager::Update(ConnectionID connection, const IInterestProvider &provider,
                                        std::size_t budget) {
  InterestChanges changes;
  if (connection == 0 || budget == 0) {
    return changes;
  }
  auto &state = states_[connection];
  auto query = provider.Query(connection, state.cursor, budget);
  changes.work = std::min(budget, query.entities.size());
  if (query.entities.size() > budget) {
    query.entities.resize(budget);
    query.complete = false;
  }
  state.pending.insert(state.pending.end(), query.entities.begin(), query.entities.end());
  state.cursor = query.next_cursor;
  if (!query.complete) {
    return changes;
  }
  std::sort(state.pending.begin(), state.pending.end(), EntityLess);
  state.pending.erase(std::unique(state.pending.begin(), state.pending.end()), state.pending.end());
  std::sort(state.active.begin(), state.active.end(), EntityLess);
  std::set_difference(state.pending.begin(), state.pending.end(), state.active.begin(),
                      state.active.end(), std::back_inserter(changes.spawn), EntityLess);
  std::set_difference(state.active.begin(), state.active.end(), state.pending.begin(),
                      state.pending.end(), std::back_inserter(changes.despawn), EntityLess);
  state.active = std::move(state.pending);
  state.pending.clear();
  state.cursor = 0;
  changes.complete = true;
  return changes;
}

void InterestManager::Remove(ConnectionID connection) { states_.erase(connection); }

bool InterestManager::Contains(ConnectionID connection, NetworkEntityID entity) const {
  const auto found = states_.find(connection);
  return found != states_.end() &&
         std::find(found->second.active.begin(), found->second.active.end(), entity) !=
             found->second.active.end();
}

namespace {
bool InterestPositionValid(const std::array<std::int64_t, 3> &position) noexcept {
  return std::ranges::all_of(
      position, [](auto value) { return value >= -1000000000LL && value <= 1000000000LL; });
}
class InterestSnapshot final : public IInterestProvider {
public:
  InterestSnapshot(std::vector<InterestEntity> entities, std::vector<InterestViewer> viewers)
      : entities_(std::move(entities)), viewers_(std::move(viewers)) {}
  InterestQuery Query(ConnectionID connection, std::size_t cursor,
                      std::size_t max_work) const override {
    if (!max_work || cursor > entities_.size())
      return {{}, cursor, false};
    const auto viewer = std::lower_bound(viewers_.begin(), viewers_.end(), connection,
                                         [](const auto &v, auto id) { return v.connection < id; });
    if (viewer == viewers_.end() || viewer->connection != connection)
      return {{}, 0, true};
    const auto count = std::min({max_work, std::size_t{64}, entities_.size() - cursor});
    InterestQuery result{{}, cursor + count, cursor + count == entities_.size()};
    result.entities.reserve(count);
    for (std::size_t i = cursor; i < result.next_cursor; ++i)
      if (Matches(entities_[i], *viewer))
        result.entities.push_back(entities_[i].entity);
    return result;
  }

private:
  static bool Matches(const InterestEntity &e, const InterestViewer &v) noexcept {
    if ((v.limit_zone && e.zone != v.zone) || (v.limit_team && e.team != v.team))
      return false;
    if ((v.include_owned && e.owner == v.connection) ||
        std::binary_search(v.subscriptions.begin(), v.subscriptions.end(), e.entity, EntityLess))
      return true;
    // Each difference is at most2e9, its square at most4e18, and the3-axis sum at most12e18,
    // strictly below UINT64_MAX. Bounds are validated before retaining this immutable snapshot.
    std::uint64_t squared = 0;
    for (unsigned axis = 0; axis < 3; ++axis) {
      const auto difference = e.position[axis] - v.position[axis];
      squared += static_cast<std::uint64_t>(difference * difference);
    }
    return squared <= v.radius * v.radius;
  }
  std::vector<InterestEntity> entities_;
  std::vector<InterestViewer> viewers_;
};
} // namespace
std::unique_ptr<IInterestProvider> CreateInterestSnapshot(std::span<const InterestEntity> entities,
                                                          std::span<const InterestViewer> viewers) {
  if (entities.size() > 4096 || viewers.size() > 64)
    return {};
  for (const auto &entity : entities)
    if (!entity.entity.IsValid() || !InterestPositionValid(entity.position))
      return {};
  for (const auto &viewer : viewers) {
    if (!viewer.connection || !InterestPositionValid(viewer.position) ||
        viewer.radius > 2000000000ULL || viewer.subscriptions.size() > 64 ||
        !std::ranges::all_of(viewer.subscriptions, [](auto id) { return id.IsValid(); }))
      return {};
  }
  std::vector<InterestEntity> owned_entities(entities.begin(), entities.end());
  std::vector<InterestViewer> owned_viewers(viewers.begin(), viewers.end());
  std::sort(owned_entities.begin(), owned_entities.end(),
            [](const auto &a, const auto &b) { return EntityLess(a.entity, b.entity); });
  std::sort(owned_viewers.begin(), owned_viewers.end(),
            [](const auto &a, const auto &b) { return a.connection < b.connection; });
  if (std::adjacent_find(owned_entities.begin(), owned_entities.end(),
                         [](const auto &a, const auto &b) {
                           return a.entity.index == b.entity.index;
                         }) != owned_entities.end() ||
      std::adjacent_find(owned_viewers.begin(), owned_viewers.end(),
                         [](const auto &a, const auto &b) {
                           return a.connection == b.connection;
                         }) != owned_viewers.end())
    return {};
  for (auto &viewer : owned_viewers) {
    auto &ids = viewer.subscriptions;
    std::sort(ids.begin(), ids.end(), EntityLess);
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
  }
  return std::make_unique<InterestSnapshot>(std::move(owned_entities), std::move(owned_viewers));
}
namespace {
constexpr std::uint32_t kEntityViewMagic = 0x3156454e; // NEV1
constexpr std::size_t kEntityViewHeader = 40;
EntityViewError ViewSchema(const ReplicationSchema &schema, EntityViewLimits limits) {
  if (limits.maximum_bytes < kEntityViewHeader || limits.maximum_bytes > 65536 ||
      !limits.maximum_entities || limits.maximum_entities > 64 ||
      limits.maximum_history_indices < limits.maximum_entities ||
      limits.maximum_history_indices > 4096)
    return EntityViewError::InvalidLimits;
  switch (WireSchema(schema, {limits.maximum_bytes, limits.maximum_fields})) {
  case DeltaWireError::None:
    return EntityViewError::None;
  case DeltaWireError::Capacity:
    return EntityViewError::Capacity;
  case DeltaWireError::InvalidLimits:
    return EntityViewError::InvalidLimits;
  default:
    return EntityViewError::InvalidSchema;
  }
}
bool ViewRecordSize(const EntityViewRecord &record, EntityViewLimits limits, std::size_t &size) {
  if (!record.entity.IsValid() || record.fields.size() > limits.maximum_fields ||
      record.unknown_fields.size() > limits.maximum_fields - record.fields.size())
    return false;
  size = 28;
  for (const auto *fields : {&record.fields, &record.unknown_fields})
    for (const auto &field : *fields) {
      if (size > limits.maximum_bytes || limits.maximum_bytes - size < 7 ||
          field.payload.size() > limits.maximum_bytes - size - 7)
        return false;
      size += 7 + field.payload.size();
    }
  return true;
}
EntityViewError ViewSnapshot(const ReplicationSchema &schema, std::span<const std::byte> bytes,
                             std::uint64_t frame_id, EntityViewLimits limits) {
  std::size_t offset = 0;
  std::uint32_t magic{}, schema_id{};
  std::uint16_t version{}, count{};
  std::uint64_t hash{}, id{};
  if (!Read(bytes, offset, magic) || magic != kSnapshotMagic || !Read(bytes, offset, schema_id) ||
      !Read(bytes, offset, version) || !Read(bytes, offset, hash) || !Read(bytes, offset, id) ||
      !Read(bytes, offset, count))
    return EntityViewError::Malformed;
  if (schema_id != schema.ID() || version != schema.Version() || hash != schema.Hash())
    return EntityViewError::WrongSchema;
  if (id != frame_id)
    return EntityViewError::Malformed;
  if (count > limits.maximum_fields)
    return EntityViewError::Capacity;
  std::array<std::uint16_t, 256> seen{};
  std::uint16_t previous = 0;
  for (std::size_t i = 0; i < count; ++i) {
    std::uint16_t field{};
    std::uint8_t type{};
    std::uint32_t length{};
    if (!Read(bytes, offset, field) || !field || field <= previous || !Read(bytes, offset, type) ||
        type < 1 || type > 3 || !Read(bytes, offset, length) || length > bytes.size() - offset)
      return EntityViewError::Malformed;
    const auto *known = schema.Find(field);
    if (known && known->wire_type != static_cast<WireType>(type))
      return EntityViewError::Malformed;
    previous = seen[i] = field;
    offset += length;
  }
  for (const auto &field : schema.Fields())
    if (field.compatibility == FieldCompatibility::Required &&
        std::find(seen.begin(), seen.begin() + count, field.id) == seen.begin() + count)
      return EntityViewError::Malformed;
  return offset == bytes.size() ? EntityViewError::None : EntityViewError::Malformed;
}
} // namespace
std::vector<std::byte> EncodeEntityViewFrame(const ReplicationSchema &schema,
                                             const EntityViewFrame &frame,
                                             EntityViewLimits limits) {
  if (ViewSchema(schema, limits) != EntityViewError::None || !frame.epoch || !frame.id ||
      frame.entities.size() > limits.maximum_entities)
    return {};
  std::array<const EntityViewRecord *, 64> records{};
  std::size_t total = kEntityViewHeader;
  for (std::size_t n = 0; n < frame.entities.size(); ++n) {
    const auto &record = frame.entities[n];
    std::size_t size{};
    if (!ViewRecordSize(record, limits, size) || total > limits.maximum_bytes ||
        limits.maximum_bytes - total < 12 || size > limits.maximum_bytes - total - 12)
      return {};
    total += 12 + size;
    records[n] = &record;
  }
  const auto end = records.begin() + frame.entities.size();
  std::sort(records.begin(), end, [](auto a, auto b) { return EntityLess(a->entity, b->entity); });
  for (auto p = records.begin(); p != end; ++p)
    if (p != records.begin() && (*(p - 1))->entity.index == (*p)->entity.index)
      return {};
  std::vector<std::byte> result;
  result.reserve(total);
  Write(result, kEntityViewMagic);
  Write(result, schema.ID());
  Write(result, schema.Version());
  Write(result, schema.Hash());
  Write(result, frame.epoch);
  Write(result, frame.id);
  Write(result, static_cast<std::uint16_t>(frame.entities.size()));
  Write(result, static_cast<std::uint32_t>(total - kEntityViewHeader));
  for (auto p = records.begin(); p != end; ++p) {
    const auto &record = **p;
    const Snapshot snapshot{frame.id, record.fields, record.unknown_fields};
    const auto body = EncodeSnapshot(schema, snapshot);
    if (ViewSnapshot(schema, body, frame.id, limits) != EntityViewError::None)
      return {};
    Write(result, record.entity.index);
    Write(result, record.entity.generation);
    Write(result, static_cast<std::uint32_t>(body.size()));
    result.insert(result.end(), body.begin(), body.end());
  }
  return result;
}
EntityViewError DecodeEntityViewFrame(const ReplicationSchema &schema,
                                      std::span<const std::byte> bytes, EntityViewFrame &output,
                                      EntityViewLimits limits) {
  auto error = ViewSchema(schema, limits);
  if (error != EntityViewError::None)
    return error;
  if (bytes.size() > limits.maximum_bytes)
    return EntityViewError::Capacity;
  std::size_t offset = 0;
  std::uint32_t magic{}, schema_id{}, length{};
  std::uint16_t version{}, count{};
  std::uint64_t hash{}, epoch{}, id{};
  if (!Read(bytes, offset, magic) || magic != kEntityViewMagic || !Read(bytes, offset, schema_id) ||
      !Read(bytes, offset, version) || !Read(bytes, offset, hash) || !Read(bytes, offset, epoch) ||
      !Read(bytes, offset, id) || !epoch || !id || !Read(bytes, offset, count) ||
      !Read(bytes, offset, length) || length != bytes.size() - offset)
    return EntityViewError::Malformed;
  if (schema_id != schema.ID() || version != schema.Version() || hash != schema.Hash())
    return EntityViewError::WrongSchema;
  if (count > limits.maximum_entities)
    return EntityViewError::Capacity;
  struct Part {
    NetworkEntityID entity;
    std::span<const std::byte> body;
  };
  std::array<Part, 64> parts{};
  for (std::size_t i = 0; i < count; ++i) {
    NetworkEntityID entity;
    std::uint32_t size{};
    if (!Read(bytes, offset, entity.index) || !Read(bytes, offset, entity.generation) ||
        !entity.IsValid() || (i && entity.index <= parts[i - 1].entity.index) ||
        !Read(bytes, offset, size) || size > bytes.size() - offset)
      return EntityViewError::Malformed;
    parts[i] = {entity, bytes.subspan(offset, size)};
    offset += size;
    error = ViewSnapshot(schema, parts[i].body, id, limits);
    if (error != EntityViewError::None)
      return error;
  }
  if (offset != bytes.size())
    return EntityViewError::Malformed;
  EntityViewFrame decoded{epoch, id, {}};
  decoded.entities.reserve(count);
  for (std::size_t i = 0; i < count; ++i) {
    Snapshot snapshot;
    if (DecodeSnapshot(schema, parts[i].body, snapshot) != SnapshotError::None)
      return EntityViewError::Malformed;
    decoded.entities.push_back(
        {parts[i].entity, std::move(snapshot.fields), std::move(snapshot.unknown_fields)});
  }
  output = std::move(decoded);
  return EntityViewError::None;
}
EntityViewError BuildEntityViewFrame(const ReplicationSchema &schema, std::uint64_t epoch,
                                     std::uint64_t id, std::span<const EntityViewRecord> world,
                                     const IInterestProvider &provider, ConnectionID connection,
                                     EntityViewFrame &output, EntityViewLimits limits) {
  const auto error = ViewSchema(schema, limits);
  if (error != EntityViewError::None)
    return error;
  if (!epoch || !id || !connection)
    return EntityViewError::Malformed;
  if (world.size() > 4096)
    return EntityViewError::Capacity;
  std::array<const EntityViewRecord *, 4096> records{};
  for (std::size_t i = 0; i < world.size(); ++i) {
    if (!world[i].entity.IsValid())
      return EntityViewError::Malformed;
    records[i] = &world[i];
  }
  const auto end = records.begin() + world.size();
  std::sort(records.begin(), end, [](auto a, auto b) { return EntityLess(a->entity, b->entity); });
  for (auto p = records.begin(); p != end; ++p)
    if (p != records.begin() && (*(p - 1))->entity.index == (*p)->entity.index)
      return EntityViewError::Malformed;
  std::array<const EntityViewRecord *, 64> selected{};
  std::size_t selected_count = 0, cursor = 0, total = kEntityViewHeader;
  bool complete = false;
  for (std::size_t call = 0; call <= 4096 && !complete; ++call) {
    const auto query = provider.Query(connection, cursor, 64);
    if (query.next_cursor < cursor || query.next_cursor > 4096 || query.next_cursor - cursor > 64 ||
        query.entities.size() > query.next_cursor - cursor ||
        (!query.complete && query.next_cursor == cursor))
      return EntityViewError::InvalidInterest;
    for (auto entity : query.entities) {
      if (!entity.IsValid())
        return EntityViewError::InvalidInterest;
      const auto found =
          std::lower_bound(records.begin(), end, entity, [](auto record, auto value) {
            return EntityLess(record->entity, value);
          });
      if (found == end || (*found)->entity != entity ||
          std::any_of(selected.begin(), selected.begin() + selected_count,
                      [&](auto p) { return p->entity.index == entity.index; }))
        return EntityViewError::InvalidInterest;
      if (selected_count >= limits.maximum_entities)
        return EntityViewError::Capacity;
      std::size_t size{};
      if (!ViewRecordSize(**found, limits, size) || total > limits.maximum_bytes ||
          limits.maximum_bytes - total < 12 || size > limits.maximum_bytes - total - 12)
        return EntityViewError::Capacity;
      total += 12 + size;
      selected[selected_count++] = *found;
    }
    cursor = query.next_cursor;
    complete = query.complete;
  }
  if (!complete)
    return EntityViewError::InvalidInterest;
  EntityViewFrame candidate{epoch, id, {}};
  candidate.entities.reserve(selected_count);
  for (std::size_t i = 0; i < selected_count; ++i)
    candidate.entities.push_back(*selected[i]);
  const auto wire = EncodeEntityViewFrame(schema, candidate, limits);
  if (wire.empty())
    return EntityViewError::Malformed;
  return DecodeEntityViewFrame(schema, wire, output, limits);
}
struct EntityViewReceiver::Implementation final {
  ReplicationSchema schema;
  EntityViewLimits limits;
  EntityViewFrame current;
  std::vector<NetworkEntityID> history;
};
EntityViewReceiver::EntityViewReceiver(const ReplicationSchema &schema, std::uint64_t epoch,
                                       EntityViewLimits limits) {
  if (!epoch || ViewSchema(schema, limits) != EntityViewError::None ||
      std::ranges::any_of(schema.Fields(),
                          [](const auto &field) { return field.name.size() > 64; }))
    throw std::invalid_argument("invalid entity view receiver configuration");
  implementation_ =
      std::make_unique<Implementation>(Implementation{schema, limits, {epoch, 0, {}}, {}});
}
EntityViewReceiver::~EntityViewReceiver() = default;
EntityViewChanges EntityViewReceiver::Apply(std::span<const std::byte> bytes) {
  auto &state = *implementation_;
  EntityViewFrame candidate;
  const auto error = DecodeEntityViewFrame(state.schema, bytes, candidate, state.limits);
  if (error != EntityViewError::None)
    return {error, {}, {}, {}};
  if (candidate.epoch != state.current.epoch)
    return {EntityViewError::EpochMismatch, {}, {}, {}};
  if (candidate.id <= state.current.id)
    return {EntityViewError::StaleFrame, {}, {}, {}};
  auto history = state.history;
  for (const auto &record : candidate.entities) {
    const auto found = std::lower_bound(history.begin(), history.end(), record.entity.index,
                                        [](auto value, auto index) { return value.index < index; });
    if (found != history.end() && found->index == record.entity.index) {
      if (record.entity.generation < found->generation)
        return {EntityViewError::StaleEntity, {}, {}, {}};
      found->generation = record.entity.generation;
    } else {
      if (history.size() >= state.limits.maximum_history_indices)
        return {EntityViewError::Capacity, {}, {}, {}};
      history.insert(found, record.entity);
    }
  }
  EntityViewChanges changes;
  auto before = state.current.entities.begin(), after = candidate.entities.begin();
  while (before != state.current.entities.end() || after != candidate.entities.end()) {
    if (after == candidate.entities.end() ||
        (before != state.current.entities.end() && before->entity.index < after->entity.index))
      changes.departed.push_back((before++)->entity);
    else if (before == state.current.entities.end() || after->entity.index < before->entity.index)
      changes.spawned.push_back((after++)->entity);
    else {
      if (before->entity != after->entity) {
        changes.departed.push_back(before->entity);
        changes.spawned.push_back(after->entity);
      } else if (before->fields != after->fields || before->unknown_fields != after->unknown_fields)
        changes.updated.push_back(after->entity);
      ++before;
      ++after;
    }
  }
  state.history = std::move(history);
  state.current = std::move(candidate);
  return changes;
}
bool EntityViewReceiver::ResetEpoch(std::uint64_t epoch) noexcept {
  auto &state = *implementation_;
  if (epoch <= state.current.epoch)
    return false;
  state.current = {epoch, 0, {}};
  state.history.clear();
  return true;
}
const EntityViewFrame &EntityViewReceiver::Current() const noexcept {
  return implementation_->current;
}
std::size_t EntityViewReceiver::HistoryIndices() const noexcept {
  return implementation_->history.size();
}
ReplicationSchema EntityViewSnapshotSchema() {
  std::vector<ReplicationField> fields;
  fields.reserve(65);
  for (std::uint16_t id = 1; id <= 64; ++id)
    fields.push_back({id, WireType::Bytes, FieldCompatibility::Optional, {}, "entity"});
  fields.push_back({65, WireType::Bytes, FieldCompatibility::Required, {}, "view"});
  return {0x31535645, 1, std::move(fields)};
}
EntityViewError EncodeEntityViewSnapshot(const ReplicationSchema &schema,
                                         const EntityViewFrame &view, Snapshot &output,
                                         EntityViewLimits limits) {
  const auto validation = ViewSchema(schema, limits);
  if (validation != EntityViewError::None)
    return validation;
  if (!view.epoch || !view.id)
    return EntityViewError::Malformed;
  if (view.entities.size() > limits.maximum_entities)
    return EntityViewError::Capacity;
  std::size_t total = kEntityViewHeader;
  for (const auto &record : view.entities) {
    std::size_t bytes{};
    if (!ViewRecordSize(record, limits, bytes) || total > limits.maximum_bytes ||
        limits.maximum_bytes - total < 12 || bytes > limits.maximum_bytes - total - 12)
      return EntityViewError::Capacity;
    total += 12 + bytes;
  }
  const auto wire = EncodeEntityViewFrame(schema, view, limits);
  if (wire.empty())
    return EntityViewError::Malformed;
  EntityViewFrame canonical;
  const auto error = DecodeEntityViewFrame(schema, wire, canonical, limits);
  if (error != EntityViewError::None)
    return error;
  Snapshot converted{view.id, {}, {}};
  converted.fields.reserve(canonical.entities.size() + 1);
  for (const auto &record : canonical.entities) {
    const auto body = EncodeSnapshot(schema, {0, record.fields, record.unknown_fields});
    std::vector<std::byte> payload;
    payload.reserve(8 + body.size());
    Write(payload, record.entity.index);
    Write(payload, record.entity.generation);
    payload.insert(payload.end(), body.begin(), body.end());
    converted.fields.push_back({static_cast<std::uint16_t>(converted.fields.size() + 1),
                                WireType::Bytes, std::move(payload)});
  }
  std::vector<std::byte> metadata;
  metadata.reserve(28);
  Write(metadata, std::uint32_t{0x31535645});
  Write(metadata, schema.ID());
  Write(metadata, schema.Version());
  Write(metadata, schema.Hash());
  Write(metadata, view.epoch);
  Write(metadata, static_cast<std::uint16_t>(canonical.entities.size()));
  converted.fields.push_back({65, WireType::Bytes, std::move(metadata)});
  const auto outer = EntityViewSnapshotSchema();
  if (EncodeDeltaPacket(outer, EncodeDelta(outer, converted, nullptr), {limits.maximum_bytes, 65})
          .empty())
    return EntityViewError::Capacity;
  static_assert(std::is_nothrow_move_assignable_v<Snapshot>);
  output = std::move(converted);
  return EntityViewError::None;
}
EntityViewError DecodeEntityViewSnapshot(const ReplicationSchema &schema, const Snapshot &snapshot,
                                         EntityViewFrame &output, EntityViewLimits limits) {
  const auto validation = ViewSchema(schema, limits);
  if (validation != EntityViewError::None)
    return validation;
  if (!snapshot.id || snapshot.fields.empty() || snapshot.fields.size() > 65 ||
      !snapshot.unknown_fields.empty())
    return EntityViewError::Malformed;
  std::array<const SnapshotField *, 65> fields{};
  std::size_t full_bytes = DeltaWireHeaderBytes + 5 + 28; // NDP1/full NDLT/PRSN headers.
  for (const auto &field : snapshot.fields) {
    if (!field.id || field.id > 65 || fields[field.id - 1] || field.wire_type != WireType::Bytes)
      return EntityViewError::Malformed;
    if (full_bytes > limits.maximum_bytes || limits.maximum_bytes - full_bytes < 7 ||
        field.payload.size() > limits.maximum_bytes - full_bytes - 7)
      return EntityViewError::Capacity;
    full_bytes += 7 + field.payload.size();
    fields[field.id - 1] = &field;
  }
  if (!fields[64] || fields[64]->payload.size() != 28)
    return EntityViewError::Malformed;
  const auto &metadata = fields[64]->payload;
  std::size_t offset = 0;
  std::uint32_t magic{}, inner_id{};
  std::uint16_t version{}, count{};
  std::uint64_t hash{}, epoch{};
  if (!Read(metadata, offset, magic) || magic != 0x31535645 || !Read(metadata, offset, inner_id) ||
      !Read(metadata, offset, version) || !Read(metadata, offset, hash) ||
      !Read(metadata, offset, epoch) || !Read(metadata, offset, count) || !epoch)
    return EntityViewError::Malformed;
  if (inner_id != schema.ID() || version != schema.Version() || hash != schema.Hash())
    return EntityViewError::WrongSchema;
  if (count > limits.maximum_entities)
    return EntityViewError::Capacity;
  if (snapshot.fields.size() != std::size_t(count) + 1)
    return EntityViewError::Malformed;
  std::array<NetworkEntityID, 64> entities{};
  std::array<std::span<const std::byte>, 64> bodies{};
  std::size_t view_bytes = kEntityViewHeader;
  for (std::size_t i = 0; i < count; ++i) {
    if (!fields[i])
      return EntityViewError::Malformed;
    const std::span<const std::byte> payload = fields[i]->payload;
    offset = 0;
    auto &entity = entities[i];
    if (!Read(payload, offset, entity.index) || !Read(payload, offset, entity.generation) ||
        !entity.IsValid() || (i && entity.index <= entities[i - 1].index))
      return EntityViewError::Malformed;
    bodies[i] = payload.subspan(offset);
    const auto error = ViewSnapshot(schema, bodies[i], 0, limits);
    if (error != EntityViewError::None)
      return error;
    if (view_bytes > limits.maximum_bytes || limits.maximum_bytes - view_bytes < 12 ||
        bodies[i].size() > limits.maximum_bytes - view_bytes - 12)
      return EntityViewError::Capacity;
    view_bytes += 12 + bodies[i].size();
  }
  // All outer/inner structure is validated above before allocating copied decoded payloads.
  std::vector<std::byte> wire;
  wire.reserve(view_bytes);
  Write(wire, kEntityViewMagic);
  Write(wire, schema.ID());
  Write(wire, schema.Version());
  Write(wire, schema.Hash());
  Write(wire, epoch);
  Write(wire, snapshot.id);
  Write(wire, count);
  Write(wire, static_cast<std::uint32_t>(view_bytes - kEntityViewHeader));
  for (std::size_t i = 0; i < count; ++i) {
    Write(wire, entities[i].index);
    Write(wire, entities[i].generation);
    Write(wire, static_cast<std::uint32_t>(bodies[i].size()));
    const auto start = wire.size();
    wire.insert(wire.end(), bodies[i].begin(), bodies[i].end());
    // PRSN schema header is18 bytes; replace only its zero snapshot ID with the current frame.
    for (unsigned byte = 0; byte < 8; ++byte)
      wire[start + 18 + byte] = static_cast<std::byte>((snapshot.id >> (8 * byte)) & 255U);
  }
  return DecodeEntityViewFrame(schema, wire, output, limits);
}
namespace {
EntityViewPolicyResult PolicyFrame(const ReplicationSchema &schema, const EntityViewFrame &view,
                                   EntityViewFrame &output, EntityViewLimits limits) {
  using Error = EntityViewPolicyError;
  if (view.entities.size() > limits.maximum_entities)
    return {Error::ViewRejected, EntityViewError::Capacity};
  std::size_t total = kEntityViewHeader;
  for (const auto &record : view.entities) {
    if (record.fields.size() > limits.maximum_fields ||
        record.unknown_fields.size() > limits.maximum_fields - record.fields.size())
      return {Error::ViewRejected, EntityViewError::Capacity};
    for (const auto *fields : {&record.fields, &record.unknown_fields})
      for (const auto &field : *fields)
        if (!schema.Find(field.id))
          return {Error::UnknownField};
    std::size_t bytes{};
    if (!ViewRecordSize(record, limits, bytes) || total > limits.maximum_bytes ||
        limits.maximum_bytes - total < 12 || bytes > limits.maximum_bytes - total - 12)
      return {Error::ViewRejected, EntityViewError::Capacity};
    total += 12 + bytes;
  }
  const auto wire = EncodeEntityViewFrame(schema, view, limits);
  if (wire.empty())
    return {Error::ViewRejected, EntityViewError::Malformed};
  const auto error = DecodeEntityViewFrame(schema, wire, output, limits);
  return {error == EntityViewError::None ? Error::None : Error::ViewRejected, error};
}
bool PolicyOwnership(std::span<const EntityViewOwnership> owners, const EntityViewFrame &view,
                     std::vector<EntityViewOwnership> &output) {
  if (owners.size() != view.entities.size() || owners.size() > 64)
    return false;
  std::array<const EntityViewOwnership *, 64> ordered{};
  for (std::size_t i = 0; i < owners.size(); ++i) {
    if (!owners[i].entity.IsValid())
      return false;
    ordered[i] = &owners[i];
  }
  std::sort(ordered.begin(), ordered.begin() + owners.size(),
            [](auto a, auto b) { return EntityLess(a->entity, b->entity); });
  for (std::size_t i = 0; i < owners.size(); ++i)
    if (ordered[i]->entity != view.entities[i].entity)
      return false;
  output.reserve(owners.size());
  for (std::size_t i = 0; i < owners.size(); ++i)
    output.push_back(*ordered[i]);
  return true;
}
const SnapshotField *PolicyField(const EntityViewRecord &record, std::uint16_t id) {
  const auto found =
      std::lower_bound(record.fields.begin(), record.fields.end(), id,
                       [](const auto &field, auto value) { return field.id < value; });
  return found != record.fields.end() && found->id == id ? &*found : nullptr;
}
} // namespace
EntityViewPolicyResult BuildPeerEntityView(const ReplicationSchema &schema,
                                           const EntityViewFrame &source,
                                           std::span<const EntityViewOwnership> ownership,
                                           std::span<const EntityViewFieldPolicy> policies,
                                           ConnectionID viewer, std::uint64_t acknowledged_frame,
                                           const PeerEntityView *confirmed, PeerEntityView &output,
                                           EntityViewLimits limits) {
  using Error = EntityViewPolicyError;
  const auto validation = ViewSchema(schema, limits);
  if (validation != EntityViewError::None)
    return {Error::ViewRejected, validation};
  if (!viewer)
    return {Error::InvalidPeer};
  if (policies.size() != schema.Fields().size() || policies.size() > 256)
    return {Error::InvalidPolicy};
  std::array<const EntityViewFieldPolicy *, 256> rules{};
  for (const auto &policy : policies) {
    const auto *field = schema.Find(policy.field);
    if (!field || (policy.owner_only && field->compatibility == FieldCompatibility::Required))
      return {Error::InvalidPolicy};
    const auto index = static_cast<std::size_t>(field - schema.Fields().data());
    if (rules[index])
      return {Error::InvalidPolicy};
    rules[index] = &policy;
  }
  std::uint64_t fingerprint = 14695981039346656037ull;
  HashValue(fingerprint, std::uint32_t{0x3150464e}); // NFP1 policy-cache identity.
  HashValue(fingerprint, schema.ID());
  HashValue(fingerprint, schema.Version());
  HashValue(fingerprint, schema.Hash());
  for (std::size_t i = 0; i < schema.Fields().size(); ++i) {
    HashValue(fingerprint, schema.Fields()[i].id);
    HashByte(fingerprint,
             static_cast<std::uint8_t>(static_cast<unsigned>(rules[i]->owner_only) |
                                       (static_cast<unsigned>(rules[i]->initial_only) << 1U)));
  }
  PeerEntityView candidate;
  candidate.viewer = viewer;
  candidate.policy_hash = fingerprint;
  EntityViewFrame current, previous;
  const auto current_error = PolicyFrame(schema, source, current, limits);
  if (current_error.error != Error::None)
    return current_error;
  if (!PolicyOwnership(ownership, current, candidate.ownership))
    return {Error::InvalidOwnership};
  std::vector<EntityViewOwnership> previous_owners;
  if ((!acknowledged_frame && confirmed) || (acknowledged_frame && !confirmed))
    return {Error::InvalidBaseline};
  if (confirmed) {
    if (confirmed->viewer != viewer || confirmed->policy_hash != fingerprint ||
        confirmed->view.epoch != current.epoch || confirmed->view.id != acknowledged_frame ||
        acknowledged_frame >= current.id)
      return {Error::InvalidBaseline};
    const auto error = PolicyFrame(schema, confirmed->view, previous, limits);
    if (error.error != Error::None ||
        !PolicyOwnership(confirmed->ownership, previous, previous_owners))
      return {Error::InvalidBaseline, error.view_error};
  }
  candidate.view = {current.epoch, current.id, {}};
  candidate.view.entities.reserve(current.entities.size());
  for (std::size_t entity = 0; entity < current.entities.size(); ++entity) {
    const auto &record = current.entities[entity];
    const auto prior =
        std::lower_bound(previous.entities.begin(), previous.entities.end(), record.entity,
                         [](const auto &value, auto id) { return EntityLess(value.entity, id); });
    const bool same = prior != previous.entities.end() && prior->entity == record.entity;
    const bool owned_before =
        same &&
        previous_owners[static_cast<std::size_t>(prior - previous.entities.begin())].owner ==
            viewer;
    const bool owned_now = candidate.ownership[entity].owner == viewer;
    EntityViewRecord filtered{record.entity, {}, {}};
    filtered.fields.reserve(schema.Fields().size());
    for (std::size_t field = 0; field < schema.Fields().size(); ++field) {
      const auto &rule = *rules[field];
      if (rule.owner_only && !owned_now)
        continue;
      const bool frozen = rule.initial_only && same && (!rule.owner_only || owned_before);
      if (const auto *value = PolicyField(frozen ? *prior : record, schema.Fields()[field].id))
        filtered.fields.push_back(*value);
    }
    candidate.view.entities.push_back(std::move(filtered));
  }
  EntityViewFrame canonical;
  const auto result = PolicyFrame(schema, candidate.view, canonical, limits);
  if (result.error != Error::None)
    return result;
  candidate.view = std::move(canonical);
  static_assert(std::is_nothrow_move_assignable_v<PeerEntityView>);
  output = std::move(candidate);
  return {};
}
namespace {
const ReplicationField *QuantizedDefinition(const ReplicationSchema &schema, std::uint16_t id) {
  const auto *field = schema.Find(id);
  if (!field || !field->quantization ||
      (field->wire_type != WireType::Unsigned && field->wire_type != WireType::Signed))
    return nullptr;
  const auto &q = *field->quantization;
  if (!q.bits || q.bits > 63 || q.minimum > q.maximum ||
      (field->wire_type == WireType::Unsigned && q.minimum < 0))
    return nullptr;
  return field;
}
// Exact nearest(a*b/divisor), a<=divisor. Quotient<=b; remainder always<divisor.
// Each bit doubles the partial product then adds a; subtraction avoids all carry overflow,
// including divisor=UINT64_MAX. No floating point or platform-specific wide integers.
std::uint64_t QuantizedScale(std::uint64_t a, std::uint64_t b, std::uint64_t divisor) {
  if (!a || !b)
    return 0;
  if (a == divisor)
    return b;
  std::uint64_t quotient = 0, remainder = 0;
  for (unsigned bit = 64; bit-- > 0;) {
    std::uint64_t carry = 0;
    if (remainder >= divisor - remainder) {
      remainder -= divisor - remainder;
      carry = 1;
    } else
      remainder += remainder;
    if ((b >> bit) & 1U) {
      if (remainder >= divisor - a) {
        remainder -= divisor - a;
        ++carry;
      } else
        remainder += a;
    }
    quotient = quotient * 2 + carry;
  }
  return quotient + (remainder >= divisor - remainder);
}
} // namespace
QuantizedFieldError EncodeQuantizedField(const ReplicationSchema &schema, std::uint16_t id,
                                         std::int64_t value, SnapshotField &output) {
  if (!schema.IsValid())
    return QuantizedFieldError::InvalidSchema;
  const auto *field = QuantizedDefinition(schema, id);
  if (!field)
    return QuantizedFieldError::InvalidField;
  const auto &q = *field->quantization;
  if (value < q.minimum || value > q.maximum)
    return QuantizedFieldError::OutOfRange;
  const auto span = static_cast<std::uint64_t>(q.maximum) - static_cast<std::uint64_t>(q.minimum);
  const auto delta = static_cast<std::uint64_t>(value) - static_cast<std::uint64_t>(q.minimum);
  const auto levels = (std::uint64_t{1} << q.bits) - 1;
  const auto code = span ? QuantizedScale(delta, levels, span) : 0;
  SnapshotField encoded{id, field->wire_type, {}};
  encoded.payload.resize((q.bits + 7) / 8);
  for (std::size_t i = 0; i < encoded.payload.size(); ++i)
    encoded.payload[i] = static_cast<std::byte>((code >> (8 * i)) & 255U);
  static_assert(std::is_nothrow_move_assignable_v<SnapshotField>);
  output = std::move(encoded);
  return QuantizedFieldError::None;
}
QuantizedFieldError DecodeQuantizedField(const ReplicationSchema &schema,
                                         const SnapshotField &input, std::int64_t &output) {
  if (!schema.IsValid())
    return QuantizedFieldError::InvalidSchema;
  const auto *field = QuantizedDefinition(schema, input.id);
  if (!field)
    return QuantizedFieldError::InvalidField;
  const auto &q = *field->quantization;
  if (input.wire_type != field->wire_type || input.payload.size() != (q.bits + 7U) / 8U)
    return QuantizedFieldError::Malformed;
  std::uint64_t code = 0;
  for (std::size_t i = 0; i < input.payload.size(); ++i)
    code |= std::uint64_t(std::to_integer<unsigned>(input.payload[i])) << (8 * i);
  const auto levels = (std::uint64_t{1} << q.bits) - 1;
  const auto span = static_cast<std::uint64_t>(q.maximum) - static_cast<std::uint64_t>(q.minimum);
  if (code > levels || (!span && code))
    return QuantizedFieldError::Malformed;
  const auto delta = span ? QuantizedScale(code, span, levels) : 0;
  // The first form cannot overflow the ordered interval. Large unsigned offsets imply
  // a negative minimum; the remaining distance from maximum then fits positive int64.
  const auto decoded = delta <= static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())
                           ? q.minimum + static_cast<std::int64_t>(delta)
                           : q.maximum - static_cast<std::int64_t>(span - delta);
  output = decoded;
  return QuantizedFieldError::None;
}
namespace {
// 1280 fixed bits cover the largest admitted exact binary64 source denominator (2^1074),
// endpoint span (2^54), code product (2^53), and every 64-bit division trial (<2^1192).
// Bounds are checked before this internal arithmetic. All operations are allocation-free.
struct FloatWide final {
  std::array<std::uint64_t, 20> words{};
  explicit FloatWide(std::uint64_t value = 0) noexcept { words[0] = value; }
  int Compare(const FloatWide &other) const noexcept {
    for (std::size_t n = words.size(); n-- > 0;)
      if (words[n] != other.words[n])
        return words[n] < other.words[n] ? -1 : 1;
    return 0;
  }
  unsigned Bits() const noexcept {
    for (std::size_t n = words.size(); n-- > 0;)
      if (words[n])
        return static_cast<unsigned>(64 * n + std::bit_width(words[n]));
    return 0;
  }
  FloatWide Shift(unsigned bits) const noexcept {
    FloatWide result;
    const auto whole = bits / 64, part = bits % 64;
    for (std::size_t n = 0; n < words.size(); ++n)
      if (n + whole < words.size()) {
        result.words[n + whole] |= words[n] << part;
        if (part && n + whole + 1 < words.size())
          result.words[n + whole + 1] |= words[n] >> (64 - part);
      }
    return result;
  }
  FloatWide Add(const FloatWide &other) const noexcept {
    FloatWide result;
    std::uint64_t carry = 0;
    for (std::size_t n = 0; n < words.size(); ++n) {
      const auto first = words[n] + other.words[n];
      const auto second = first + carry;
      carry = (first < words[n]) || (second < first);
      result.words[n] = second;
    }
    return result;
  }
  FloatWide Subtract(const FloatWide &other) const noexcept {
    FloatWide result;
    std::uint64_t borrow = 0;
    for (std::size_t n = 0; n < words.size(); ++n) {
      const auto first = words[n] - other.words[n];
      const auto second = first - borrow;
      borrow = (words[n] < other.words[n]) || (first < borrow);
      result.words[n] = second;
    }
    return result;
  }
  FloatWide Multiply(std::uint64_t factor) const noexcept {
    FloatWide result;
    for (unsigned n = 0; n < 64; ++n)
      if ((factor >> n) & 1U)
        result = result.Add(Shift(n));
    return result;
  }
};
std::uint64_t FloatDivideRounded(FloatWide numerator, const FloatWide &denominator,
                                 bool even) noexcept {
  std::uint64_t quotient = 0;
  for (unsigned n = 64; n-- > 0;) {
    const auto part = denominator.Shift(n);
    if (numerator.Compare(part) >= 0) {
      numerator = numerator.Subtract(part);
      quotient |= std::uint64_t{1} << n;
    }
  }
  const auto half = numerator.Compare(denominator.Subtract(numerator));
  return quotient + (half > 0 || (half == 0 && (!even || (quotient & 1U))));
}
template <class T> struct FloatFormat final {
  using Word = std::conditional_t<std::is_same_v<T, float>, std::uint32_t, std::uint64_t>;
  static constexpr unsigned Fraction = std::is_same_v<T, float> ? 23 : 52, Precision = Fraction + 1;
  static constexpr int Bias = std::is_same_v<T, float> ? 127 : 1023;
  static constexpr Word Sign = Word{1} << (sizeof(Word) * 8 - 1),
                        Mantissa = (Word{1} << Fraction) - 1;
  static constexpr Word Exponent =
      std::is_same_v<T, float> ? Word{0x7f800000U} : static_cast<Word>(0x7ff0000000000000ULL);
  static_assert(std::is_same_v<T, float> || std::is_same_v<T, double>);
  static_assert(sizeof(T) == sizeof(Word) && std::numeric_limits<T>::is_iec559 &&
                std::numeric_limits<T>::radix == 2 && std::numeric_limits<T>::digits == Precision &&
                std::numeric_limits<T>::max_exponent == Bias + 1);
  static bool Valid(const FloatingQuantization &q) noexcept {
    constexpr auto limit = std::int64_t{1} << Precision;
    return q.bits && q.bits <= Precision && q.minimum <= q.maximum && q.minimum >= -limit &&
           q.maximum <= limit;
  }
  static Word Integer(std::int64_t value) noexcept {
    if (!value)
      return 0;
    const bool negative = value < 0;
    const auto magnitude = static_cast<std::uint64_t>(negative ? -value : value);
    const auto power = static_cast<unsigned>(std::bit_width(magnitude) - 1);
    const auto significand =
        power > Fraction ? magnitude >> (power - Fraction) : magnitude << (Fraction - power);
    return (negative ? Sign : 0) | (static_cast<Word>(power + Bias) << Fraction) |
           (static_cast<Word>(significand) & Mantissa);
  }
  static Word Ordered(Word bits) noexcept {
    return bits & Sign ? static_cast<Word>(~bits) : static_cast<Word>(bits ^ Sign);
  }
  static bool Code(const T &value, const FloatingQuantization &q, std::uint64_t &output) noexcept {
    auto bits = std::bit_cast<Word>(value);
    if ((bits & Exponent) == Exponent)
      return false;
    if (!(bits & ~Sign))
      bits = 0; // Both source zero signs denote the same quantized number.
    if (Ordered(bits) < Ordered(Integer(q.minimum)) || Ordered(bits) > Ordered(Integer(q.maximum)))
      return false;
    if (q.minimum == q.maximum) {
      output = 0;
      return true;
    }
    const auto raw_exponent = static_cast<int>((bits & Exponent) >> Fraction);
    const auto mantissa = static_cast<std::uint64_t>(bits & Mantissa) |
                          (raw_exponent ? (std::uint64_t{1} << Fraction) : 0);
    const int exponent =
        (raw_exponent ? raw_exponent - Bias : 1 - Bias) - static_cast<int>(Fraction);
    const auto shift = static_cast<unsigned>(std::max(0, -exponent));
    const auto absolute = FloatWide(mantissa).Shift(static_cast<unsigned>(std::max(0, exponent)));
    FloatWide distance;
    if (q.minimum < 0) {
      const auto minimum = FloatWide(static_cast<std::uint64_t>(-q.minimum)).Shift(shift);
      distance = (bits & Sign) ? minimum.Subtract(absolute) : minimum.Add(absolute);
    } else
      distance = absolute.Subtract(FloatWide(static_cast<std::uint64_t>(q.minimum)).Shift(shift));
    const auto span = static_cast<std::uint64_t>(q.maximum) - static_cast<std::uint64_t>(q.minimum);
    const auto levels = (std::uint64_t{1} << q.bits) - 1;
    output = FloatDivideRounded(distance.Multiply(levels), FloatWide(span).Shift(shift), false);
    return true;
  }
  static Word Reconstruct(std::uint64_t code, const FloatingQuantization &q) noexcept {
    if (q.minimum == q.maximum)
      return Integer(q.minimum);
    const auto levels = (std::uint64_t{1} << q.bits) - 1;
    const auto span = static_cast<std::uint64_t>(q.maximum) - static_cast<std::uint64_t>(q.minimum);
    auto numerator = FloatWide(code).Multiply(span);
    bool negative = false;
    if (q.minimum < 0) {
      const auto minimum = FloatWide(static_cast<std::uint64_t>(-q.minimum)).Multiply(levels);
      negative = numerator.Compare(minimum) < 0;
      numerator = negative ? minimum.Subtract(numerator) : numerator.Subtract(minimum);
    } else
      numerator = numerator.Add(FloatWide(static_cast<std::uint64_t>(q.minimum)).Multiply(levels));
    if (!numerator.Bits())
      return 0;
    auto denominator = FloatWide(levels);
    int power = static_cast<int>(numerator.Bits()) - static_cast<int>(denominator.Bits());
    if (power >= 0) {
      if (numerator.Compare(denominator.Shift(static_cast<unsigned>(power))) < 0)
        --power;
    } else if (numerator.Shift(static_cast<unsigned>(-power)).Compare(denominator) < 0)
      --power;
    const auto shift = static_cast<int>(Fraction) - power;
    if (shift >= 0)
      numerator = numerator.Shift(static_cast<unsigned>(shift));
    else
      denominator = denominator.Shift(static_cast<unsigned>(-shift));
    auto significand = FloatDivideRounded(numerator, denominator, true);
    if (significand == (std::uint64_t{1} << Precision)) {
      significand >>= 1;
      ++power;
    }
    // Integer endpoints/code widths bound every nonzero result to [2^-53,2^53], hence normal.
    return (negative ? Sign : 0) | (static_cast<Word>(power + Bias) << Fraction) |
           (static_cast<Word>(significand) & Mantissa);
  }
};
template <class T>
using FloatComponent = std::conditional_t<std::is_same_v<T, std::array<float, 3>>, float, T>;
template <class T>
constexpr unsigned FloatComponents = std::is_same_v<T, std::array<float, 3>> ? 3 : 1;
template <class T> const FloatComponent<T> &FloatAt(const T &v, unsigned n) noexcept {
  if constexpr (FloatComponents<T> == 3)
    return v[n];
  else {
    (void)n;
    return v;
  }
}
template <class T> FloatComponent<T> &FloatAt(T &v, unsigned n) noexcept {
  if constexpr (FloatComponents<T> == 3)
    return v[n];
  else {
    (void)n;
    return v;
  }
}
template <class T>
QuantizedFieldError
PrepareFloatCodes(const ReplicationSchema &schema, std::uint16_t id, const FloatingQuantization &q,
                  const T &value, std::array<std::uint64_t, FloatComponents<T>> &codes) noexcept {
  using Format = FloatFormat<FloatComponent<T>>;
  if (!schema.IsValid() || !Format::Valid(q))
    return QuantizedFieldError::InvalidSchema;
  const auto *field = schema.Find(id);
  if (!field || field->wire_type != WireType::Bytes)
    return QuantizedFieldError::InvalidField;
  for (unsigned n = 0; n < codes.size(); ++n)
    if (!Format::Code(FloatAt<T>(value, n), q, codes[n]))
      return QuantizedFieldError::OutOfRange;
  return QuantizedFieldError::None;
}
template <class T>
QuantizedFieldError EncodeFloatField(const ReplicationSchema &schema, std::uint16_t id,
                                     const FloatingQuantization &q, const T &value,
                                     SnapshotField &output) {
  std::array<std::uint64_t, FloatComponents<T>> codes{};
  if (const auto result = PrepareFloatCodes(schema, id, q, value, codes);
      result != QuantizedFieldError::None)
    return result;
  const auto bytes = (q.bits + 7U) / 8U;
  SnapshotField staged{id, WireType::Bytes, std::vector<std::byte>(bytes * codes.size())};
  for (unsigned n = 0; n < codes.size(); ++n)
    for (unsigned b = 0; b < bytes; ++b)
      staged.payload[n * bytes + b] = static_cast<std::byte>((codes[n] >> (8 * b)) & 255U);
  static_assert(std::is_nothrow_move_assignable_v<SnapshotField>);
  output = std::move(staged);
  return QuantizedFieldError::None;
}
template <class T>
QuantizedFieldError DecodeFloatField(const ReplicationSchema &schema, const SnapshotField &field,
                                     const FloatingQuantization &q, T &output) noexcept {
  using Format = FloatFormat<FloatComponent<T>>;
  if (!schema.IsValid() || !Format::Valid(q))
    return QuantizedFieldError::InvalidSchema;
  const auto *definition = schema.Find(field.id);
  if (!definition || definition->wire_type != WireType::Bytes)
    return QuantizedFieldError::InvalidField;
  const auto bytes = (q.bits + 7U) / 8U;
  const auto levels = (std::uint64_t{1} << q.bits) - 1;
  if (field.wire_type != WireType::Bytes || field.payload.size() != bytes * FloatComponents<T>)
    return QuantizedFieldError::Malformed;
  T staged{};
  for (unsigned n = 0; n < FloatComponents<T>; ++n) {
    std::uint64_t code = 0;
    for (unsigned b = 0; b < bytes; ++b)
      code |= std::to_integer<std::uint64_t>(field.payload[n * bytes + b]) << (8 * b);
    if (code > levels || (q.minimum == q.maximum && code))
      return QuantizedFieldError::Malformed;
    FloatAt<T>(staged, n) = std::bit_cast<FloatComponent<T>>(Format::Reconstruct(code, q));
  }
  static_assert(std::is_nothrow_copy_assignable_v<T>);
  output = staged;
  return QuantizedFieldError::None;
}
} // namespace
QuantizedFieldError ValidateFloatingQuantizedField(const ReplicationSchema &s, std::uint16_t id,
                                                   const FloatingQuantization &q,
                                                   const float &v) noexcept {
  std::array<std::uint64_t, 1> codes{};
  return PrepareFloatCodes(s, id, q, v, codes);
}
QuantizedFieldError ValidateFloatingQuantizedField(const ReplicationSchema &s, std::uint16_t id,
                                                   const FloatingQuantization &q,
                                                   const double &v) noexcept {
  std::array<std::uint64_t, 1> codes{};
  return PrepareFloatCodes(s, id, q, v, codes);
}
QuantizedFieldError ValidateFloatingQuantizedField(const ReplicationSchema &s, std::uint16_t id,
                                                   const FloatingQuantization &q,
                                                   const std::array<float, 3> &v) noexcept {
  std::array<std::uint64_t, 3> codes{};
  return PrepareFloatCodes(s, id, q, v, codes);
}
QuantizedFieldError EncodeFloatingQuantizedField(const ReplicationSchema &s, std::uint16_t id,
                                                 const FloatingQuantization &q, const float &v,
                                                 SnapshotField &out) {
  return EncodeFloatField(s, id, q, v, out);
}
QuantizedFieldError EncodeFloatingQuantizedField(const ReplicationSchema &s, std::uint16_t id,
                                                 const FloatingQuantization &q, const double &v,
                                                 SnapshotField &out) {
  return EncodeFloatField(s, id, q, v, out);
}
QuantizedFieldError EncodeFloatingQuantizedField(const ReplicationSchema &s, std::uint16_t id,
                                                 const FloatingQuantization &q,
                                                 const std::array<float, 3> &v,
                                                 SnapshotField &out) {
  return EncodeFloatField(s, id, q, v, out);
}
QuantizedFieldError DecodeFloatingQuantizedField(const ReplicationSchema &s, const SnapshotField &f,
                                                 const FloatingQuantization &q, float &out) {
  return DecodeFloatField(s, f, q, out);
}
QuantizedFieldError DecodeFloatingQuantizedField(const ReplicationSchema &s, const SnapshotField &f,
                                                 const FloatingQuantization &q, double &out) {
  return DecodeFloatField(s, f, q, out);
}
QuantizedFieldError DecodeFloatingQuantizedField(const ReplicationSchema &s, const SnapshotField &f,
                                                 const FloatingQuantization &q,
                                                 std::array<float, 3> &out) {
  return DecodeFloatField(s, f, q, out);
}
} // namespace nexora::network
