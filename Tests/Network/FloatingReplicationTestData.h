#pragma once
#include "FloatingReplicationFixtureCodecs.h"
#include "Nexora/Network/PeerEntityViewStream.h"
#include "ReliableEntityEventTestData.h"
namespace floating_test {
using namespace stream_test;
using event_test::EventOptions;
using ActionCodec = nexora::network::generated::FloatingActionCodec;
using AvatarCodec = nexora::network::generated::FloatingMotionCodec;
inline constexpr std::array<std::uint32_t, 10> FloatBits{
    0,           0x80000000U, 1,           0x007fffffU, 0x00800000U,
    0x3f800000U, 0xbf800000U, 0x7f7fffffU, 0xff7fffffU, 0x3eaaaaabU};
inline constexpr std::array<std::uint64_t, 10> DoubleBits{0,
                                                          0x8000000000000000ULL,
                                                          1,
                                                          0x000fffffffffffffULL,
                                                          0x0010000000000000ULL,
                                                          0x3ff0000000000000ULL,
                                                          0xbff0000000000000ULL,
                                                          0x7fefffffffffffffULL,
                                                          0xffefffffffffffffULL,
                                                          0x3fd5555555555555ULL};
inline std::size_t Index(std::uint64_t id, bool server = true) {
  return (id % 10 + (server ? 0 : 3)) % 10;
}
inline auto Bits(const std::array<float, 3> &value) {
  return std::array<std::uint32_t, 3>{std::bit_cast<std::uint32_t>(value[0]),
                                      std::bit_cast<std::uint32_t>(value[1]),
                                      std::bit_cast<std::uint32_t>(value[2])};
}
inline bool SameFields(const FloatingAction &a, const FloatingAction &b) {
  return a.body == b.body && a.sequence == b.sequence &&
         std::bit_cast<std::uint32_t>(a.intensity) == std::bit_cast<std::uint32_t>(b.intensity) &&
         std::bit_cast<std::uint64_t>(a.stamp) == std::bit_cast<std::uint64_t>(b.stamp) &&
         Bits(a.impulse) == Bits(b.impulse);
}
inline bool Same(const ActionCodec::Value &a, const ActionCodec::Value &b) {
  return a.id == b.id && SameFields(a.value, b.value) && a.present == b.present &&
         a.unknown == b.unknown;
}
inline bool Same(const AvatarCodec::Value &a, const AvatarCodec::Value &b) {
  return a.id == b.id && Bits(a.value.position) == Bits(b.value.position) &&
         std::bit_cast<std::uint32_t>(a.value.phase) ==
             std::bit_cast<std::uint32_t>(b.value.phase) &&
         std::bit_cast<std::uint64_t>(a.value.time) == std::bit_cast<std::uint64_t>(b.value.time) &&
         a.value.label == b.value.label && a.present == b.present && a.unknown == b.unknown;
}
inline const ReplicationSchema &EventSchema() { return ActionCodec::Schema(); }
inline ActionCodec::Value Action(std::uint64_t id, std::size_t size = 4, bool server = true) {
  ActionCodec::Value result;
  result.id = id;
  result.value.body = Pattern(size, (server ? 17U : 71U) + static_cast<unsigned>(id));
  result.value.sequence = id;
  const auto i = Index(id, server);
  result.value.intensity = std::bit_cast<float>(FloatBits[i]);
  result.value.stamp = std::bit_cast<double>(DoubleBits[(i + 2) % 10]);
  for (unsigned n = 0; n < 3; ++n)
    result.value.impulse[n] = std::bit_cast<float>(FloatBits[(i + 4 + n) % 10]);
  result.unknown = {{999, WireType::Bytes, {std::byte{0xab}, std::byte{0xcd}}}};
  return result;
}
inline ReliableEntityEvent Event(std::uint64_t id, std::uint64_t epoch = 1, std::size_t size = 4,
                                 bool server = true) {
  Snapshot payload;
  Require(ActionCodec::Encode(Action(id, size, server), payload) == GeneratedCodecResult::None,
          "actual generated floating event encoding");
  return {epoch, id, {7, static_cast<std::uint32_t>(epoch)}, std::move(payload)};
}
// Independent fixed integer-bit encoder; deliberately does not call production floating helpers.
inline std::vector<std::byte> Raw(std::uint64_t bits, unsigned bytes) {
  std::vector<std::byte> result;
  for (unsigned n = 0; n < bytes; ++n)
    result.push_back(static_cast<std::byte>((bits >> (8 * n)) & 255U));
  return result;
}
inline ReliableEntityEvent ReferenceEvent(std::uint64_t id, std::uint64_t epoch = 1,
                                          std::size_t size = 4, bool server = true) {
  const auto i = Index(id, server);
  auto vector = Raw(FloatBits[(i + 4) % 10], 4);
  for (unsigned n = 1; n < 3; ++n) {
    auto component = Raw(FloatBits[(i + 4 + n) % 10], 4);
    vector.insert(vector.end(), component.begin(), component.end());
  }
  return {epoch,
          id,
          {7, static_cast<std::uint32_t>(epoch)},
          {id,
           {{1, WireType::Bytes, Pattern(size, (server ? 17U : 71U) + static_cast<unsigned>(id))},
            {2, WireType::Unsigned, Raw(id, 8)},
            {3, WireType::Bytes, Raw(FloatBits[i], 4)},
            {4, WireType::Bytes, Raw(DoubleBits[(i + 2) % 10], 8)},
            {5, WireType::Bytes, std::move(vector)}},
           {{999, WireType::Bytes, {std::byte{0xab}, std::byte{0xcd}}}}}};
}
inline void ValidateGeneratedEvent(const ReliableEntityEvent &event, bool server) {
  ActionCodec::Value decoded;
  Require(ActionCodec::Decode(event.payload, decoded) == GeneratedCodecResult::None,
          "actual generated typed floating native decode");
  const auto reference = Action(event.id, event.payload.fields[0].payload.size(), server);
  Require(Same(decoded, reference), "complete floating bits/body/presence/unknown values");
}
inline AvatarCodec::Value Avatar(std::uint64_t id) {
  AvatarCodec::Value v;
  v.id = id;
  const auto i = Index(id);
  for (unsigned n = 0; n < 3; ++n)
    v.value.position[n] = std::bit_cast<float>(FloatBits[(i + n) % 10]);
  v.value.phase = std::bit_cast<float>(FloatBits[(i + 3) % 10]);
  v.value.time = std::bit_cast<double>(DoubleBits[(i + 4) % 10]);
  v.value.label = Pattern(8, 71);
  v.unknown = {{999, WireType::Bytes, {std::byte{5}}}};
  return v;
}
} // namespace floating_test
