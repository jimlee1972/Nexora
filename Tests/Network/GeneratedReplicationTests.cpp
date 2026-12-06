#include "GeneratedReplicationTestData.h"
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
using namespace generated_test;
namespace {
ReplicationSchema ReferenceSchema(bool event) {
  if (event)
    return {827867717,
            1,
            {{1, WireType::Bytes, FieldCompatibility::Required, {}, "body"},
             {2, WireType::Unsigned, FieldCompatibility::Optional, {}, "sequence"},
             {3, WireType::Signed, FieldCompatibility::Optional, Quantization{-100, 100, 7},
              "strength"}}};
  return {827867713,
          1,
          {{4, WireType::Signed, FieldCompatibility::Required, {}, "position"},
           {9, WireType::Unsigned, FieldCompatibility::Optional, Quantization{0, 1000, 10}, "tick"},
           {12, WireType::Bytes, FieldCompatibility::Optional, {}, "label"}}};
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
    value.id = i + 1;
    value.value.position = -123 - static_cast<std::int64_t>(i);
    if (i) {
      value.present[2] = true;
      value.value.label = Pattern(10, 99);
      value.value.tick = 0;
    }
    Snapshot snapshot;
    Require(AvatarCodec::Encode(value, snapshot) == GeneratedCodecResult::None,
            "generated policy source");
    const EntityViewFrame source{1, i + 1, {{{7, 1}, snapshot.fields, {}}}};
    Require(sender.Submit(source, owners).status == SnapshotSubmitResult::Accepted &&
                receiver.Consume(p.Transfer()) == SnapshotConsumeResult::SnapshotReady &&
                receiver.PumpViews() == EntityViewPumpResult::Published,
            "actual generated schema/policy stream admission");
    auto e = receiver.TakeEvent();
    Require(e && e->view.entities.size() == 1, "generated policy owning view");
    AvatarCodec::Value decoded;
    Snapshot scoped{i + 1, e->view.entities[0].fields, {}};
    Require(AvatarCodec::Decode(scoped, decoded) == GeneratedCodecResult::None,
            "generated typed decode after actual policy filtering");
    Require(decoded.value.position == value.value.position && decoded.present[1] == (viewer == 7) &&
                !decoded.present[2] && decoded.value.label.empty() &&
                decoded.value.tick == (viewer == 7 ? (i ? 0U : 1000U) : 0U),
            "independent owner privacy/actual-ACK initial absence/default typed values");
    Require(sender.Consume(p.Transfer(false)) == SnapshotConsumeResult::Acknowledged &&
                sender.AcknowledgedBaseline() == i + 1,
            "actual remote confirmed generated policy baseline");
  }
}
void Model() {
  const auto *schema_address = &ActionCodec::Schema();
  Require(ActionCodec::Kind == GeneratedReplicationKind::Event &&
              AvatarCodec::Kind == GeneratedReplicationKind::State,
          "explicit generated schema kind");
  Require(ActionCodec::Schema().Hash() == ReferenceSchema(true).Hash() &&
              AvatarCodec::Schema().Hash() == ReferenceSchema(false).Hash() &&
              schema_address == &ActionCodec::Schema(),
          "compiled schema agrees with independent static metadata and stable immutable instance");
  Require(AvatarCodec::FieldIDs == std::array<std::uint16_t, 3>{4, 9, 12} &&
              AvatarCodec::Policies[0].field == 4 && AvatarCodec::Policies[1].owner_only &&
              AvatarCodec::Policies[2].initial_only &&
              ActionCodec::ContractHash == AvatarCodec::ContractHash,
          "explicit stable IDs/policies and normalized contract digest");
  auto a = Action(UINT64_MAX, 32);
  Snapshot snapshot;
  Require(ActionCodec::Encode(a, snapshot) == GeneratedCodecResult::None &&
              snapshot == ReferenceEvent(UINT64_MAX, 1, 32).payload,
          "independent typed raw-u64/signed-quant/opaque event bytes");
  ActionCodec::Value decoded;
  Require(ActionCodec::Decode(snapshot, decoded) == GeneratedCodecResult::None &&
              decoded.value.sequence == UINT64_MAX &&
              decoded.value.strength == ReconstructedStrength(UINT64_MAX) &&
              decoded.value.body == a.value.body && decoded.unknown == a.unknown,
          "typed roundtrip with independent quantized reconstruction");
  auto v = Avatar(7);
  std::vector<std::byte> wire;
  Require(AvatarCodec::EncodeWire(v, wire) == GeneratedCodecResult::None, "generated state wire");
  AvatarCodec::Value result;
  Require(AvatarCodec::DecodeWire(wire, result) == GeneratedCodecResult::None && Same(v, result),
          "full signed MIN/raw and unsigned quantized endpoint");
  v.value.position = std::numeric_limits<std::int64_t>::max();
  v.present = {true, false, false};
  v.value.tick = UINT64_MAX;
  v.value.label = Pattern(2000, 3);
  Require(AvatarCodec::EncodeWire(v, wire) == GeneratedCodecResult::None &&
              AvatarCodec::DecodeWire(wire, result) == GeneratedCodecResult::None &&
              result.value.position == v.value.position && result.value.tick == 0 &&
              result.value.label.empty() && result.present == v.present,
          "absent optional fields preserve presence and ignore latent values");
  std::vector<std::byte> again;
  Require(AvatarCodec::EncodeWire(result, again) == GeneratedCodecResult::None && again == wire,
          "optional absence byte-identical re-encode");
  std::vector<std::byte> event_wire;
  Require(ActionCodec::EncodeWire(a, event_wire) == GeneratedCodecResult::None,
          "alias source wire");
  ActionCodec::Value alias;
  alias.value.body = event_wire;
  Require(ActionCodec::DecodeWire(alias.value.body, alias) == GeneratedCodecResult::None &&
              alias.value.body == a.value.body,
          "wire input may alias the typed output's payload");
  auto encoding_alias = a;
  Require(ActionCodec::EncodeWire(encoding_alias, encoding_alias.value.body) ==
                  GeneratedCodecResult::None &&
              encoding_alias.value.body == event_wire,
          "wire output may alias typed source member");
  Policy(7);
  Policy(8);
  std::cout << "NETWORK_GENERATED_REPLICATION_MODEL compiled_header=1 direct_members=1 "
               "stable_ids=1 schema_hash=1 typed_roundtrip=1 signed64=1 unsigned64=1 quantized=1 "
               "opaque=1 optional_absence=1 actual_policy_ack=1 aliases=1\n";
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
  bad.value.strength = 101;
  Require(ActionCodec::Encode(bad, sentinel) == GeneratedCodecResult::OutOfRange && sentinel == old,
          "signed quant range no clamp");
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
  auto av = Avatar(1);
  av.value.tick = UINT64_MAX;
  Require(AvatarCodec::Encode(av, sentinel) == GeneratedCodecResult::OutOfRange && sentinel == old,
          "u64 quantized input rejects above signed metadata max before cast");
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
  malformed = source;
  malformed.fields[2].payload[0] = std::byte{0x80};
  Require(ActionCodec::Decode(malformed, output) == GeneratedCodecResult::InvalidSnapshot &&
              Same(output, before),
          "quantized unused padding bits");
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
  std::cout << "NETWORK_GENERATED_REPLICATION_LIMITS fields=1 bytes=1 required=1 range=1 "
               "malformed=1 exact_schema=1 unknown_collision=1 scalar_length=1 padding=1 "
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
    std::vector<std::byte> bytes;
    Require(ActionCodec::EncodeWire(v, bytes) == GeneratedCodecResult::None,
            "generated process encoder");
    ActionCodec::Value decoded;
    Require(ActionCodec::DecodeWire(bytes, decoded) == GeneratedCodecResult::None,
            "generated process decoder");
    std::cout << "{\"wire\":\"";
    Hex(bytes);
    std::cout << "\",\"id\":" << decoded.id << ",\"sequence\":" << decoded.value.sequence
              << ",\"strength\":" << decoded.value.strength
              << ",\"presence\":" << (int(decoded.present[1]) + 2 * int(decoded.present[2]))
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
