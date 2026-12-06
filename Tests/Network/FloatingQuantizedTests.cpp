#include "FloatingQuantizedTestData.h"
#include <bit>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <limits>
#include <new>
#include <string_view>
namespace {
long allocation_failure_after = -1;
}
// Test-only, caller-thread allocation failure injection. The stream fixtures create no workers.
#if defined(__GNUC__)
__attribute__((visibility("default")))
#endif
void *operator new(std::size_t size) {
  if (allocation_failure_after == 0) {
    allocation_failure_after = -1;
    throw std::bad_alloc();
  }
  if (allocation_failure_after > 0)
    --allocation_failure_after;
  if (auto *p = std::malloc(size ? size : 1))
    return p;
  throw std::bad_alloc();
}
void *operator new[](std::size_t size) { return ::operator new(size); }
void operator delete(void *p) noexcept { std::free(p); }
void operator delete[](void *p) noexcept { std::free(p); }
void operator delete(void *p, std::size_t) noexcept { std::free(p); }
void operator delete[](void *p, std::size_t) noexcept { std::free(p); }
using namespace floating_quantized_test;
namespace {
void Model() {
  (void)EventSchema();
  for (std::uint64_t id = 1; id <= 22; ++id) {
    const auto event = Event(id, 1, 32);
    Require(event == ReferenceEvent(id, 1, 32), "independent quantized scalar/vector code bytes");
    ValidateQuantizedEvent(event, true);
  }
  for (unsigned width = 1; width <= 53; ++width) {
    const FloatingQuantization q{-(std::int64_t{1} << 53), std::int64_t{1} << 53,
                                 static_cast<std::uint8_t>(width)};
    for (const auto endpoint : {q.minimum, q.maximum}) {
      const double input = static_cast<double>(endpoint);
      SnapshotField field;
      double out{};
      Require(EncodeFloatingQuantizedField(EventSchema(), 3, q, input, field) ==
                      QuantizedFieldError::None &&
                  DecodeFloatingQuantizedField(EventSchema(), field, q, out) ==
                      QuantizedFieldError::None &&
                  std::bit_cast<std::uint64_t>(out) == std::bit_cast<std::uint64_t>(input),
              "all53double widths/full exact endpoints");
    }
  }
  for (unsigned width = 1; width <= 24; ++width) {
    const FloatingQuantization q{-(std::int64_t{1} << 24), std::int64_t{1} << 24,
                                 static_cast<std::uint8_t>(width)};
    for (const auto endpoint : {q.minimum, q.maximum}) {
      const float input = static_cast<float>(endpoint);
      SnapshotField field;
      float out{};
      Require(EncodeFloatingQuantizedField(EventSchema(), 2, q, input, field) ==
                      QuantizedFieldError::None &&
                  DecodeFloatingQuantizedField(EventSchema(), field, q, out) ==
                      QuantizedFieldError::None &&
                  std::bit_cast<std::uint32_t>(out) == std::bit_cast<std::uint32_t>(input),
              "all24float widths/full exact endpoints");
    }
  }
  for (const auto q : {FloatingQuantization{0, 1, 1}, FloatingQuantization{-1, 1, 1}}) {
    const float input = q.minimum ? 0.0f : 0.5f;
    SnapshotField field;
    float output{};
    Require(EncodeFloatingQuantizedField(EventSchema(), 2, q, input, field) ==
                    QuantizedFieldError::None &&
                field.payload == Raw(1, 1) &&
                DecodeFloatingQuantizedField(EventSchema(), field, q, output) ==
                    QuantizedFieldError::None &&
                output == 1.0f,
            "ties toward greater normalized code");
  }
  for (const auto q : {FloatingQuantization{0, 0, 24}, FloatingQuantization{-3, -3, 24}}) {
    const float input = static_cast<float>(q.minimum);
    SnapshotField field;
    float output{};
    Require(EncodeFloatingQuantizedField(EventSchema(), 2, q, input, field) ==
                    QuantizedFieldError::None &&
                field.payload == Raw(0, 3) &&
                DecodeFloatingQuantizedField(EventSchema(), field, q, output) ==
                    QuantizedFieldError::None &&
                output == input,
            "canonical constant code0");
  }
  std::uint64_t previous = 0;
  for (unsigned n = 0; n <= 8192; ++n) {
    const float input = static_cast<float>(static_cast<int>(n) - 4096) / 256.0f;
    SnapshotField field;
    const FloatingQuantization q{-16, 16, 13};
    Require(EncodeFloatingQuantizedField(EventSchema(), 2, q, input, field) ==
                QuantizedFieldError::None,
            "monotonic input");
    const auto code = std::uint64_t(std::to_integer<unsigned>(field.payload[0])) +
                      (std::uint64_t(std::to_integer<unsigned>(field.payload[1])) << 8);
    Require(code == (std::uint64_t(n) * 8191 + 4096) / 8192 && code >= previous,
            "8193exact independent monotonic codes");
    previous = code;
  }
  const auto negative_zero = std::bit_cast<float>(0x80000000U);
  SnapshotField zero;
  float out = 1;
  Require(EncodeFloatingQuantizedField(EventSchema(), 2, {0, 1, 24}, negative_zero, zero) ==
                  QuantizedFieldError::None &&
              DecodeFloatingQuantizedField(EventSchema(), zero, {0, 1, 24}, out) ==
                  QuantizedFieldError::None &&
              std::bit_cast<std::uint32_t>(out) == 0,
          "quantized signed zero canonical positive zero");
  std::cout << "NETWORK_FLOATING_QUANTIZED_MODEL float32=1 float64=1 vector3=1 exact_codes=1 "
               "nearest_even=1 ties_greater=1 endpoints=1 widths53=1 monotonic8193=1 constants=1 "
               "subnormal_input=1 positive_zero=1\n";
}
void Limits() {
  const auto &schema = EventSchema();
  SnapshotField old{99, WireType::Bytes, {std::byte{9}}}, field = old;
  float f = 1;
  double d = 1;
  std::array<float, 3> vector{1, 2, 3};
  for (const auto q : {FloatingQuantization{0, 1, 0}, FloatingQuantization{0, 1, 25},
                       FloatingQuantization{2, 1, 8}, FloatingQuantization{-16777217, 0, 8},
                       FloatingQuantization{0, 16777217, 8}})
    Require(EncodeFloatingQuantizedField(schema, 2, q, f, field) ==
                    QuantizedFieldError::InvalidSchema &&
                field == old,
            "invalid scalar32config rollback");
  for (const auto q :
       {FloatingQuantization{0, 1, 54}, FloatingQuantization{-9007199254740993LL, 0, 8},
        FloatingQuantization{0, 9007199254740993LL, 8}})
    Require(EncodeFloatingQuantizedField(schema, 3, q, d, field) ==
                    QuantizedFieldError::InvalidSchema &&
                field == old,
            "invalid scalar64config rollback");
  ReplicationSchema invalid{0, 1, {}};
  Require(EncodeFloatingQuantizedField(invalid, 2, FloatQ, f, field) ==
                  QuantizedFieldError::InvalidSchema &&
              field == old,
          "invalid schema");
  Require(EncodeFloatingQuantizedField(schema, 99, FloatQ, f, field) ==
                  QuantizedFieldError::InvalidField &&
              field == old,
          "unknown field");
  ReplicationSchema numeric{
      1, 1, {{2, WireType::Signed, FieldCompatibility::Required, {}, "numeric"}}};
  Require(EncodeFloatingQuantizedField(numeric, 2, FloatQ, f, field) ==
                  QuantizedFieldError::InvalidField &&
              field == old,
          "nonbytes schema field");
  for (auto bits : {0x7f800000U, 0xff800000U, 0x7fc00001U, 0x7f800001U, 0x41800001U, 0xc1800001U}) {
    const auto input = std::bit_cast<float>(bits);
    Require(EncodeFloatingQuantizedField(schema, 2, FloatQ, input, field) ==
                    QuantizedFieldError::OutOfRange &&
                field == old,
            "nonfinite/outside scalar32");
    for (unsigned n = 0; n < 3; ++n) {
      auto v = vector;
      v[n] = input;
      Require(EncodeFloatingQuantizedField(schema, 4, VectorQ, v, field) ==
                      QuantizedFieldError::OutOfRange &&
                  field == old,
              "each bad vector component preserves whole output");
    }
  }
  for (auto bits : {0x7ff0000000000000ULL, 0xfff0000000000000ULL, 0x7ff8000000000001ULL,
                    0x7ff0000000000001ULL, 0x4090000000000001ULL, 0xc090000000000001ULL}) {
    const auto input = std::bit_cast<double>(bits);
    Require(EncodeFloatingQuantizedField(schema, 3, DoubleQ, input, field) ==
                    QuantizedFieldError::OutOfRange &&
                field == old,
            "nonfinite/outside scalar64");
  }
  Require(EncodeFloatingQuantizedField(schema, 2, FloatQ, f, field) == QuantizedFieldError::None,
          "valid scalar32");
  auto bad = field;
  bad.payload.pop_back();
  f = 9;
  Require(DecodeFloatingQuantizedField(schema, bad, FloatQ, f) == QuantizedFieldError::Malformed &&
              f == 9,
          "wrong length");
  bad = field;
  bad.payload.back() |= std::byte{0x80};
  Require(DecodeFloatingQuantizedField(schema, bad, FloatQ, f) == QuantizedFieldError::Malformed &&
              f == 9,
          "unused scalar padding");
  bad = field;
  bad.wire_type = WireType::Signed;
  Require(DecodeFloatingQuantizedField(schema, bad, FloatQ, f) == QuantizedFieldError::Malformed &&
              f == 9,
          "wrong wire");
  bad = {2, WireType::Bytes, Raw(1, 3)};
  Require(DecodeFloatingQuantizedField(schema, bad, {0, 0, 24}, f) ==
                  QuantizedFieldError::Malformed &&
              f == 9,
          "constant nonzero code");
  Require(EncodeFloatingQuantizedField(schema, 4, VectorQ, vector, field) ==
              QuantizedFieldError::None,
          "valid vector");
  for (unsigned n = 0; n < 3; ++n) {
    bad = field;
    bad.payload[2 * n + 1] |= std::byte{0x80};
    auto out = vector;
    Require(DecodeFloatingQuantizedField(schema, bad, VectorQ, out) ==
                    QuantizedFieldError::Malformed &&
                Bits(out) == Bits(vector),
            "every bad vector lane padding stages output");
  }
  bad = field;
  bad.payload.pop_back();
  auto vector_output = vector;
  Require(DecodeFloatingQuantizedField(schema, bad, VectorQ, vector_output) ==
                  QuantizedFieldError::Malformed &&
              Bits(vector_output) == Bits(vector),
          "vector exact length and whole output rollback");
  float invalid_float = 9;
  double invalid_double = 9;
  Require(DecodeFloatingQuantizedField(schema, field, {0, 1, 25}, invalid_float) ==
                  QuantizedFieldError::InvalidSchema &&
              invalid_float == 9 &&
              DecodeFloatingQuantizedField(schema, field, {0, 1, 54}, invalid_double) ==
                  QuantizedFieldError::InvalidSchema &&
              invalid_double == 9,
          "invalid decode options preserve outputs");
  unsigned allocation_failures = 0;
  for (unsigned family = 0; family < 3; ++family) {
    field = old;
    try {
      allocation_failure_after = 0;
      const auto r = family == 0 ? EncodeFloatingQuantizedField(schema, 2, FloatQ, f, field)
                     : family == 1
                         ? EncodeFloatingQuantizedField(schema, 3, DoubleQ, d, field)
                         : EncodeFloatingQuantizedField(schema, 4, VectorQ, vector, field);
      allocation_failure_after = -1;
      (void)r;
      Require(false, "encoder payload allocation must be exercised");
    } catch (const std::bad_alloc &) {
      allocation_failure_after = -1;
      ++allocation_failures;
      Require(field == old, "one encoder allocation strong publication");
    }
  }
  Require(allocation_failures == 3, "all three typed encoders allocation refusal");
  const auto good = Event(2);
  float sf{};
  double sd{};
  std::array<float, 3> sv{};
  allocation_failure_after = 0;
  const auto r0 = DecodeFloatingQuantizedField(schema, good.payload.fields[1], FloatQ, sf),
             r1 = DecodeFloatingQuantizedField(schema, good.payload.fields[2], DoubleQ, sd),
             r2 = DecodeFloatingQuantizedField(schema, good.payload.fields[3], VectorQ, sv);
  const bool untouched = allocation_failure_after == 0;
  allocation_failure_after = -1;
  Require(r0 == QuantizedFieldError::None && r1 == QuantizedFieldError::None &&
              r2 == QuantizedFieldError::None && untouched,
          "all typed decode paths allocation free");
  std::cout << "NETWORK_FLOATING_QUANTIZED_LIMITS schema=1 options=1 range=1 finite_only=1 "
               "field_type=1 length=1 padding=1 constants=1 vector_atomic=1 encode_allocation=1 "
               "noalloc_decode=1 strong_output=1\n";
}
void Hex(const std::vector<std::byte> &bytes) {
  for (auto b : bytes)
    std::cout << std::hex << std::setw(2) << std::setfill('0') << std::to_integer<unsigned>(b);
  std::cout << std::dec;
}
void Wire() {
  unsigned family = 0, bits = 0;
  std::int64_t lo = 0, hi = 0;
  std::uint64_t b0 = 0, b1 = 0, b2 = 0, id = 0;
  while (std::cin >> family >> lo >> hi >> bits >> b0 >> b1 >> b2) {
    ++id;
    FloatingQuantization q{lo, hi, static_cast<std::uint8_t>(bits)};
    SnapshotField field;
    QuantizedFieldError result;
    float f{};
    double d{};
    std::array<float, 3> vector{};
    if (family == 32) {
      f = std::bit_cast<float>(static_cast<std::uint32_t>(b0));
      result = EncodeFloatingQuantizedField(EventSchema(), 2, q, f, field);
    } else if (family == 64) {
      d = std::bit_cast<double>(b0);
      result = EncodeFloatingQuantizedField(EventSchema(), 3, q, d, field);
    } else {
      vector = {std::bit_cast<float>(static_cast<std::uint32_t>(b0)),
                std::bit_cast<float>(static_cast<std::uint32_t>(b1)),
                std::bit_cast<float>(static_cast<std::uint32_t>(b2))};
      result = EncodeFloatingQuantizedField(EventSchema(), 4, q, vector, field);
    }
    Require(result == QuantizedFieldError::None, "process exact quantization");
    Snapshot snapshot{id,
                      {{1, WireType::Bytes, Pattern(8, 17)}, field},
                      {{999, WireType::Bytes, {std::byte{0xab}, std::byte{0xcd}}}}};
    auto wire = EncodeSnapshot(EventSchema(), snapshot);
    Snapshot decoded;
    Require(DecodeSnapshot(EventSchema(), wire, decoded) == SnapshotError::None,
            "process actual PRSN decode");
    const auto &received = decoded.fields[1];
    if (family == 32) {
      Require(DecodeFloatingQuantizedField(EventSchema(), received, q, f) ==
                  QuantizedFieldError::None,
              "process scalar32 decode");
      b0 = std::bit_cast<std::uint32_t>(f);
      b1 = b2 = 0;
    } else if (family == 64) {
      Require(DecodeFloatingQuantizedField(EventSchema(), received, q, d) ==
                  QuantizedFieldError::None,
              "process scalar64 decode");
      b0 = std::bit_cast<std::uint64_t>(d);
      b1 = b2 = 0;
    } else {
      Require(DecodeFloatingQuantizedField(EventSchema(), received, q, vector) ==
                  QuantizedFieldError::None,
              "process vector decode");
      const auto v = Bits(vector);
      b0 = v[0];
      b1 = v[1];
      b2 = v[2];
    }
    std::cout << "{\"wire\":\"";
    Hex(wire);
    std::cout << "\",\"bits\":[" << b0 << "," << b1 << "," << b2 << "]}\n";
  }
}
} // namespace
int main(int argc, char **argv) {
  try {
    const std::string_view mode = argc > 1 ? argv[1] : "model";
    if (mode == "model")
      Model();
    else if (mode == "limits")
      Limits();
    else if (mode == "--wire")
      Wire();
    else
      throw std::runtime_error("floating quantized test mode");
    return 0;
  } catch (const std::exception &e) {
    allocation_failure_after = -1;
    std::cerr << e.what() << '\n';
    return 1;
  }
}
