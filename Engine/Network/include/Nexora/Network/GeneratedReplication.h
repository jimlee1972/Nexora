#pragma once
#include "Nexora/Network/EntityViewPolicy.h"
#include "Nexora/Network/QuantizedReplication.h"
#include <algorithm>
#include <array>
#include <bit>
#include <limits>
#include <string_view>
#include <type_traits>
#include <utility>
namespace nexora::network {
enum class GeneratedCodecResult : std::uint8_t {
  None,
  InvalidValue,
  OutOfRange,
  InvalidSnapshot,
  Capacity
};
enum class GeneratedReplicationKind : std::uint8_t { State, Event };
// Bounded primitives for generated direct-member adapters. No reflection metadata, state, IO or
// World dependency. Generated headers use copied immutable schemas; hosts establish their binding.
namespace generated_detail {
inline constexpr std::size_t MaximumFields = 256, MaximumBytes = 65536;
inline bool Charge(std::size_t &bytes, std::size_t payload) noexcept {
  if (bytes > MaximumBytes || MaximumBytes - bytes < 7 || payload > MaximumBytes - bytes - 7)
    return false;
  bytes += 7 + payload;
  return true;
}
inline bool Foreign(std::span<const SnapshotField> fields, std::span<const std::uint16_t> known,
                    std::size_t present, std::size_t &bytes) noexcept {
  if (present > MaximumFields || fields.size() > MaximumFields - present)
    return false;
  std::array<std::uint16_t, MaximumFields> ids{};
  std::size_t count = 0, staged = bytes;
  for (const auto &f : fields) {
    if (!f.id || f.wire_type < WireType::Unsigned || f.wire_type > WireType::Bytes ||
        std::binary_search(known.begin(), known.end(), f.id) || !Charge(staged, f.payload.size()))
      return false;
    ids[count++] = f.id;
  }
  std::sort(ids.begin(), ids.begin() + count);
  if (std::adjacent_find(ids.begin(), ids.begin() + count) != ids.begin() + count)
    return false;
  bytes = staged;
  return true;
}
inline GeneratedCodecResult SnapshotBounds(const Snapshot &snapshot) noexcept {
  if (!snapshot.id)
    return GeneratedCodecResult::InvalidSnapshot;
  if (snapshot.fields.size() > MaximumFields ||
      snapshot.unknown_fields.size() > MaximumFields - snapshot.fields.size())
    return GeneratedCodecResult::Capacity;
  std::array<std::uint16_t, MaximumFields> ids{};
  std::size_t count = 0, bytes = 28;
  for (const auto *fields : {&snapshot.fields, &snapshot.unknown_fields})
    for (const auto &f : *fields) {
      if (!f.id || f.wire_type < WireType::Unsigned || f.wire_type > WireType::Bytes)
        return GeneratedCodecResult::InvalidSnapshot;
      if (!Charge(bytes, f.payload.size()))
        return GeneratedCodecResult::Capacity;
      ids[count++] = f.id;
    }
  std::sort(ids.begin(), ids.begin() + count);
  return std::adjacent_find(ids.begin(), ids.begin() + count) == ids.begin() + count
             ? GeneratedCodecResult::None
             : GeneratedCodecResult::InvalidSnapshot;
}
inline SnapshotField Scalar(std::uint16_t id, WireType type, std::uint64_t value) {
  SnapshotField result{id, type, std::vector<std::byte>(8)};
  for (unsigned n = 0; n < 8; ++n)
    result.payload[n] = static_cast<std::byte>((value >> (8 * n)) & 255U);
  return result;
}
inline bool Scalar(const SnapshotField &field, std::uint64_t &output) noexcept {
  if (field.payload.size() != 8)
    return false;
  std::uint64_t value = 0;
  for (unsigned n = 0; n < 8; ++n)
    value |= std::to_integer<std::uint64_t>(field.payload[n]) << (8 * n);
  output = value;
  return true;
}
inline std::uint64_t Read(std::span<const std::byte> bytes, std::size_t at,
                          unsigned count) noexcept {
  std::uint64_t value = 0;
  for (unsigned n = 0; n < count; ++n)
    value |= std::to_integer<std::uint64_t>(bytes[at + n]) << (8 * n);
  return value;
}
inline GeneratedCodecResult WireBounds(const ReplicationSchema &schema,
                                       std::span<const std::byte> bytes) noexcept {
  if (bytes.size() > MaximumBytes)
    return GeneratedCodecResult::Capacity;
  if (bytes.size() < 28 || Read(bytes, 0, 4) != 0x4e535250U || Read(bytes, 4, 4) != schema.ID() ||
      Read(bytes, 8, 2) != schema.Version() || Read(bytes, 10, 8) != schema.Hash() ||
      !Read(bytes, 18, 8))
    return GeneratedCodecResult::InvalidSnapshot;
  const auto declared = Read(bytes, 26, 2);
  if (declared > MaximumFields)
    return GeneratedCodecResult::Capacity;
  std::size_t cursor = 28, count = 0;
  std::uint16_t previous = 0;
  while (cursor < bytes.size()) {
    if (bytes.size() - cursor < 7 || ++count > declared)
      return GeneratedCodecResult::InvalidSnapshot;
    const auto id = Read(bytes, cursor, 2), type = Read(bytes, cursor + 2, 1),
               size = Read(bytes, cursor + 3, 4);
    if (!id || id <= previous || type < 1 || type > 3)
      return GeneratedCodecResult::InvalidSnapshot;
    previous = static_cast<std::uint16_t>(id);
    cursor += 7;
    if (size > bytes.size() - cursor)
      return GeneratedCodecResult::InvalidSnapshot;
    cursor += static_cast<std::size_t>(size);
  }
  return count == declared ? GeneratedCodecResult::None : GeneratedCodecResult::InvalidSnapshot;
}
} // namespace generated_detail
} // namespace nexora::network
