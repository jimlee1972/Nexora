#pragma once
#include "Nexora/Network/FloatingQuantization.h"
#include "ReliableEntityEventTestData.h"
#include <bit>
namespace floating_quantized_test {
using namespace stream_test;
using event_test::EventOptions;
inline const ReplicationSchema &EventSchema() {
  static const ReplicationSchema schema{
      0x31514646,
      1,
      {{1, WireType::Bytes, FieldCompatibility::Required, {}, "body"},
       {2, WireType::Bytes, FieldCompatibility::Optional, {}, "float"},
       {3, WireType::Bytes, FieldCompatibility::Optional, {}, "double"},
       {4, WireType::Bytes, FieldCompatibility::Optional, {}, "vector"}}};
  return schema;
}
inline constexpr FloatingQuantization FloatQ{-16, 16, 9}, DoubleQ{-1024, 1024, 17},
    VectorQ{-16, 16, 13};
inline constexpr auto FloatBits = std::array<std::uint32_t, 11>{
    0U,          2147483648U, 1U,          2147483649U, 1090519040U, 3238002688U,
    1098907648U, 3246391296U, 1056964608U, 3204448256U, 1051372203U};
inline constexpr auto DoubleBits = std::array<std::uint64_t, 11>{0ULL,
                                                                 9223372036854775808ULL,
                                                                 1ULL,
                                                                 9223372036854775809ULL,
                                                                 4647714815446351872ULL,
                                                                 13871086852301127680ULL,
                                                                 4652218415073722368ULL,
                                                                 13875590451928498176ULL,
                                                                 4602678819172646912ULL,
                                                                 13826050856027422720ULL,
                                                                 4599676419421066581ULL};
inline constexpr auto FloatCodes = std::array<std::uint64_t, 11>{
    256ULL, 256ULL, 256ULL, 255ULL, 383ULL, 128ULL, 511ULL, 0ULL, 263ULL, 248ULL, 261ULL};
inline constexpr auto DoubleCodes =
    std::array<std::uint64_t, 11>{65536ULL,  65536ULL, 65536ULL, 65535ULL, 98303ULL, 32768ULL,
                                  131071ULL, 0ULL,     65567ULL, 65504ULL, 65557ULL};
inline constexpr auto VectorCodes = std::array<std::uint64_t, 11>{
    4096ULL, 4096ULL, 4096ULL, 4095ULL, 6143ULL, 2048ULL, 8191ULL, 0ULL, 4223ULL, 3968ULL, 4181ULL};
inline constexpr auto FloatDecoded = std::array<std::uint32_t, 11>{
    1023426592U, 1023426592U, 1023426592U, 3170910240U, 1090486208U, 3237969856U,
    1098907648U, 3246391296U, 1055946812U, 3203430460U, 1051744300U};
inline constexpr auto DoubleDecoded = std::array<std::uint64_t, 11>{
    4575657255768424450ULL,  4575657255768424450ULL,  4575657255768424450ULL,
    13799029292623200258ULL, 4647714746726350844ULL,  13871086783581126652ULL,
    4652218415073722368ULL,  13875590451928498176ULL, 4602538149330542596ULL,
    13825910186185318404ULL, 4599723378088435715ULL};
inline constexpr auto VectorDecoded = std::array<std::uint32_t, 11>{
    989856768U,  989856768U,  989856768U,  3137340416U, 1090516992U, 3238000640U,
    1098907648U, 3246391296U, 1056901112U, 3204384760U, 1051395416U};
inline unsigned Index(std::uint64_t id, bool server = true) {
  return static_cast<unsigned>((id % 11 + (server ? 0 : 3)) % 11);
}
inline std::vector<std::byte> Raw(std::uint64_t code, unsigned bytes) {
  std::vector<std::byte> r;
  for (unsigned n = 0; n < bytes; ++n)
    r.push_back(static_cast<std::byte>((code >> (8 * n)) & 255U));
  return r;
}
inline auto Bits(const std::array<float, 3> &v) {
  return std::array<std::uint32_t, 3>{std::bit_cast<std::uint32_t>(v[0]),
                                      std::bit_cast<std::uint32_t>(v[1]),
                                      std::bit_cast<std::uint32_t>(v[2])};
}
inline ReliableEntityEvent ReferenceEvent(std::uint64_t id, std::uint64_t epoch = 1,
                                          std::size_t size = 4, bool server = true) {
  const auto i = Index(id, server);
  auto v = Raw(VectorCodes[(i + 4) % 11], 2);
  for (unsigned n = 1; n < 3; ++n) {
    auto c = Raw(VectorCodes[(i + 4 + n) % 11], 2);
    v.insert(v.end(), c.begin(), c.end());
  }
  return {epoch,
          id,
          {7, static_cast<std::uint32_t>(epoch)},
          {id,
           {{1, WireType::Bytes, Pattern(size, (server ? 17U : 71U) + static_cast<unsigned>(id))},
            {2, WireType::Bytes, Raw(FloatCodes[i], 2)},
            {3, WireType::Bytes, Raw(DoubleCodes[(i + 2) % 11], 3)},
            {4, WireType::Bytes, std::move(v)}},
           {{999, WireType::Bytes, {std::byte{0xab}, std::byte{0xcd}}}}}};
}
inline ReliableEntityEvent Event(std::uint64_t id, std::uint64_t epoch = 1, std::size_t size = 4,
                                 bool server = true) {
  const auto i = Index(id, server);
  ReliableEntityEvent result{
      epoch,
      id,
      {7, static_cast<std::uint32_t>(epoch)},
      {id,
       {{1, WireType::Bytes, Pattern(size, (server ? 17U : 71U) + static_cast<unsigned>(id))}},
       {{999, WireType::Bytes, {std::byte{0xab}, std::byte{0xcd}}}}}};
  const auto f = std::bit_cast<float>(FloatBits[i]);
  const auto d = std::bit_cast<double>(DoubleBits[(i + 2) % 11]);
  std::array<float, 3> v{};
  for (unsigned n = 0; n < 3; ++n)
    v[n] = std::bit_cast<float>(FloatBits[(i + 4 + n) % 11]);
  SnapshotField a, b, c;
  Require(EncodeFloatingQuantizedField(EventSchema(), 2, FloatQ, f, a) ==
                  QuantizedFieldError::None &&
              EncodeFloatingQuantizedField(EventSchema(), 3, DoubleQ, d, b) ==
                  QuantizedFieldError::None &&
              EncodeFloatingQuantizedField(EventSchema(), 4, VectorQ, v, c) ==
                  QuantizedFieldError::None,
          "actual float/double/vector quantization before reliable event");
  result.payload.fields.push_back(std::move(a));
  result.payload.fields.push_back(std::move(b));
  result.payload.fields.push_back(std::move(c));
  return result;
}
inline void ValidateQuantizedEvent(const ReliableEntityEvent &e, bool server) {
  const auto i = Index(e.id, server);
  float f{};
  double d{};
  std::array<float, 3> v{};
  Require(DecodeFloatingQuantizedField(EventSchema(), e.payload.fields[1], FloatQ, f) ==
                  QuantizedFieldError::None &&
              DecodeFloatingQuantizedField(EventSchema(), e.payload.fields[2], DoubleQ, d) ==
                  QuantizedFieldError::None &&
              DecodeFloatingQuantizedField(EventSchema(), e.payload.fields[3], VectorQ, v) ==
                  QuantizedFieldError::None,
          "actual typed quantized received scalar/vector decode");
  Require(std::bit_cast<std::uint32_t>(f) == FloatDecoded[i] &&
              std::bit_cast<std::uint64_t>(d) == DoubleDecoded[(i + 2) % 11] &&
              Bits(v) == std::array<std::uint32_t, 3>{VectorDecoded[(i + 4) % 11],
                                                      VectorDecoded[(i + 5) % 11],
                                                      VectorDecoded[(i + 6) % 11]},
          "independent Fraction golden nearest-even decoded bit patterns");
}
} // namespace floating_quantized_test
