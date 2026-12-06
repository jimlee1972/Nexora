#include "GeneratedQuantizedTestData.h"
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
using namespace generated_quantized_test;
namespace {
ReplicationSchema ReferenceSchema(bool event) {
  if (event)
    return {0x31514745,
            1,
            {{1, WireType::Bytes, FieldCompatibility::Required, {}, "body"},
             {2, WireType::Unsigned, FieldCompatibility::Optional, {}, "sequence"},
             {3, WireType::Bytes, FieldCompatibility::Optional, {}, "intensity"},
             {4, WireType::Bytes, FieldCompatibility::Optional, {}, "stamp"},
             {5, WireType::Bytes, FieldCompatibility::Optional, {}, "impulse"}}};
  return {0x31514753,
          1,
          {{4, WireType::Bytes, FieldCompatibility::Required, {}, "position"},
           {9, WireType::Bytes, FieldCompatibility::Optional, {}, "phase"},
           {12, WireType::Bytes, FieldCompatibility::Optional, {}, "time"},
           {15, WireType::Bytes, FieldCompatibility::Optional, {}, "label"}}};
}
void Policy(unsigned viewer) {
  Portable p;
  PeerEntityViewReplicationStream sender(p.a, AvatarCodec::Schema(), AvatarCodec::Policies, viewer),
      receiver(p.b, AvatarCodec::Schema(), AvatarCodec::Policies, 99);
  auto value = Avatar(1);
  value.unknown.clear();
  value.present[2] = false;
  const std::array owners{EntityViewOwnership{{7, 1}, 7}};
  for (unsigned i = 0; i < 2; ++i) {
    value = Avatar(i + 1);
    value.unknown.clear();
    value.present[2] = i != 0;
    Snapshot snapshot;
    Require(AvatarCodec::Encode(value, snapshot) == GeneratedCodecResult::None,
            "floating policy source");
    const EntityViewFrame source{1, i + 1, {{{7, 1}, snapshot.fields, {}}}};
    Require(sender.Submit(source, owners).status == SnapshotSubmitResult::Accepted &&
                receiver.Consume(p.Transfer()) == SnapshotConsumeResult::SnapshotReady &&
                receiver.PumpViews() == EntityViewPumpResult::Published,
            "actual floating policy stream");
    auto e = receiver.TakeEvent();
    Require(e && e->view.entities.size() == 1, "floating owning view");
    AvatarCodec::Value decoded;
    Snapshot scoped{i + 1, e->view.entities[0].fields, {}};
    Require(AvatarCodec::Decode(scoped, decoded) == GeneratedCodecResult::None,
            "actual policy typed decode");
    Require(Bits(decoded.value.position) == Bits(ExpectedAvatar(value.id).value.position) &&
                decoded.present[1] == (viewer == 7) && !decoded.present[2] &&
                std::bit_cast<std::uint64_t>(decoded.value.time) == 0 &&
                std::bit_cast<std::uint32_t>(decoded.value.phase) ==
                    (viewer == 7
                         ? std::bit_cast<std::uint32_t>(ExpectedAvatar(value.id).value.phase)
                         : 0U),
            "bit-exact owner privacy and actual ACK initial absence");
    Require(sender.Consume(p.Transfer(false)) == SnapshotConsumeResult::Acknowledged &&
                sender.AcknowledgedBaseline() == i + 1,
            "actual remote ACK");
  }
}
void Model() {
  Require(ActionCodec::Kind == GeneratedReplicationKind::Event &&
              AvatarCodec::Kind == GeneratedReplicationKind::State &&
              ActionCodec::Schema().Hash() == ReferenceSchema(true).Hash() &&
              AvatarCodec::Schema().Hash() == ReferenceSchema(false).Hash(),
          "independent kind/schema hash");
  Require(AvatarCodec::FieldIDs == std::array<std::uint16_t, 4>{4, 9, 12, 15} &&
              AvatarCodec::Policies[1].owner_only && AvatarCodec::Policies[2].initial_only &&
              ActionCodec::ContractHash == AvatarCodec::ContractHash,
          "stable IDs/policy/contract");
  for (std::uint64_t id = 1; id <= 22; ++id) {
    auto a = Action(id, 32);
    Snapshot snapshot;
    Require(ActionCodec::Encode(a, snapshot) == GeneratedCodecResult::None &&
                snapshot == ReferenceEvent(id, 1, 32).payload,
            "independent exact scalar/vector bit encoding");
    ActionCodec::Value decoded;
    Require(ActionCodec::Decode(snapshot, decoded) == GeneratedCodecResult::None &&
                Same(ExpectedAction(id, 32), decoded),
            "independent lossy Fraction IEEE reconstruction");
  }
  auto a = Action(UINT64_MAX, 32);
  std::vector<std::byte> wire;
  Require(ActionCodec::EncodeWire(a, wire) == GeneratedCodecResult::None, "full unsigned source");
  ActionCodec::Value result;
  Require(ActionCodec::DecodeWire(wire, result) == GeneratedCodecResult::None &&
              Same(ExpectedAction(UINT64_MAX, 32), result),
          "unsigned plus floating quantization typed roundtrip");
  auto v = Avatar(7);
  Require(AvatarCodec::EncodeWire(v, wire) == GeneratedCodecResult::None, "state wire");
  AvatarCodec::Value state;
  Require(AvatarCodec::DecodeWire(wire, state) == GeneratedCodecResult::None &&
              Same(ExpectedAvatar(v.id), state),
          "state bits roundtrip");
  v.present = {true, false, false, false};
  v.value.phase = std::bit_cast<float>(0x7fc00001U);
  v.value.time = std::bit_cast<double>(0x7ff0000000000000ULL);
  v.value.label = Pattern(2000, 3);
  Require(AvatarCodec::EncodeWire(v, wire) == GeneratedCodecResult::None &&
              AvatarCodec::DecodeWire(wire, state) == GeneratedCodecResult::None &&
              Bits(state.value.position) == Bits(ExpectedAvatar(v.id).value.position) &&
              std::bit_cast<std::uint32_t>(state.value.phase) == 0 &&
              std::bit_cast<std::uint64_t>(state.value.time) == 0 && state.value.label.empty() &&
              state.present == v.present,
          "optional absence ignores latent nonfinite values and preserves zero defaults");
  std::vector<std::byte> again;
  Require(AvatarCodec::EncodeWire(state, again) == GeneratedCodecResult::None && again == wire,
          "absence exact reencode");
  std::vector<std::byte> event_wire;
  Require(ActionCodec::EncodeWire(a, event_wire) == GeneratedCodecResult::None, "alias wire");
  ActionCodec::Value alias;
  alias.value.body = event_wire;
  Require(ActionCodec::DecodeWire(alias.value.body, alias) == GeneratedCodecResult::None &&
              Same(alias, ExpectedAction(UINT64_MAX, 32)),
          "aliased decode input");
  auto encoding_alias = a;
  Require(ActionCodec::EncodeWire(encoding_alias, encoding_alias.value.body) ==
                  GeneratedCodecResult::None &&
              encoding_alias.value.body == event_wire,
          "aliased encode output");
  Policy(7);
  Policy(8);
  std::cout
      << "NETWORK_GENERATED_QUANTIZED_MODEL compiled_header=1 direct_members=1 stable_ids=1 "
         "schema_hash=1 float32=1 float64=1 vector3=1 lossy_bits=1 subnormal_input=1 endpoints=1 "
         "opaque=1 optional_absence=1 actual_policy_ack=1 aliases=1 floating_quantization=1\n";
}
void Limits() {
  (void)ActionCodec::Schema();
  (void)AvatarCodec::Schema();
  auto value = Action(1);
  Snapshot sentinel{99, {{1, WireType::Bytes, {std::byte{9}}}}, {}};
  auto old = sentinel;
  auto bad = value;
  bad.id = 0;
  Require(ActionCodec::Encode(bad, sentinel) == GeneratedCodecResult::InvalidValue &&
              sentinel == old,
          "zero source ID rollback");
  bad = value;
  bad.present[0] = false;
  Require(ActionCodec::Encode(bad, sentinel) == GeneratedCodecResult::InvalidValue &&
              sentinel == old,
          "required presence rollback");
  bad = value;
  bad.value.intensity = std::bit_cast<float>(0x7fc00001U);
  Require(ActionCodec::Encode(bad, sentinel) == GeneratedCodecResult::OutOfRange && sentinel == old,
          "nonfinite float refuses before copy");
  bad = value;
  bad.value.body = Pattern(60001, 0);
  Require(ActionCodec::Encode(bad, sentinel) == GeneratedCodecResult::Capacity && sentinel == old,
          "per-field byte bound before copy");
  bad = value;
  bad.unknown.push_back({1, WireType::Bytes, {}});
  Require(ActionCodec::Encode(bad, sentinel) == GeneratedCodecResult::InvalidValue &&
              sentinel == old,
          "unknown cannot impersonate generated known field");
  bad = value;
  bad.unknown.push_back(bad.unknown[0]);
  Require(ActionCodec::Encode(bad, sentinel) == GeneratedCodecResult::InvalidValue &&
              sentinel == old,
          "duplicate foreign field");
  bad = value;
  bad.unknown[0].wire_type = static_cast<WireType>(0);
  Require(ActionCodec::Encode(bad, sentinel) == GeneratedCodecResult::InvalidValue &&
              sentinel == old,
          "foreign type invalid");
  bad = value;
  bad.unknown[0].payload = Pattern(65536, 0);
  Require(ActionCodec::Encode(bad, sentinel) == GeneratedCodecResult::InvalidValue &&
              sentinel == old,
          "full wire quota includes opaque fields");
  bad = value;
  bad.unknown.clear();
  for (unsigned i = 0; i < 254; ++i)
    bad.unknown.push_back({static_cast<std::uint16_t>(100 + i), WireType::Bytes, {}});
  Require(ActionCodec::Encode(bad, sentinel) == GeneratedCodecResult::InvalidValue &&
              sentinel == old,
          "total known and foreign count bound");
  Snapshot source;
  Require(ActionCodec::Encode(value, source) == GeneratedCodecResult::None, "good typed source");
  std::vector<std::byte> wire;
  Require(ActionCodec::EncodeWire(value, wire) == GeneratedCodecResult::None, "good typed wire");
  auto output = Action(99);
  const auto before = output;
  auto reject = [&](std::vector<std::byte> data, GeneratedCodecResult expected) {
    Require(ActionCodec::DecodeWire(data, output) == expected && Same(output, before),
            "malformed exact-schema wire leaves typed output untouched");
  };
  auto forged = wire;
  forged[10] ^= std::byte{1};
  reject(forged, GeneratedCodecResult::InvalidSnapshot);
  forged = wire;
  forged[8] = std::byte{2};
  reject(forged, GeneratedCodecResult::InvalidSnapshot);
  forged = wire;
  forged.pop_back();
  reject(forged, GeneratedCodecResult::InvalidSnapshot);
  auto malformed = source;
  malformed.fields[1].payload.pop_back();
  Require(ActionCodec::Decode(malformed, output) == GeneratedCodecResult::InvalidSnapshot &&
              Same(output, before),
          "raw numeric exact length");
  for (auto bits : {0x7f800000U, 0xff800000U, 0x7fc00001U, 0x7f800001U, 0x41800001U, 0xc1800001U}) {
    bad = value;
    bad.value.intensity = std::bit_cast<float>(bits);
    Require(ActionCodec::Encode(bad, sentinel) == GeneratedCodecResult::OutOfRange &&
                sentinel == old,
            "finite/nonfinite scalar quantized range rollback");
    for (unsigned n = 0; n < 3; ++n) {
      bad = value;
      bad.value.impulse[n] = std::bit_cast<float>(bits);
      Require(ActionCodec::Encode(bad, sentinel) == GeneratedCodecResult::OutOfRange &&
                  sentinel == old,
              "each vector source lane range rollback");
    }
  }
  for (auto bits : {0x7ff0000000000000ULL, 0xfff0000000000000ULL, 0x7ff8000000000001ULL,
                    0x7ff0000000000001ULL, 0x4090000000000001ULL, 0xc090000000000001ULL}) {
    bad = value;
    bad.value.stamp = std::bit_cast<double>(bits);
    Require(ActionCodec::Encode(bad, sentinel) == GeneratedCodecResult::OutOfRange &&
                sentinel == old,
            "finite/nonfinite double quantized range rollback");
  }
  for (unsigned field = 2; field < 5; ++field) {
    const unsigned lanes = field == 4 ? 3 : 1, bytes = field == 3 ? 3 : 2;
    for (unsigned lane = 0; lane < lanes; ++lane) {
      malformed = source;
      malformed.fields[field].payload[lane * bytes + bytes - 1] |= std::byte{0x80};
      Require(ActionCodec::Decode(malformed, output) == GeneratedCodecResult::InvalidSnapshot &&
                  Same(output, before),
              "each scalar/vector quantized padding error preserves typed output");
    }
  }
  // Preflight is shared with the encoder and allocates no payload or temporary metadata.
  float vf = std::bit_cast<float>(FloatBits[2]);
  double vd = std::bit_cast<double>(DoubleBits[2]);
  std::array<float, 3> vv{vf, vf, vf};
  allocation_failure_after = 0;
  const auto pf = ValidateFloatingQuantizedField(ActionCodec::Schema(), 3, FloatQ, vf),
             pd = ValidateFloatingQuantizedField(ActionCodec::Schema(), 4, DoubleQ, vd),
             pv = ValidateFloatingQuantizedField(ActionCodec::Schema(), 5, VectorQ, vv);
  const bool untouched = allocation_failure_after == 0;
  allocation_failure_after = -1;
  Require(pf == QuantizedFieldError::None && pd == QuantizedFieldError::None &&
              pv == QuantizedFieldError::None && untouched,
          "all typed source preflights are allocation free");
  for (unsigned family = 0; family < 3; ++family) {
    bad = value;
    if (family == 0)
      bad.value.intensity = std::bit_cast<float>(0x41800001U);
    else if (family == 1)
      bad.value.stamp = std::bit_cast<double>(0x4090000000000001ULL);
    else
      bad.value.impulse[2] = std::bit_cast<float>(0x41800001U);
    allocation_failure_after = 0;
    const auto refused = ActionCodec::Encode(bad, sentinel);
    const bool no_payload = allocation_failure_after == 0;
    allocation_failure_after = -1;
    Require(refused == GeneratedCodecResult::OutOfRange && no_payload && sentinel == old,
            "each generated floating range refusal precedes every payload allocation");
  }
  allocation_failure_after = 0;
  const auto invalid_options =
                 ValidateFloatingQuantizedField(ActionCodec::Schema(), 3, {-16, 16, 25}, vf),
             invalid_field = ValidateFloatingQuantizedField(ActionCodec::Schema(), 99, FloatQ, vf);
  const bool no_metadata = allocation_failure_after == 0;
  allocation_failure_after = -1;
  Require(invalid_options == QuantizedFieldError::InvalidSchema &&
              invalid_field == QuantizedFieldError::InvalidField && no_metadata,
          "validation errors allocate no metadata");
  for (unsigned n = 2; n < 5; ++n) {
    malformed = source;
    malformed.fields[n].payload.pop_back();
    Require(ActionCodec::Decode(malformed, output) == GeneratedCodecResult::InvalidSnapshot &&
                Same(output, before),
            "exact quantized scalar/vector lengths");
  }
  malformed = source;
  malformed.fields.erase(malformed.fields.begin());
  Require(ActionCodec::Decode(malformed, output) == GeneratedCodecResult::InvalidSnapshot &&
              Same(output, before),
          "missing required decoded member");
  malformed = source;
  malformed.unknown_fields.push_back(malformed.fields[0]);
  Require(ActionCodec::Decode(malformed, output) == GeneratedCodecResult::InvalidSnapshot &&
              Same(output, before),
          "duplicate across decoded known/foreign");
  malformed = source;
  malformed.fields[0].payload = Pattern(60001, 0);
  Require(ActionCodec::Decode(malformed, output) == GeneratedCodecResult::Capacity &&
              Same(output, before),
          "decoded byte bound preserves output");
  unsigned encode_failures = 0, decode_failures = 0;
  bool encode_done = false, decode_done = false;
  for (long step = 0; step < 256; ++step) {
    auto input = Action(7, 128);
    auto expected = input;
    Snapshot out = old;
    try {
      allocation_failure_after = step;
      const auto r = ActionCodec::Encode(input, out);
      allocation_failure_after = -1;
      Require(r == GeneratedCodecResult::None, "encoder eventually publishes");
      encode_done = true;
      break;
    } catch (const std::bad_alloc &) {
      allocation_failure_after = -1;
      ++encode_failures;
      Require(out == old && Same(input, expected),
              "all generated encode allocations preserve source and output");
      Require(ActionCodec::Encode(input, out) == GeneratedCodecResult::None,
              "same generated source retries");
    }
  }
  for (long step = 0; step < 256; ++step) {
    auto out = before;
    auto input = wire;
    try {
      allocation_failure_after = step;
      const auto r = ActionCodec::DecodeWire(input, out);
      allocation_failure_after = -1;
      Require(r == GeneratedCodecResult::None, "decoder eventually publishes");
      decode_done = true;
      break;
    } catch (const std::bad_alloc &) {
      allocation_failure_after = -1;
      ++decode_failures;
      Require(Same(out, before) && input == wire,
              "all generated decode allocations preserve typed output and source bytes");
      Require(ActionCodec::DecodeWire(input, out) == GeneratedCodecResult::None,
              "same wire retries");
    }
  }
  unsigned wire_encode_failures = 0, snapshot_decode_failures = 0;
  bool wire_encode_done = false, snapshot_decode_done = false;
  for (long step = 0; step < 256; ++step) {
    auto input = Action(7, 128);
    const auto expected = input;
    try {
      allocation_failure_after = step;
      const auto r = ActionCodec::EncodeWire(input, input.value.body);
      allocation_failure_after = -1;
      Require(r == GeneratedCodecResult::None, "wire encoder eventually publishes aliased bytes");
      wire_encode_done = true;
      break;
    } catch (const std::bad_alloc &) {
      allocation_failure_after = -1;
      ++wire_encode_failures;
      Require(Same(input, expected),
              "every wire-encode allocation preserves aliased source/output");
      Require(ActionCodec::EncodeWire(input, input.value.body) == GeneratedCodecResult::None,
              "same aliased wire output retries");
    }
  }
  for (long step = 0; step < 256; ++step) {
    auto out = before;
    const auto input = source;
    try {
      allocation_failure_after = step;
      const auto r = ActionCodec::Decode(input, out);
      allocation_failure_after = -1;
      Require(r == GeneratedCodecResult::None, "snapshot decoder eventually publishes");
      snapshot_decode_done = true;
      break;
    } catch (const std::bad_alloc &) {
      allocation_failure_after = -1;
      ++snapshot_decode_failures;
      Require(Same(out, before) && input == source,
              "every snapshot-normalization/decode allocation preserves outputs");
      Require(ActionCodec::Decode(input, out) == GeneratedCodecResult::None,
              "same bound snapshot retries");
    }
  }
  Require(wire_encode_done && snapshot_decode_done && wire_encode_failures > 10 &&
              snapshot_decode_failures > 10,
          "all four generated entry points and alias staging allocation paths");
  Require(encode_done && decode_done && encode_failures > 5 && decode_failures > 7,
          "complete generated allocation sweeps exercised source/payload/opaque staging");
  std::cout << "NETWORK_GENERATED_QUANTIZED_LIMITS fields=1 bytes=1 required=1 range=1 "
               "malformed=1 exact_schema=1 unknown_collision=1 scalar_length=1 finite_only=1 "
               "vector_atomic=1 padding=1 noalloc_preflight=1 "
               "encode_allocation=1 decode_allocation=1 strong_output=1\n";
}
void Hex(const std::vector<std::byte> &bytes) {
  for (auto b : bytes)
    std::cout << std::hex << std::setw(2) << std::setfill('0') << std::to_integer<unsigned>(b);
  std::cout << std::dec;
}
void Wire() {
  std::uint64_t id = 0;
  std::size_t size = 0;
  int presence = 0;
  while (std::cin >> id >> size >> presence) {
    auto v = Action(id, size);
    v.present[1] = (presence & 1) != 0;
    v.present[2] = (presence & 2) != 0;
    v.present[3] = (presence & 4) != 0;
    v.present[4] = (presence & 8) != 0;
    std::vector<std::byte> bytes;
    Require(ActionCodec::EncodeWire(v, bytes) == GeneratedCodecResult::None,
            "generated process encoder");
    ActionCodec::Value decoded;
    Require(ActionCodec::DecodeWire(bytes, decoded) == GeneratedCodecResult::None,
            "generated process decoder");
    std::cout << "{\"wire\":\"";
    Hex(bytes);
    std::cout << "\",\"id\":" << decoded.id << ",\"sequence\":" << decoded.value.sequence
              << ",\"float_bits\":" << std::bit_cast<std::uint32_t>(decoded.value.intensity)
              << ",\"double_bits\":" << std::bit_cast<std::uint64_t>(decoded.value.stamp)
              << ",\"vector_bits\":[" << Bits(decoded.value.impulse)[0] << ","
              << Bits(decoded.value.impulse)[1] << "," << Bits(decoded.value.impulse)[2] << "]"
              << ",\"presence\":"
              << (int(decoded.present[1]) + 2 * int(decoded.present[2]) +
                  4 * int(decoded.present[3]) + 8 * int(decoded.present[4]))
              << ",\"unknown\":" << decoded.unknown.size() << "}\n";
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
      throw std::runtime_error("generated test mode");
    return 0;
  } catch (const std::exception &e) {
    allocation_failure_after = -1;
    std::cerr << e.what() << '\n';
    return 1;
  }
}
