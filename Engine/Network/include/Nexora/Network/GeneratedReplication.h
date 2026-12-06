#pragma once
#include "Nexora/Network/EntityViewPolicy.h"
#include "Nexora/Network/FloatingQuantization.h"
#include "Nexora/Network/QuantizedReplication.h"
#include <algorithm>
#include <array>
#include <bit>
#include <limits>
#include <string>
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
// UTF-8 wire validation is scalar-based and byte preserving. NUL/BOM/noncharacters are valid;
// no normalization, locale, allocation, Foundation text services or external state is involved.
inline bool ValidUtf8(std::string_view text) noexcept {
  std::size_t at = 0;
  while (at < text.size()) {
    const auto lead = static_cast<unsigned char>(text[at++]);
    if (lead <= 0x7fU)
      continue;
    unsigned count{}, scalar{}, minimum{};
    if (lead >= 0xc2U && lead <= 0xdfU) {
      count = 1;
      scalar = lead & 0x1fU;
      minimum = 0x80U;
    } else if (lead >= 0xe0U && lead <= 0xefU) {
      count = 2;
      scalar = lead & 0x0fU;
      minimum = 0x800U;
    } else if (lead >= 0xf0U && lead <= 0xf4U) {
      count = 3;
      scalar = lead & 7U;
      minimum = 0x10000U;
    } else {
      return false;
    }
    if (text.size() - at < count)
      return false;
    for (unsigned n = 0; n < count; ++n) {
      const auto byte = static_cast<unsigned char>(text[at++]);
      if ((byte & 0xc0U) != 0x80U)
        return false;
      scalar = (scalar << 6) | (byte & 0x3fU);
    }
    if (scalar < minimum || scalar > 0x10ffffU || (scalar >= 0xd800U && scalar <= 0xdfffU))
      return false;
  }
  return true;
}
inline SnapshotField Boolean(std::uint16_t id, bool value) {
  return {id, WireType::Bytes, {value ? std::byte{1} : std::byte{0}}};
}
inline bool Boolean(const SnapshotField &field, bool &output) noexcept {
  if (field.wire_type != WireType::Bytes || field.payload.size() != 1 ||
      std::to_integer<unsigned>(field.payload[0]) > 1)
    return false;
  output = field.payload[0] == std::byte{1};
  return true;
}
// The generated encoder validates capacity/UTF-8 before calling this allocating primitive.
inline SnapshotField Utf8(std::uint16_t id, std::string_view text) {
  SnapshotField result{id, WireType::Bytes, std::vector<std::byte>(text.size())};
  for (std::size_t n = 0; n < text.size(); ++n)
    result.payload[n] = static_cast<std::byte>(static_cast<unsigned char>(text[n]));
  return result;
}
inline bool Utf8(const SnapshotField &field, std::string &output) {
  if (field.wire_type != WireType::Bytes)
    return false;
  const auto text = field.payload.empty()
                        ? std::string_view{}
                        : std::string_view{reinterpret_cast<const char *>(field.payload.data()),
                                           field.payload.size()};
  if (!ValidUtf8(text))
    return false;
  std::string staged(text);
  output = std::move(staged);
  return true;
}
inline std::uint64_t Read(std::span<const std::byte> bytes, std::size_t at,
                          unsigned count) noexcept {
  std::uint64_t value = 0;
  for (unsigned n = 0; n < count; ++n)
    value |= std::to_integer<std::uint64_t>(bytes[at + n]) << (8 * n);
  return value;
}
// Validate the exponent as integer bits before constructing an incoming floating value.
// No arithmetic, canonicalization or host floating-point environment is involved.
template <class T>
using FloatingWord = std::conditional_t<std::is_same_v<T, float>, std::uint32_t, std::uint64_t>;
template <class T> inline bool FiniteWord(FloatingWord<T> bits) noexcept {
  static_assert(std::is_same_v<T, float> || std::is_same_v<T, double>);
  static_assert(std::numeric_limits<T>::is_iec559 && std::numeric_limits<T>::radix == 2);
  static_assert(sizeof(T) == sizeof(FloatingWord<T>));
  static_assert(std::numeric_limits<T>::digits == (std::is_same_v<T, float> ? 24 : 53));
  static_assert(std::numeric_limits<T>::max_exponent == (std::is_same_v<T, float> ? 128 : 1024));
  constexpr auto mask = [] {
    if constexpr (std::is_same_v<T, float>)
      return std::uint32_t{0x7f800000U};
    else
      return std::uint64_t{0x7ff0000000000000ULL};
  }();
  return (bits & mask) != mask;
}
template <class T> inline bool Finite(const T &value) noexcept {
  if constexpr (std::is_same_v<T, std::array<float, 3>>) {
    for (const auto &component : value)
      if (!Finite(component))
        return false;
    return true;
  } else
    return FiniteWord<T>(std::bit_cast<FloatingWord<T>>(value));
}
// Generated callers preflight Finite before allocation. Preserve all finite bit patterns.
template <class T> inline SnapshotField Floating(std::uint16_t id, const T &value) {
  SnapshotField result{id, WireType::Bytes, std::vector<std::byte>(sizeof(T))};
  auto write = [&](auto bits, std::size_t at) {
    for (unsigned n = 0; n < sizeof(bits); ++n)
      result.payload[at + n] = static_cast<std::byte>((bits >> (8 * n)) & 255U);
  };
  if constexpr (std::is_same_v<T, std::array<float, 3>>) {
    static_assert(sizeof(T) == 12);
    for (unsigned n = 0; n < 3; ++n)
      write(std::bit_cast<std::uint32_t>(value[n]), 4 * n);
  } else
    write(std::bit_cast<FloatingWord<T>>(value), 0);
  return result;
}
template <class T> inline bool Floating(const SnapshotField &field, T &output) noexcept {
  if (field.wire_type != WireType::Bytes || field.payload.size() != sizeof(T))
    return false;
  T staged{};
  if constexpr (std::is_same_v<T, std::array<float, 3>>) {
    static_assert(sizeof(T) == 12);
    std::array<std::uint32_t, 3> bits{};
    for (unsigned n = 0; n < 3; ++n) {
      bits[n] = static_cast<std::uint32_t>(Read(field.payload, 4 * n, 4));
      if (!FiniteWord<float>(bits[n]))
        return false;
    }
    for (unsigned n = 0; n < 3; ++n)
      staged[n] = std::bit_cast<float>(bits[n]);
  } else {
    const auto bits = static_cast<FloatingWord<T>>(Read(field.payload, 0, sizeof(T)));
    if (!FiniteWord<T>(bits))
      return false;
    staged = std::bit_cast<T>(bits);
  }
  output = staged;
  return true;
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
