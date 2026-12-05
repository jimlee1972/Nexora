#include "Nexora/Network/InterestSnapshot.h"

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
} // namespace nexora::network
