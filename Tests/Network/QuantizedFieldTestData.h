#pragma once
#include "EntityViewPolicyTestData.h"
#include "Nexora/Network/EntityViewPolicy.h"
#include "Nexora/Network/QuantizedReplication.h"
#include <limits>
namespace quantized_test {
using namespace entity_policy_test;
using QuantizedError = QuantizedFieldError;
inline ReplicationSchema QuantizedSchema() {
  return {
      0x3151464e,
      1,
      {{1, WireType::Bytes, FieldCompatibility::Required, {}, "public"},
       {2, WireType::Unsigned, FieldCompatibility::Optional, Quantization{0, 1000, 10}, "owner"},
       {3, WireType::Signed, FieldCompatibility::Optional, Quantization{-100, 100, 7}, "initial"},
       {4, WireType::Signed, FieldCompatibility::Optional,
        Quantization{std::numeric_limits<std::int64_t>::min(),
                     std::numeric_limits<std::int64_t>::max(), 63},
        "owner_initial"}}};
}
inline std::vector<std::byte> CodeBytes(std::uint64_t code, unsigned bits) {
  std::vector<std::byte> bytes((bits + 7) / 8);
  for (std::size_t i = 0; i < bytes.size(); ++i)
    bytes[i] = static_cast<std::byte>((code >> (i * 8)) & 255U);
  return bytes;
}
inline EntityViewFrame QuantizedSource(unsigned index, bool server, unsigned epoch = 1,
                                       bool reference = false) {
  auto view = ViewState(index, server, epoch);
  const auto schema = QuantizedSchema();
  const auto seed = (server ? 17U : 71U) + (epoch == 2 ? 100U : 0U);
  constexpr auto low = std::numeric_limits<std::int64_t>::min(),
                 high = std::numeric_limits<std::int64_t>::max();
  const std::array<std::int64_t, 4> extreme{low, -1, 0, high};
  const std::array<std::uint64_t, 4> extreme_codes{0, 0x3fffffffffffffffull, 0x4000000000000000ull,
                                                   0x7fffffffffffffffull};
  for (auto &record : view.entities) {
    record.unknown_fields.clear();
    const auto positive = seed + (record.entity.index == 1 ? 0 : index);
    const auto signed_delta = (seed + index) % 201;
    const auto extreme_index = (seed + index) % 4;
    const std::array<std::int64_t, 3> values{
        positive, static_cast<std::int64_t>(signed_delta) - 100, extreme[extreme_index]};
    for (std::uint16_t id = 2; id <= 4; ++id) {
      SnapshotField field;
      if (reference) {
        // Independent small exact products and literal full-int64 endpoint/interior codes.
        const auto code = id == 2   ? (std::uint64_t(positive) * 1023 + 500) / 1000
                          : id == 3 ? (std::uint64_t(signed_delta) * 127 + 100) / 200
                                    : extreme_codes[extreme_index];
        field = {id, id == 2 ? WireType::Unsigned : WireType::Signed,
                 CodeBytes(code, id == 2   ? 10
                                 : id == 3 ? 7
                                           : 63)};
      } else
        Require(EncodeQuantizedField(schema, id, values[id - 2], field) == QuantizedError::None,
                "actual integer quantization before field policy/stream");
      record.fields.push_back(std::move(field));
    }
  }
  return view;
}
inline std::int64_t ReferenceDecoded(const SnapshotField &field) {
  std::uint64_t code = 0;
  for (std::size_t i = 0; i < field.payload.size(); ++i)
    code |= std::uint64_t(std::to_integer<unsigned>(field.payload[i])) << (i * 8);
  if (field.id == 2)
    return static_cast<std::int64_t>((code * 1000 + 511) / 1023);
  if (field.id == 3)
    return -100 + static_cast<std::int64_t>((code * 200 + 63) / 127);
  if (code == 0)
    return std::numeric_limits<std::int64_t>::min();
  if (code == 0x3fffffffffffffffull)
    return -2;
  if (code == 0x4000000000000000ull)
    return 1;
  Require(code == 0x7fffffffffffffffull, "independent extreme code table");
  return std::numeric_limits<std::int64_t>::max();
}
// Independent reference sequence: actual native host ACK gates select these prior snapshots.
inline EntityViewFrame QuantizedExpected(unsigned index, bool server, unsigned epoch = 1) {
  const std::array<int, 12> bases{-1, 0, 0, 1, 3, 4, 5, 6, 7, 8, 9, 9};
  const int base = epoch == 1 ? bases[index] : (index ? 0 : -1);
  const auto prior =
      base < 0 ? EntityViewFrame{} : QuantizedExpected(static_cast<unsigned>(base), server, epoch);
  const auto prior_owners =
      base < 0 ? std::vector<EntityViewOwnership>{} : Owners(prior, static_cast<unsigned>(base));
  auto view = QuantizedSource(index, server, epoch, true);
  const auto owners = Owners(view, index);
  const auto viewer = Viewer(server);
  for (auto &record : view.entities) {
    const auto owner = std::find_if(owners.begin(), owners.end(),
                                    [&](const auto &o) { return o.entity == record.entity; });
    const auto old = std::find_if(prior.entities.begin(), prior.entities.end(),
                                  [&](const auto &r) { return r.entity == record.entity; });
    const auto old_owner = std::find_if(prior_owners.begin(), prior_owners.end(),
                                        [&](const auto &o) { return o.entity == record.entity; });
    std::vector<SnapshotField> filtered;
    for (const auto &field : record.fields) {
      const bool private_field = field.id == 2 || field.id == 4;
      if (private_field && owner->owner != viewer)
        continue;
      const bool freeze =
          (field.id == 3 || field.id == 4) && old != prior.entities.end() &&
          (!private_field || (old_owner != prior_owners.end() && old_owner->owner == viewer));
      const auto *value = freeze ? Field(*old, field.id) : &field;
      if (value)
        filtered.push_back(*value);
    }
    record.fields = std::move(filtered);
  }
  return view;
}
} // namespace quantized_test
