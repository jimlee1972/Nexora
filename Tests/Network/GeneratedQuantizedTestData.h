#pragma once
#include "FloatingQuantizedTestData.h"
#include "GeneratedQuantizedFixtureCodecs.h"
#include "Nexora/Network/PeerEntityViewStream.h"
namespace generated_quantized_test {
using namespace stream_test;
namespace literals = floating_quantized_test;
using literals::Bits;
using literals::DoubleBits;
using literals::DoubleCodes;
using literals::DoubleDecoded;
using literals::DoubleQ;
using literals::EventOptions;
using literals::FloatBits;
using literals::FloatCodes;
using literals::FloatDecoded;
using literals::FloatQ;
using literals::Index;
using literals::Raw;
using literals::VectorCodes;
using literals::VectorDecoded;
using literals::VectorQ;
using ActionCodec = nexora::network::generated::QuantizedActionCodec;
using AvatarCodec = nexora::network::generated::QuantizedMotionCodec;
inline const ReplicationSchema &EventSchema() { return ActionCodec::Schema(); }
inline ActionCodec::Value Action(std::uint64_t id, std::size_t size = 4, bool server = true) {
  ActionCodec::Value r;
  r.id = id;
  r.value.body = Pattern(size, (server ? 17U : 71U) + static_cast<unsigned>(id));
  r.value.sequence = id;
  const auto i = Index(id, server);
  r.value.intensity = std::bit_cast<float>(FloatBits[i]);
  r.value.stamp = std::bit_cast<double>(DoubleBits[(i + 2) % 11]);
  for (unsigned n = 0; n < 3; ++n)
    r.value.impulse[n] = std::bit_cast<float>(FloatBits[(i + 4 + n) % 11]);
  r.unknown = {{999, WireType::Bytes, {std::byte{0xab}, std::byte{0xcd}}}};
  return r;
}
inline ActionCodec::Value ExpectedAction(std::uint64_t id, std::size_t size = 4,
                                         bool server = true) {
  auto r = Action(id, size, server);
  const auto i = Index(id, server);
  r.value.intensity = std::bit_cast<float>(FloatDecoded[i]);
  r.value.stamp = std::bit_cast<double>(DoubleDecoded[(i + 2) % 11]);
  for (unsigned n = 0; n < 3; ++n)
    r.value.impulse[n] = std::bit_cast<float>(VectorDecoded[(i + 4 + n) % 11]);
  return r;
}
inline ReliableEntityEvent Event(std::uint64_t id, std::uint64_t epoch = 1, std::size_t size = 4,
                                 bool server = true) {
  Snapshot payload;
  Require(ActionCodec::Encode(Action(id, size, server), payload) == GeneratedCodecResult::None,
          "actual generated quantized event encode");
  return {epoch, id, {7, static_cast<std::uint32_t>(epoch)}, std::move(payload)};
}
inline ReliableEntityEvent ReferenceEvent(std::uint64_t id, std::uint64_t epoch = 1,
                                          std::size_t size = 4, bool server = true) {
  const auto i = Index(id, server);
  auto v = Raw(VectorCodes[(i + 4) % 11], 2);
  for (unsigned n = 1; n < 3; ++n) {
    auto component = Raw(VectorCodes[(i + 4 + n) % 11], 2);
    v.insert(v.end(), component.begin(), component.end());
  }
  return {epoch,
          id,
          {7, static_cast<std::uint32_t>(epoch)},
          {id,
           {{1, WireType::Bytes, Pattern(size, (server ? 17U : 71U) + static_cast<unsigned>(id))},
            {2, WireType::Unsigned, Raw(id, 8)},
            {3, WireType::Bytes, Raw(FloatCodes[i], 2)},
            {4, WireType::Bytes, Raw(DoubleCodes[(i + 2) % 11], 3)},
            {5, WireType::Bytes, std::move(v)}},
           {{999, WireType::Bytes, {std::byte{0xab}, std::byte{0xcd}}}}}};
}
inline bool Same(const ActionCodec::Value &a, const ActionCodec::Value &b) {
  return a.id == b.id && a.present == b.present && a.unknown == b.unknown &&
         a.value.body == b.value.body && a.value.sequence == b.value.sequence &&
         std::bit_cast<std::uint32_t>(a.value.intensity) ==
             std::bit_cast<std::uint32_t>(b.value.intensity) &&
         std::bit_cast<std::uint64_t>(a.value.stamp) ==
             std::bit_cast<std::uint64_t>(b.value.stamp) &&
         Bits(a.value.impulse) == Bits(b.value.impulse);
}
inline void ValidateGeneratedEvent(const ReliableEntityEvent &e, bool server) {
  ActionCodec::Value decoded;
  Require(ActionCodec::Decode(e.payload, decoded) == GeneratedCodecResult::None,
          "actual generated quantized event typed decode");
  Require(Same(decoded, ExpectedAction(e.id, e.payload.fields[0].payload.size(), server)),
          "independent Fraction golden quantized generated typed values");
}
inline AvatarCodec::Value Avatar(std::uint64_t id) {
  AvatarCodec::Value r;
  r.id = id;
  const auto i = Index(id);
  for (unsigned n = 0; n < 3; ++n)
    r.value.position[n] = std::bit_cast<float>(FloatBits[(i + n) % 11]);
  r.value.phase = std::bit_cast<float>(FloatBits[(i + 3) % 11]);
  r.value.time = std::bit_cast<double>(DoubleBits[(i + 4) % 11]);
  r.value.label = Pattern(8, 71);
  r.unknown = {{999, WireType::Bytes, {std::byte{5}}}};
  return r;
}
inline AvatarCodec::Value ExpectedAvatar(std::uint64_t id) {
  auto r = Avatar(id);
  const auto i = Index(id);
  for (unsigned n = 0; n < 3; ++n)
    r.value.position[n] = std::bit_cast<float>(VectorDecoded[(i + n) % 11]);
  r.value.phase = std::bit_cast<float>(FloatDecoded[(i + 3) % 11]);
  r.value.time = std::bit_cast<double>(DoubleDecoded[(i + 4) % 11]);
  return r;
}
inline bool Same(const AvatarCodec::Value &a, const AvatarCodec::Value &b) {
  return a.id == b.id && a.present == b.present && a.unknown == b.unknown &&
         a.value.label == b.value.label && Bits(a.value.position) == Bits(b.value.position) &&
         std::bit_cast<std::uint32_t>(a.value.phase) ==
             std::bit_cast<std::uint32_t>(b.value.phase) &&
         std::bit_cast<std::uint64_t>(a.value.time) == std::bit_cast<std::uint64_t>(b.value.time);
}
} // namespace generated_quantized_test
