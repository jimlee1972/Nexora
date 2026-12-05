#pragma once
#include "MessageChannelTestData.h"
#include <array>
#include <string_view>
namespace delta_test {
using namespace message_test;
inline ReplicationSchema SmallSchema() {
  return {
      0x10203040,
      2,
      {{1, WireType::Unsigned, FieldCompatibility::Required, Quantization{0, 1000, 10}, "health"},
       {7, WireType::Bytes, FieldCompatibility::Optional, {}, "name"}}};
}
inline Snapshot Small(std::uint64_t id, unsigned value) {
  return {id,
          {{1, WireType::Unsigned, {static_cast<std::byte>(value)}},
           {7, WireType::Bytes, {std::byte{'a'}}}},
          {}};
}
inline Snapshot Normalize(const ReplicationSchema &schema, const Snapshot &source) {
  Snapshot out;
  Require(DecodeSnapshot(schema, EncodeSnapshot(schema, source), out) == SnapshotError::None,
          "reference canonical snapshot");
  return out;
}
inline ReplicationSchema LargeSchema() {
  return {55,
          3,
          {{1, WireType::Bytes, FieldCompatibility::Required, {}, "blob"},
           {2, WireType::Unsigned, FieldCompatibility::Required, {}, "counter"},
           {3, WireType::Bytes, FieldCompatibility::Optional, {}, "optional"}}};
}
inline std::vector<std::byte> Integer(std::uint64_t value) {
  std::vector<std::byte> bytes;
  for (unsigned i = 0; i < 8; ++i)
    bytes.push_back(static_cast<std::byte>((value >> (i * 8)) & 255U));
  return bytes;
}
inline Snapshot State(unsigned index, bool server, unsigned epoch = 1) {
  const unsigned seed = (server ? 17 : 71) + (epoch == 2 ? 100 : 0);
  Snapshot s{std::uint64_t(epoch) * 1000 + index,
             {{1, WireType::Bytes, Pattern(50000, seed + (index >= 5 ? 1 : 0))},
              {2, WireType::Unsigned, Integer(index)}},
             {}};
  if (index < 5)
    s.fields.push_back({3, WireType::Bytes, Pattern(4, seed)});
  if (index != 3) {
    if (index >= 7)
      s.unknown_fields.push_back({999, WireType::Unsigned, Integer(seed)});
    else
      s.unknown_fields.push_back(
          {999, WireType::Bytes, Pattern(index >= 4 ? 2000 : 5000, seed + (index == 2 ? 1 : 0))});
  }
  if (index >= 8)
    s.unknown_fields.push_back({1000, WireType::Bytes, {}});
  if (index == 6) {
    s.fields.insert(s.fields.begin(), s.unknown_fields.begin(), s.unknown_fields.end());
    s.unknown_fields.clear();
  }
  if (index == 9) {
    std::ranges::reverse(s.fields);
    std::ranges::reverse(s.unknown_fields);
  }
  return s;
}
inline DeltaPacket CasePacket(std::size_t index, bool server, unsigned epoch) {
  const auto schema = LargeSchema();
  if (epoch == 2) {
    auto current = State(static_cast<unsigned>(index), server, 2);
    if (!index)
      return EncodeDelta(schema, current, nullptr);
    const auto baseline = Normalize(schema, State(0, server, 2));
    return EncodeDelta(schema, current, &baseline);
  }
  if (index == 10 || index == 11) {
    auto current = State(0, server);
    current.id = 1010;
    current.fields[1].payload = Integer(10);
    const auto baseline = Normalize(schema, State(0, server));
    return EncodeDelta(schema, current, index == 10 ? &baseline : nullptr);
  }
  auto current = State(static_cast<unsigned>(index), server);
  if (!index)
    return EncodeDelta(schema, current, nullptr);
  const auto baseline = Normalize(schema, State(static_cast<unsigned>(index - 1), server));
  return EncodeDelta(schema, current, &baseline);
}
inline std::vector<std::byte> Wire(std::size_t index, bool server, unsigned epoch) {
  return EncodeDeltaPacket(LargeSchema(), CasePacket(index, server, epoch));
}
inline bool Full(std::size_t index, unsigned epoch) {
  if (epoch == 2)
    return index == 0;
  return index == 0 || index == 2 || index == 3 || index == 4 || index == 7 || index == 8 ||
         index == 11;
}
inline void Check(const ReliableMessage &message, std::size_t index, bool server, unsigned epoch,
                  BaselineStore &baselines, std::size_t &missing, std::size_t &decoded_count) {
  Require(message.epoch == epoch && message.id == index + 1,
          "actual message epoch/order for delta frames");
  DeltaPacket packet;
  const auto schema = LargeSchema();
  Require(DecodeDeltaPacket(schema, message.bytes, packet) == DeltaWireError::None &&
              packet.full_snapshot == Full(index, epoch),
          "typed NDP1 framing/full-versus-sparse policy");
  Snapshot decoded{999999, {}, {}}, sentinel = decoded;
  const auto result = DecodeDelta(schema, packet, baselines.Find(packet.baseline_id), decoded);
  if (epoch == 1 && index == 10) {
    Require(result == DeltaError::BaselineMissing && decoded == sentinel,
            "expired baseline preserves application publication");
    ++missing;
    return;
  }
  auto expected = State(static_cast<unsigned>(index), server, epoch);
  if (epoch == 1 && index == 11) {
    expected = State(0, server);
    expected.id = 1010;
    expected.fields[1].payload = Integer(10);
  }
  Require(result == DeltaError::None && decoded == Normalize(schema, expected),
          "complete known/unknown exact data after delta/full recovery");
  if (!packet.full_snapshot)
    Require(message.bytes.size() < 1024 || index == 5,
            "unchanged large fields stay out of sparse deltas");
  baselines.Insert(std::move(decoded));
  ++decoded_count;
}
} // namespace delta_test
