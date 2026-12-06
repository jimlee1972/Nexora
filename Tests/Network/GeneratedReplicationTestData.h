#pragma once
#include "GeneratedReplicationFixtureCodecs.h"
#include "Nexora/Network/PeerEntityViewStream.h"
#include "ReliableEntityEventTestData.h"
namespace generated_test {
using namespace stream_test;
using event_test::EventOptions;
using nexora::network::generated::ActionCodec;
using nexora::network::generated::AvatarCodec;
inline const ReplicationSchema &EventSchema() { return ActionCodec::Schema(); }
inline std::int64_t Strength(std::uint64_t id) { return static_cast<std::int64_t>(id % 201) - 100; }
inline std::byte StrengthCode(std::uint64_t id) {
  return static_cast<std::byte>(((Strength(id) + 100) * 127 + 100) / 200);
}
inline std::int64_t ReconstructedStrength(std::uint64_t id) {
  return -100 + (std::to_integer<std::int64_t>(StrengthCode(id)) * 200 + 63) / 127;
}
inline ActionCodec::Value Action(std::uint64_t id, std::size_t size = 4, bool server = true) {
  ActionCodec::Value result;
  result.id = id;
  result.value.body = Pattern(size, (server ? 17U : 71U) + static_cast<unsigned>(id));
  result.value.sequence = id;
  result.value.strength = Strength(id);
  result.unknown = {{999, WireType::Bytes, {std::byte{0xab}, std::byte{0xcd}}}};
  return result;
}
inline ReliableEntityEvent Event(std::uint64_t id, std::uint64_t epoch = 1, std::size_t size = 4,
                                 bool server = true) {
  Snapshot payload;
  Require(ActionCodec::Encode(Action(id, size, server), payload) == GeneratedCodecResult::None,
          "actual generated direct-member event encoding");
  return {epoch, id, {7, static_cast<std::uint32_t>(epoch)}, std::move(payload)};
}
inline ReliableEntityEvent ReferenceEvent(std::uint64_t id, std::uint64_t epoch = 1,
                                          std::size_t size = 4, bool server = true) {
  return {epoch,
          id,
          {7, static_cast<std::uint32_t>(epoch)},
          {id,
           {{1, WireType::Bytes, Pattern(size, (server ? 17U : 71U) + static_cast<unsigned>(id))},
            {2, WireType::Unsigned, Integer(id)},
            {3, WireType::Signed, {StrengthCode(id)}}},
           {{999, WireType::Bytes, {std::byte{0xab}, std::byte{0xcd}}}}}};
}
inline void ValidateGeneratedEvent(const ReliableEntityEvent &event, bool server) {
  ActionCodec::Value decoded;
  Require(ActionCodec::Decode(event.payload, decoded) == GeneratedCodecResult::None,
          "actual generated typed native event decode");
  const auto reference = Action(event.id, event.payload.fields[0].payload.size(), server);
  Require(decoded.id == event.id && decoded.present == std::array<bool, 3>{true, true, true} &&
              decoded.value.body == reference.value.body && decoded.value.sequence == event.id &&
              decoded.value.strength == ReconstructedStrength(event.id) &&
              decoded.unknown == reference.unknown,
          "complete independently reconstructed generated typed event values");
}
inline AvatarCodec::Value Avatar(std::uint64_t id) {
  AvatarCodec::Value v;
  v.id = id;
  v.value.position = std::numeric_limits<std::int64_t>::min();
  v.value.tick = 1000;
  v.value.label = Pattern(8, 71);
  v.unknown = {{999, WireType::Bytes, {std::byte{5}}}};
  return v;
}
inline bool Same(const ActionCodec::Value &a, const ActionCodec::Value &b) {
  return a.id == b.id && a.value.body == b.value.body && a.value.sequence == b.value.sequence &&
         a.value.strength == b.value.strength && a.present == b.present && a.unknown == b.unknown;
}
inline bool Same(const AvatarCodec::Value &a, const AvatarCodec::Value &b) {
  return a.id == b.id && a.value.position == b.value.position && a.value.tick == b.value.tick &&
         a.value.label == b.value.label && a.present == b.present && a.unknown == b.unknown;
}
} // namespace generated_test
