#include "QuantizedFieldTestData.h"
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
using namespace quantized_test;
namespace {
constexpr auto Minimum = std::numeric_limits<std::int64_t>::min();
constexpr auto Maximum = std::numeric_limits<std::int64_t>::max();
ReplicationSchema ScalarSchema(Quantization q, WireType type = WireType::Signed) {
  return {0x3151464e, 1, {{1, type, FieldCompatibility::Required, q, "scalar"}}};
}
SnapshotField Encode(Quantization q, std::int64_t value, WireType type = WireType::Signed) {
  SnapshotField output;
  Require(EncodeQuantizedField(ScalarSchema(q, type), 1, value, output) == QuantizedError::None,
          "actual quantized scalar encode");
  return output;
}
std::uint64_t Code(const SnapshotField &field) {
  std::uint64_t code = 0;
  for (std::size_t i = 0; i < field.payload.size(); ++i)
    code |= std::uint64_t(std::to_integer<unsigned>(field.payload[i])) << (8 * i);
  return code;
}
void Scalar(Quantization q, std::int64_t input, std::uint64_t code, std::int64_t reconstructed) {
  const auto field = Encode(q, input);
  std::int64_t decoded = 99;
  Require(Code(field) == code && field.payload == CodeBytes(code, q.bits) &&
              DecodeQuantizedField(ScalarSchema(q), field, decoded) == QuantizedError::None &&
              decoded == reconstructed,
          "independent golden code bytes and reconstructed scalar");
}
void Model() {
  Scalar({0, 1000, 10}, 0, 0, 0);
  Scalar({0, 1000, 10}, 500, 512, 500);
  Scalar({0, 1000, 10}, 1000, 1023, 1000);
  Scalar({-100, 100, 7}, -100, 0, -100);
  Scalar({-100, 100, 7}, 0, 64, 1);
  Scalar({-100, 100, 7}, 100, 127, 100);
  Scalar({0, 2, 1}, 1, 1, 2);
  Scalar({-2, 0, 1}, -1, 1, 0);
  Scalar({Minimum, Maximum, 63}, Minimum, 0, Minimum);
  Scalar({Minimum, Maximum, 63}, -1, 0x3fffffffffffffffull, -2);
  Scalar({Minimum, Maximum, 63}, 0, 0x4000000000000000ull, 1);
  Scalar({Minimum, Maximum, 63}, Maximum, 0x7fffffffffffffffull, Maximum);
  Scalar({Maximum - 2, Maximum, 1}, Maximum - 1, 1, Maximum);
  Scalar({Minimum, Minimum + 2, 1}, Minimum + 1, 1, Minimum + 2);
  Scalar({9, 9, 7}, 9, 0, 9);
  const Quantization monotonic{-4096, 4096, 3};
  const auto schema = ScalarSchema(monotonic);
  std::uint64_t previous_code = 0;
  std::int64_t previous_value = -4096;
  for (std::int64_t value = -4096; value <= 4096; ++value) {
    SnapshotField field;
    std::int64_t decoded = 99;
    Require(EncodeQuantizedField(schema, 1, value, field) == QuantizedError::None &&
                DecodeQuantizedField(schema, field, decoded) == QuantizedError::None &&
                Code(field) >= previous_code && decoded >= previous_value && decoded >= -4096 &&
                decoded <= 4096,
            "all8193 input monotonic quantized codes and reconstruction");
    previous_code = Code(field);
    previous_value = decoded;
  }
  Portable pair;
  const auto view_schema = QuantizedSchema();
  EntityViewReplicationStream sender(pair.a, view_schema), receiver(pair.b, view_schema);
  PeerEntityView prior;
  for (unsigned index = 0; index < 2; ++index) {
    const auto source = QuantizedSource(index, true);
    PeerEntityView candidate;
    Require(BuildPeerEntityView(view_schema, source, Owners(source, index), Rules(), 7,
                                sender.AcknowledgedBaseline(), index ? &prior : nullptr, candidate)
                        .error == PolicyError::None &&
                candidate.view == QuantizedExpected(index, true),
            "actual quantized scalar/policy build binds exact confirmed ACK");
    Require(sender.Submit(candidate.view).status == SnapshotSubmitResult::Accepted &&
                receiver.Consume(pair.Transfer()) == SnapshotConsumeResult::SnapshotReady &&
                receiver.PumpViews() == EntityViewPumpResult::Published,
            "actual typed view stream");
    const auto event = receiver.TakeEvent();
    Require(event && event->view == candidate.view, "owning quantized view observation");
    for (const auto &record : event->view.entities)
      for (const auto &field : record.fields)
        if (field.id > 1) {
          std::int64_t decoded = 99;
          Require(DecodeQuantizedField(view_schema, field, decoded) == QuantizedError::None &&
                      decoded == ReferenceDecoded(field),
                  "actual received scalar versus independent reconstructed value");
        }
    Require(sender.Consume(pair.Transfer(false)) == SnapshotConsumeResult::Acknowledged &&
                sender.AcknowledgedBaseline() == candidate.view.id,
            "actual decoder ACK for quantized candidate cache");
    prior = std::move(candidate);
  }
  std::cout << "NETWORK_QUANTIZED_FIELD_MODEL endpoints=1 signed=1 ties_up=1 full_int64=1 "
               "canonical_le=1 monotonic=1 actual_stream=1 actual_ack=1 policy=1\n";
}
void Limits() {
  const auto schema = ScalarSchema({-100, 100, 7});
  const SnapshotField sentinel{999, WireType::Bytes, {std::byte{0x55}}};
  auto output = sentinel;
  Require(EncodeQuantizedField(schema, 9, 0, output) == QuantizedError::InvalidField &&
              output == sentinel,
          "unknown field strong rollback");
  Require(EncodeQuantizedField(schema, 1, -101, output) == QuantizedError::OutOfRange &&
              EncodeQuantizedField(schema, 1, 101, output) == QuantizedError::OutOfRange &&
              output == sentinel,
          "out of range never clamps or publishes");
  for (const auto q :
       std::array{Quantization{0, 1, 0}, Quantization{0, 1, 64}, Quantization{2, 1, 7}})
    Require(EncodeQuantizedField(ScalarSchema(q), 1, 0, output) == QuantizedError::InvalidSchema &&
                output == sentinel,
            "invalid metadata schema refuses");
  const ReplicationSchema absent{
      7, 1, {{1, WireType::Signed, FieldCompatibility::Required, {}, "scalar"}}};
  Require(EncodeQuantizedField(absent, 1, 0, output) == QuantizedError::InvalidField &&
              output == sentinel,
          "quantization must be explicit");
  Require(EncodeQuantizedField(ScalarSchema({-1, 1, 1}, WireType::Unsigned), 1, 0, output) ==
                  QuantizedError::InvalidField &&
              EncodeQuantizedField(ScalarSchema({0, 1, 1}, static_cast<WireType>(4)), 1, 0,
                                   output) == QuantizedError::InvalidField &&
              output == sentinel,
          "unsigned-negative and unsupported numeric domain refuse");
  auto malformed = Encode({-100, 100, 7}, 0);
  std::int64_t decoded = 91;
  auto reject = [&](const SnapshotField &field,
                    QuantizedFieldError error = QuantizedError::Malformed) {
    Require(DecodeQuantizedField(schema, field, decoded) == error && decoded == 91,
            "decode refusal preserves scalar output");
  };
  malformed.payload[0] |= std::byte{128};
  reject(malformed);
  malformed = Encode({-100, 100, 7}, 0);
  malformed.payload.clear();
  reject(malformed);
  malformed = Encode({-100, 100, 7}, 0);
  malformed.payload.push_back(std::byte{});
  reject(malformed);
  malformed = Encode({-100, 100, 7}, 0);
  malformed.wire_type = WireType::Unsigned;
  reject(malformed);
  malformed = Encode({-100, 100, 7}, 0);
  malformed.id = 9;
  reject(malformed, QuantizedError::InvalidField);
  const auto invalid = ScalarSchema({0, 1, 0});
  Require(DecodeQuantizedField(invalid, malformed, decoded) == QuantizedError::InvalidSchema &&
              decoded == 91,
          "decoder invalid schema preserves scalar");
  const auto constant = ScalarSchema({9, 9, 63});
  SnapshotField noncanonical{1, WireType::Signed, CodeBytes(1, 63)};
  Require(DecodeQuantizedField(constant, noncanonical, decoded) == QuantizedError::Malformed &&
              decoded == 91,
          "constant interval permits only zero code");
  for (unsigned bits = 1; bits <= 63; ++bits) {
    const Quantization q{Minimum, Maximum, static_cast<std::uint8_t>(bits)};
    const auto exact = ScalarSchema(q);
    const auto low = Encode(q, Minimum), high = Encode(q, Maximum);
    Require(low.payload.size() == (bits + 7) / 8 && Code(low) == 0 &&
                Code(high) == ((std::uint64_t{1} << bits) - 1),
            "all63 widths exact byte budgets and endpoints");
    decoded = 91;
    Require(DecodeQuantizedField(exact, high, decoded) == QuantizedError::None &&
                decoded == Maximum,
            "all widths terminal signed reconstruction");
    if (bits % 8) {
      auto padding = high;
      padding.payload.back() |= static_cast<std::byte>(1U << (bits % 8));
      decoded = 91;
      Require(DecodeQuantizedField(exact, padding, decoded) == QuantizedError::Malformed &&
                  decoded == 91,
              "every nonbyte-aligned padding bit refuses");
    }
  }
  const auto wide = ScalarSchema({Minimum, Maximum, 63});
  const auto field = Encode({Minimum, Maximum, 63}, 0);
  decoded = 91;
  allocation_failure_after = 0;
  const auto noalloc = DecodeQuantizedField(wide, field, decoded);
  allocation_failure_after = -1;
  Require(noalloc == QuantizedError::None && decoded == 1, "decode allocates no memory");
  allocation_failure_after = 0;
  const auto preflight = EncodeQuantizedField(wide, 99, Maximum, output);
  allocation_failure_after = -1;
  Require(preflight == QuantizedError::InvalidField && output == sentinel,
          "invalid encode preflight allocates no payload");
  bool completed = false;
  unsigned failures = 0;
  for (long point = 0; point < 16; ++point) {
    output = sentinel;
    bool threw = false;
    QuantizedError result{};
    allocation_failure_after = point;
    try {
      result = EncodeQuantizedField(wide, 1, Maximum, output);
    } catch (const std::bad_alloc &) {
      threw = true;
    } catch (...) {
      allocation_failure_after = -1;
      throw;
    }
    allocation_failure_after = -1;
    if (!threw && result == QuantizedError::None) {
      Require(Code(output) == 0x7fffffffffffffffull && output.payload.size() == 8,
              "complete eight-byte publication after allocation");
      completed = true;
      break;
    }
    ++failures;
    Require(threw && output == sentinel,
            "allocation failure preserves old field bytes and identity");
    Require(EncodeQuantizedField(wide, 1, Maximum, output) == QuantizedError::None,
            "identical encode retries after allocation failure");
  }
  Require(completed && failures > 0, "all payload allocation sites swept");
  std::cout << "NETWORK_QUANTIZED_FIELD_LIMITS widths63=1 padding=1 constant=1 schema=1 wire=1 "
               "range=1 strong_output=1 encode_allocation=1 decode_noalloc=1\n";
}
void Probe() {
  std::int64_t minimum{}, maximum{}, value{};
  unsigned bits{}, wire{};
  unsigned count = 0;
  while (std::cin >> minimum >> maximum >> bits >> wire >> value) {
    Require(++count <= 10000 && bits <= 255 && wire <= 255,
            "bounded independent scalar probe input");
    const auto schema = ScalarSchema({minimum, maximum, static_cast<std::uint8_t>(bits)},
                                     static_cast<WireType>(wire));
    const SnapshotField before{999, WireType::Bytes, {std::byte{0x55}}};
    auto output = before;
    std::int64_t decoded = 99;
    const auto error = EncodeQuantizedField(schema, 1, value, output);
    const int decoded_error = error == QuantizedError::None
                                  ? static_cast<int>(DecodeQuantizedField(schema, output, decoded))
                                  : -1;
    std::cout << '[' << static_cast<int>(error) << ",\"" << std::hex << std::setfill('0');
    for (const auto byte : output.payload)
      std::cout << std::setw(2) << std::to_integer<unsigned>(byte);
    std::cout << std::dec << "\"," << decoded << ',' << decoded_error << ','
              << int(output == before) << "]\n";
  }
  Require(std::cin.eof(), "valid bounded probe text");
}
} // namespace
int main(int argc, char **argv) {
  try {
    const std::string_view mode = argc > 1 ? argv[1] : "model";
    if (mode == "model")
      Model();
    else if (mode == "limits")
      Limits();
    else if (mode == "--probe")
      Probe();
    else
      Require(false, "unknown quantized field test mode");
    return 0;
  } catch (const std::exception &error) {
    allocation_failure_after = -1;
    std::cerr << error.what() << '\n';
    return 1;
  }
}
