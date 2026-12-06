#include "GeneratedTextTestData.h"
#include <cstdlib>
#include <iomanip>
#include <iostream>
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
using namespace generated_text_test;
namespace {
ReplicationSchema ReferenceSchema(bool event) {
  if (event)
    return {0x31585445,
            1,
            {{1, WireType::Bytes, FieldCompatibility::Required, {}, "body"},
             {2, WireType::Unsigned, FieldCompatibility::Optional, {}, "sequence"},
             {3, WireType::Bytes, FieldCompatibility::Optional, {}, "enabled"},
             {4, WireType::Bytes, FieldCompatibility::Optional, {}, "text"}}};
  return {0x31585453,
          1,
          {{4, WireType::Bytes, FieldCompatibility::Required, {}, "active"},
           {9, WireType::Bytes, FieldCompatibility::Optional, {}, "private_label"},
           {12, WireType::Bytes, FieldCompatibility::Optional, {}, "initial_label"},
           {15, WireType::Bytes, FieldCompatibility::Optional, {}, "label"}}};
}
void Policy(unsigned viewer) {
  Portable p;
  PeerEntityViewReplicationStream sender(p.a, AvatarCodec::Schema(), AvatarCodec::Policies, viewer),
      receiver(p.b, AvatarCodec::Schema(), AvatarCodec::Policies, 99);
  const std::array owners{EntityViewOwnership{{7, 1}, 7}};
  for (unsigned n = 0; n < 2; ++n) {
    auto value = Avatar(n + 1);
    value.unknown.clear();
    value.present[2] = n != 0;
    Snapshot snapshot;
    Require(AvatarCodec::Encode(value, snapshot) == GeneratedCodecResult::None,
            "actual bool/UTF8 policy source");
    const EntityViewFrame frame{1, n + 1, {{{7, 1}, snapshot.fields, {}}}};
    Require(sender.Submit(frame, owners).status == SnapshotSubmitResult::Accepted &&
                receiver.Consume(p.Transfer()) == SnapshotConsumeResult::SnapshotReady &&
                receiver.PumpViews() == EntityViewPumpResult::Published,
            "actual scoped generated view");
    const auto event = receiver.TakeEvent();
    Require(event && event->view.entities.size() == 1, "owning typed view");
    AvatarCodec::Value decoded;
    const Snapshot scoped{n + 1, event->view.entities[0].fields, {}};
    Require(AvatarCodec::Decode(scoped, decoded) == GeneratedCodecResult::None &&
                decoded.value.active == value.value.active &&
                decoded.present == std::array<bool, 4>{true, viewer == 7, false, true} &&
                decoded.value.private_label == (viewer == 7 ? value.value.private_label : "") &&
                decoded.value.initial_label.empty() && decoded.value.label == value.value.label,
            "actual owner privacy, retained InitialOnly absence, complete bytes and false values");
    Require(sender.Consume(p.Transfer(false)) == SnapshotConsumeResult::Acknowledged &&
                sender.AcknowledgedBaseline() == n + 1,
            "real remote application ACK");
  }
}
std::array<char, 4> Scalar(unsigned scalar, std::size_t &size) {
  // Independent scalar-to-byte oracle; shared code only validates, never calls this encoder.
  std::array<char, 4> out{};
  if (scalar < 0x80U) {
    size = 1;
    out[0] = static_cast<char>(scalar);
  } else if (scalar < 0x800U) {
    size = 2;
    out[0] = static_cast<char>(0xc0U | (scalar >> 6));
    out[1] = static_cast<char>(0x80U | (scalar & 63U));
  } else if (scalar < 0x10000U) {
    size = 3;
    out[0] = static_cast<char>(0xe0U | (scalar >> 12));
    out[1] = static_cast<char>(0x80U | ((scalar >> 6) & 63U));
    out[2] = static_cast<char>(0x80U | (scalar & 63U));
  } else {
    size = 4;
    out[0] = static_cast<char>(0xf0U | (scalar >> 18));
    out[1] = static_cast<char>(0x80U | ((scalar >> 12) & 63U));
    out[2] = static_cast<char>(0x80U | ((scalar >> 6) & 63U));
    out[3] = static_cast<char>(0x80U | (scalar & 63U));
  }
  return out;
}
void Model() {
  Require(ActionCodec::Kind == GeneratedReplicationKind::Event &&
              AvatarCodec::Kind == GeneratedReplicationKind::State &&
              ActionCodec::Schema().Hash() == ReferenceSchema(true).Hash() &&
              AvatarCodec::Schema().Hash() == ReferenceSchema(false).Hash() &&
              ActionCodec::ContractHash == AvatarCodec::ContractHash &&
              AvatarCodec::FieldIDs == std::array<std::uint16_t, 4>{4, 9, 12, 15},
          "independent schema/IDs/kind/contract");
  unsigned scalars = 0;
  for (unsigned c = 0; c <= 0x10ffffU; ++c) {
    if (c >= 0xd800U && c <= 0xdfffU)
      continue;
    std::size_t size{};
    const auto bytes = Scalar(c, size);
    Require(generated_detail::ValidUtf8({bytes.data(), size}),
            "every Unicode scalar has canonical UTF8");
    ++scalars;
  }
  Require(scalars == 1112064, "entire scalar range includes NUL/noncharacters/BOM");
  for (std::uint64_t id = 1; id <= 24; ++id) {
    auto a = Action(id, 32);
    Snapshot snapshot;
    Require(ActionCodec::Encode(a, snapshot) == GeneratedCodecResult::None &&
                snapshot == ReferenceEvent(id, 1, 32).payload,
            "independent canonical bool/UTF8 bytes");
    ActionCodec::Value decoded;
    Require(ActionCodec::Decode(snapshot, decoded) == GeneratedCodecResult::None &&
                Same(a, decoded),
            "complete byte-preserving Unicode/NUL/empty typed roundtrip");
  }
  auto a = Action(UINT64_MAX, 32);
  std::vector<std::byte> wire;
  Require(ActionCodec::EncodeWire(a, wire) == GeneratedCodecResult::None, "full unsigned source");
  auto alias = a;
  alias.value.body = wire;
  Require(ActionCodec::DecodeWire(alias.value.body, alias) == GeneratedCodecResult::None &&
              Same(alias, a),
          "aliased input decode stages all string allocations");
  Require(ActionCodec::EncodeWire(a, a.value.body) == GeneratedCodecResult::None &&
              a.value.body == wire,
          "aliased wire encode");
  auto value = Avatar(1);
  value.present = {true, false, false, false};
  value.value.private_label = value.value.initial_label = value.value.label =
      std::string(1, char(0xff));
  Require(AvatarCodec::EncodeWire(value, wire) == GeneratedCodecResult::None,
          "absent bad text is ignored");
  AvatarCodec::Value decoded;
  Require(AvatarCodec::DecodeWire(wire, decoded) == GeneratedCodecResult::None &&
              decoded.present == value.present && decoded.value.private_label.empty() &&
              decoded.value.initial_label.empty() && decoded.value.label.empty(),
          "optional absent defaults");
  EmptyCodec::Value empty;
  empty.id = 1;
  Require(EmptyCodec::EncodeWire(empty, wire) == GeneratedCodecResult::None,
          "zero-capacity present empty text");
  EmptyCodec::Value empty_out;
  Require(EmptyCodec::DecodeWire(wire, empty_out) == GeneratedCodecResult::None &&
              empty_out.present[0] && empty_out.value.text.empty(),
          "present empty is not absent");
  Policy(7);
  Policy(8);
  std::cout
      << "NETWORK_GENERATED_TEXT_MODEL compiled_header=1 direct_members=1 stable_ids=1 "
         "schema_hash=1 "
         "boolean=1 utf8=1 unicode_scalars=1 embedded_nul=1 byte_preserving=1 zero_capacity=1 "
         "opaque=1 optional_absence=1 actual_policy_ack=1 aliases=1\n";
}
void Limits() {
  (void)ActionCodec::Schema();
  (void)AvatarCodec::Schema();
  (void)EmptyCodec::Schema();
  auto value = Action(7, 128);
  value.value.text = std::string(512, 'x');
  Snapshot source;
  Require(ActionCodec::Encode(value, source) == GeneratedCodecResult::None, "limits source");
  std::vector<std::byte> wire;
  Require(ActionCodec::EncodeWire(value, wire) == GeneratedCodecResult::None, "limits wire source");
  Snapshot sentinel{99, {{1, WireType::Bytes, {std::byte{9}}}}, {}};
  const auto old = sentinel;
  auto output = Action(99, 64);
  const auto before = output;
  for (unsigned byte = 0; byte <= 255; ++byte) {
    auto malformed = source;
    malformed.fields[2].payload = {static_cast<std::byte>(byte)};
    const auto result = ActionCodec::Decode(malformed, output);
    if (byte < 2)
      Require(result == GeneratedCodecResult::None && output.value.enabled == (byte == 1),
              "canonical bool");
    else
      Require(result == GeneratedCodecResult::InvalidSnapshot && Same(output, before),
              "every noncanonical Boolean preserves typed output");
    output = before;
  }
  for (const auto &bytes :
       {std::vector<std::byte>{}, std::vector<std::byte>{std::byte{}, std::byte{1}}}) {
    auto malformed = source;
    malformed.fields[2].payload = bytes;
    Require(ActionCodec::Decode(malformed, output) == GeneratedCodecResult::InvalidSnapshot &&
                Same(output, before),
            "Boolean exact one-byte length");
  }
  bool bool_out = true;
  const auto wrong_bool = SnapshotField{3, WireType::Unsigned, {std::byte{0}}};
  allocation_failure_after = 0;
  const bool wrong_type = generated_detail::Boolean(wrong_bool, bool_out);
  const bool no_bool_alloc = allocation_failure_after == 0;
  allocation_failure_after = -1;
  Require(!wrong_type && bool_out && no_bool_alloc,
          "Boolean primitive rejects wrong wire without allocation or output mutation");
  const std::array bad_texts{std::string("\x80"),
                             std::string("\xc0\x80"),
                             std::string("\xc1\xbf"),
                             std::string("\xc2"),
                             std::string("\xe0\x80\x80"),
                             std::string("\xed\xa0\x80"),
                             std::string("\xed\xbf\xbf"),
                             std::string("\xf0\x80\x80\x80"),
                             std::string("\xf4\x90\x80\x80"),
                             std::string("\xf5\x80\x80\x80"),
                             std::string("\xff"),
                             std::string("\xe2\x82"),
                             std::string("\xe2\x41\x80")};
  for (const auto &text : bad_texts) {
    const auto field = SnapshotField{4, WireType::Bytes, TextBytes(text)};
    auto bad = value;
    bad.value.text = text;
    auto text_out = std::string(512, 'q');
    allocation_failure_after = 0;
    const auto encode = ActionCodec::Encode(bad, sentinel);
    const bool primitive = generated_detail::Utf8(field, text_out);
    const bool no_alloc = allocation_failure_after == 0;
    allocation_failure_after = -1;
    Require(encode == GeneratedCodecResult::InvalidValue && !primitive && no_alloc &&
                sentinel == old && text_out == std::string(512, 'q'),
            "invalid UTF8 refuses before any output allocation");
    auto malformed = source;
    malformed.fields[3] = field;
    Require(ActionCodec::Decode(malformed, output) == GeneratedCodecResult::InvalidSnapshot &&
                Same(output, before),
            "incoming malformed UTF8 preserves full typed value");
  }
  for (unsigned byte = 0x80U; byte <= 0xffU; ++byte) {
    const std::string text(1, static_cast<char>(byte));
    Require(!generated_detail::ValidUtf8(text), "all lone leading/continuation bytes invalid");
  }
  for (unsigned index = 1; index < 4; ++index) {
    auto bad = Avatar(1);
    auto *text = index == 1   ? &bad.value.private_label
                 : index == 2 ? &bad.value.initial_label
                              : &bad.value.label;
    *text = std::string(1, char(0xff));
    allocation_failure_after = 0;
    const auto refused = AvatarCodec::Encode(bad, sentinel);
    const bool no_alloc = allocation_failure_after == 0;
    allocation_failure_after = -1;
    Require(refused == GeneratedCodecResult::InvalidValue && no_alloc && sentinel == old,
            "every present string field validates before first payload allocation");
  }
  auto bad = value;
  bad.id = 0;
  Require(ActionCodec::Encode(bad, sentinel) == GeneratedCodecResult::InvalidValue &&
              sentinel == old,
          "source ID");
  bad = value;
  bad.present[0] = false;
  Require(ActionCodec::Encode(bad, sentinel) == GeneratedCodecResult::InvalidValue &&
              sentinel == old,
          "required field");
  bad = value;
  bad.value.text = std::string(4097, 'x');
  Require(ActionCodec::Encode(bad, sentinel) == GeneratedCodecResult::Capacity && sentinel == old,
          "text byte bound");
  auto malformed = source;
  malformed.fields[3].payload = TextBytes(bad.value.text);
  Require(ActionCodec::Decode(malformed, output) == GeneratedCodecResult::Capacity &&
              Same(output, before),
          "receive cap");
  bad = value;
  bad.unknown.push_back(source.fields[0]);
  Require(ActionCodec::Encode(bad, sentinel) == GeneratedCodecResult::InvalidValue &&
              sentinel == old,
          "unknown collision");
  bad = value;
  bad.unknown = {{999, WireType::Bytes, Pattern(65536, 1)}};
  Require(ActionCodec::Encode(bad, sentinel) == GeneratedCodecResult::InvalidValue &&
              sentinel == old,
          "wire quota");
  bad = value;
  bad.unknown.clear();
  for (unsigned id = 100; id <= 352; ++id)
    bad.unknown.push_back({static_cast<std::uint16_t>(id), WireType::Bytes, {}});
  Require(ActionCodec::Encode(bad, sentinel) == GeneratedCodecResult::InvalidValue &&
              sentinel == old,
          "field quota");
  auto wrong = wire;
  wrong[4] ^= std::byte{1};
  Require(ActionCodec::DecodeWire(wrong, output) == GeneratedCodecResult::InvalidSnapshot &&
              Same(output, before),
          "exact schema");
  EmptyCodec::Value empty;
  empty.id = 1;
  empty.value.text = "x";
  Require(EmptyCodec::Encode(empty, sentinel) == GeneratedCodecResult::Capacity && sentinel == old,
          "zero capacity");
  unsigned encode_failures = 0, decode_failures = 0;
  bool encode_done = false, decode_done = false;
  for (long step = 0; step < 256; ++step) {
    auto input = Action(7, 128);
    input.value.text = std::string(512, 'x');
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
    input.value.text = std::string(512, 'x');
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
  Require(wire_encode_done && snapshot_decode_done && wire_encode_failures > 0 &&
              snapshot_decode_failures > 0,
          "all four generated entry points and alias staging allocation paths");
  Require(encode_done && decode_done && encode_failures > 0 && decode_failures > 0,
          "complete generated allocation sweeps exercised source/payload/opaque staging");
  // The UTF8 primitive itself publishes only after its string allocation succeeds.
  auto text_out = std::string(512, 'q');
  const auto text_before = text_out;
  allocation_failure_after = 0;
  bool failed = false;
  try {
    (void)generated_detail::Utf8(source.fields[3], text_out);
  } catch (const std::bad_alloc &) {
    failed = true;
  }
  allocation_failure_after = -1;
  Require(failed && text_out == text_before,
          "string allocation failure leaves primitive output unchanged");
  std::cout << "NETWORK_GENERATED_TEXT_LIMITS fields=1 bytes=1 required=1 malformed_utf8=1 "
               "canonical_bool=1 "
               "exact_schema=1 unknown_collision=1 scalar_length=1 noalloc_preflight=1 "
               "string_allocation=1 "
               "encode_allocation=1 decode_allocation=1 four_entrypoints=1 strong_output=1\n";
}
void Hex(std::span<const std::byte> bytes) {
  for (const auto b : bytes)
    std::cout << std::hex << std::setw(2) << std::setfill('0') << std::to_integer<unsigned>(b);
  std::cout << std::dec;
}
void Wire() {
  std::uint64_t id{};
  std::size_t size{};
  unsigned presence{}, enabled{};
  std::string text;
  auto digit = [](char c) -> unsigned {
    if (c >= '0' && c <= '9')
      return static_cast<unsigned>(c - '0');
    if (c >= 'a' && c <= 'f')
      return static_cast<unsigned>(c - 'a' + 10);
    throw std::runtime_error("wire hex digit");
  };
  while (std::cin >> id >> size >> presence >> enabled >> text) {
    auto value = Action(id, size);
    value.value.enabled = enabled != 0;
    value.value.text.clear();
    if (text != "-") {
      Require(text.size() % 2 == 0, "wire hex length");
      for (std::size_t n = 0; n < text.size(); n += 2)
        value.value.text.push_back(static_cast<char>((digit(text[n]) << 4) | digit(text[n + 1])));
    }
    value.present = {true, (presence & 1U) != 0, (presence & 2U) != 0, (presence & 4U) != 0};
    std::vector<std::byte> wire;
    Require(ActionCodec::EncodeWire(value, wire) == GeneratedCodecResult::None,
            "process actual member encoder");
    ActionCodec::Value decoded;
    Require(ActionCodec::DecodeWire(wire, decoded) == GeneratedCodecResult::None,
            "process actual typed decoder");
    std::cout << "{\"wire\":\"";
    Hex(wire);
    std::cout << "\",\"id\":" << decoded.id << ",\"sequence\":" << decoded.value.sequence
              << ",\"enabled\":" << decoded.value.enabled << ",\"text\":\"";
    Hex(TextBytes(decoded.value.text));
    std::cout << "\",\"present\":[" << decoded.present[0] << "," << decoded.present[1] << ","
              << decoded.present[2] << "," << decoded.present[3]
              << "],\"unknown\":" << decoded.unknown.size() << "}\n";
  }
}
} // namespace
int main(int argc, char **argv) {
  try {
    const std::string_view mode = argc > 1 ? argv[1] : "model";
    if (mode == "limits")
      Limits();
    else if (mode == "--wire")
      Wire();
    else {
      Require(mode == "model", "generated text mode");
      Model();
    }
  } catch (const std::exception &e) {
    allocation_failure_after = -1;
    std::cerr << e.what() << '\n';
    return 1;
  }
}
