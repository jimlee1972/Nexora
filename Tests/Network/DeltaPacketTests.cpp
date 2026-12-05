#include "DeltaPacketTestData.h"
#include <iostream>
#include <limits>
#include <string>
#if defined(_WIN32)
#include <cstdio>
#include <fcntl.h>
#include <io.h>
#endif
using namespace delta_test;
namespace {
void Same(const DeltaPacket &a, const DeltaPacket &b) {
  Require(a.snapshot_id == b.snapshot_id && a.baseline_id == b.baseline_id &&
              a.full_snapshot == b.full_snapshot && a.bytes == b.bytes,
          "owning delta packet metadata/content");
}
void Model() {
  const auto schema = SmallSchema();
  const auto baseline = Small(100, 10);
  auto current = Small(101, 11);
  const auto delta = EncodeDelta(schema, current, &baseline);
  const std::vector<std::byte> golden{
      std::byte{0x4e}, std::byte{0x44}, std::byte{0x4c}, std::byte{0x54}, std::byte{0},
      std::byte{1},    std::byte{0},    std::byte{1},    std::byte{1},    std::byte{1},
      std::byte{0},    std::byte{0},    std::byte{0},    std::byte{11}};
  Require(delta.bytes == golden && !delta.full_snapshot,
          "existing known-only NDLT bytes unchanged");
  auto wire = EncodeDeltaPacket(schema, delta);
  Require(wire.size() == 52 && DeltaWireHeaderBytes == 38, "independent envelope extent");
  const std::array<unsigned, 38> header{0x4e, 0x44, 0x50, 0x31, 0x40, 0x30, 0x20, 0x10, 2,   0,
                                        0x0c, 0x18, 0x78, 0x8a, 0x9a, 0xde, 0x34, 0xa6, 101, 0,
                                        0,    0,    0,    0,    0,    0,    100,  0,    0,   0,
                                        0,    0,    0,    0,    14,   0,    0,    0};
  for (std::size_t i = 0; i < header.size(); ++i)
    Require(std::to_integer<unsigned>(wire[i]) == header[i],
            "independent exact NDP1/schema/hash/identity/length bytes");
  DeltaPacket decoded;
  Require(DecodeDeltaPacket(schema, wire, decoded) == DeltaWireError::None,
          "owning transport envelope");
  Same(delta, decoded);
  wire.clear();
  Snapshot recovered;
  Require(DecodeDelta(schema, decoded, &baseline, recovered) == DeltaError::None &&
              recovered == current,
          "ordinary delta applies after source destruction");
  DeltaPacket alias{0, 0, false, EncodeDeltaPacket(schema, delta)};
  Require(DecodeDeltaPacket(schema, alias.bytes, alias) == DeltaWireError::None,
          "self-aliasing owning output");
  Same(delta, alias);
  for (unsigned kind = 0; kind < 6; ++kind) {
    auto before = baseline, after = current;
    before.unknown_fields = {{90, WireType::Bytes, Pattern(5000, 1)}};
    after.unknown_fields = before.unknown_fields;
    if (kind == 0)
      after.unknown_fields[0].payload[4999] ^= std::byte{1};
    if (kind == 1)
      after.unknown_fields.clear();
    if (kind == 2)
      after.unknown_fields.push_back({91, WireType::Bytes, {}});
    if (kind == 3)
      after.unknown_fields[0] = {90, WireType::Unsigned, Integer(7)};
    if (kind == 4)
      before.unknown_fields.clear();
    if (kind == 5) {
      after.fields.push_back({91, WireType::Bytes, Pattern(100, 9)});
    }
    const auto packet = EncodeDelta(schema, after, &before);
    Require(packet.full_snapshot && packet.baseline_id == 0,
            "changed foreign fields cannot be silently dropped from legacy bitset");
    auto frame = EncodeDeltaPacket(schema, packet);
    Require(!frame.empty() && DecodeDeltaPacket(schema, frame, decoded) == DeltaWireError::None,
            "full fallback envelope");
    Require(DecodeDelta(schema, decoded, nullptr, recovered) == DeltaError::None &&
                recovered == Normalize(schema, after),
            "full fallback preserves exact unknown add/remove/type/data");
  }
  current.unknown_fields = {{90, WireType::Bytes, Pattern(5000, 2)}, {91, WireType::Bytes, {}}};
  auto previous = baseline;
  previous.unknown_fields = current.unknown_fields;
  std::ranges::reverse(current.unknown_fields);
  current.fields.push_back(current.unknown_fields.back());
  current.unknown_fields.pop_back();
  auto unchanged = EncodeDelta(schema, current, &previous);
  Require(!unchanged.full_snapshot && unchanged.bytes == golden,
          "foreign field order/container placement does not defeat compact delta");
  Require(DecodeDelta(schema, unchanged, &previous, recovered) == DeltaError::None &&
              recovered == Normalize(schema, current),
          "unchanged foreign baseline preserved");
  BaselineStore store(2);
  std::size_t missing = 0, count = 0, full_count = 0;
  for (std::size_t i = 0; i < 12; ++i) {
    auto data = Wire(i, false, 1);
    Require(!data.empty(), "large state-case wire");
    Check({1, i + 1, std::move(data)}, i, false, 1, store, missing, count);
    full_count += Full(i, 1);
  }
  Require(missing == 1 && count == 11 && full_count == 7,
          "bounded baseline eviction/missing refusal/explicit full recovery");
  std::cout << "NETWORK_DELTA_MODEL legacy_bytes=1 golden=1 schema_identity=1 unknown_changes=1 "
               "unknown_order=1 sparse=1 ownership=1 alias=1 baseline_missing=1 full_recovery=1 "
               "large=1\n";
}
void Limits() {
  const auto schema = SmallSchema();
  const auto base = Small(100, 10);
  const auto delta = EncodeDelta(schema, Small(101, 11), &base);
  const auto wire = EncodeDeltaPacket(schema, delta);
  const auto full_packet = EncodeDelta(schema, Small(102, 12), nullptr);
  const auto full = EncodeDeltaPacket(schema, full_packet);
  const DeltaPacket sentinel{777, 555, false, Pattern(32, 8)};
  auto refused = [&](const ReplicationSchema &s, std::span<const std::byte> bytes,
                     DeltaWireLimits limits, DeltaWireError error) {
    auto out = sentinel;
    Require(DecodeDeltaPacket(s, bytes, out, limits) == error, "strict wire refusal error");
    Same(out, sentinel);
  };
  for (std::size_t n = 0; n < full.size(); ++n)
    refused(schema, std::span(full).first(n), {}, DeltaWireError::Malformed);
  for (unsigned which = 0; which < 17; ++which) {
    auto bad = which >= 10 ? full : wire;
    if (which == 0)
      bad[0] ^= std::byte{1};
    if (which == 1)
      bad.push_back(std::byte{});
    if (which == 2)
      bad[34] ^= std::byte{1};
    if (which == 3)
      for (std::size_t n = 18; n < 26; ++n)
        bad[n] = std::byte{};
    if (which == 4)
      for (std::size_t n = 26; n < 34; ++n)
        bad[n] = std::byte{};
    if (which == 5)
      std::copy(bad.begin() + 18, bad.begin() + 26, bad.begin() + 26);
    if (which == 6)
      bad[38] ^= std::byte{1};
    if (which == 7)
      bad[42] = std::byte{2};
    if (which == 8)
      bad[45] |= std::byte{128};
    if (which == 9)
      bad[46] = std::byte{0};
    if (which == 10)
      bad[26] = std::byte{1};
    if (which == 11)
      bad[18] ^= std::byte{1};
    if (which == 12) {
      bad[69] = std::byte{0};
      bad[70] = std::byte{0};
    }
    if (which == 13) {
      bad[71] = std::byte{0};
      bad[72] = std::byte{0};
    }
    if (which == 14)
      bad[73] = std::byte{3};
    if (which == 15)
      bad[77] = std::byte{255};
    if (which == 16) {
      bad[79] = std::byte{1};
      bad[80] = std::byte{0};
    }
    refused(schema, bad, {}, DeltaWireError::Malformed);
  }
  for (auto at : {4U, 8U, 10U}) {
    auto bad = wire;
    bad[at] ^= std::byte{1};
    refused(schema, bad, {}, DeltaWireError::WrongSchema);
  }
  for (auto at : {47U, 51U, 53U}) {
    auto bad = full;
    bad[at] ^= std::byte{1};
    refused(schema, bad, {}, DeltaWireError::WrongSchema);
  }
  auto invalid = delta;
  invalid.full_snapshot = true;
  Require(EncodeDeltaPacket(schema, invalid).empty(),
          "struct flag cannot disagree with inner codec");
  invalid = full_packet;
  invalid.snapshot_id = 999;
  Require(EncodeDeltaPacket(schema, invalid).empty(),
          "outer identity cannot relabel full snapshot");
  auto wrong_required = Small(1, 1);
  wrong_required.fields.erase(wrong_required.fields.begin());
  Require(EncodeDeltaPacket(schema, EncodeDelta(schema, wrong_required, nullptr)).empty(),
          "full required-field absence refuses");
  ReplicationSchema oversized(1, 1, {});
  refused(oversized, wire, {}, DeltaWireError::InvalidSchema);
  for (auto limits : std::array{DeltaWireLimits{0, 256}, DeltaWireLimits{65537, 256},
                                DeltaWireLimits{65536, 0}, DeltaWireLimits{65536, 257}}) {
    refused(schema, wire, limits, DeltaWireError::InvalidLimits);
    Require(EncodeDeltaPacket(schema, delta, limits).empty(), "encoder limits");
  }
  refused(schema, wire, {wire.size() - 1, 256}, DeltaWireError::Capacity);
  refused(schema, wire, {65536, 1}, DeltaWireError::Capacity);
  auto foreign = Small(103, 13);
  foreign.unknown_fields = {{90, WireType::Bytes, {}}};
  refused(schema, EncodeDeltaPacket(schema, EncodeDelta(schema, foreign, nullptr)), {65536, 2},
          DeltaWireError::Capacity);
  const ReplicationSchema single{
      9, 1, {{1, WireType::Bytes, FieldCompatibility::Required, {}, "data"}}};
  Snapshot maximum{1, {{1, WireType::Bytes, Pattern(65458, 3)}}, {}};
  auto packet = EncodeDelta(single, maximum, nullptr);
  auto encoded = EncodeDeltaPacket(single, packet);
  Require(encoded.size() == 65536, "exact64KiB full envelope ceiling");
  DeltaPacket out;
  Require(DecodeDeltaPacket(single, encoded, out) == DeltaWireError::None, "exact maximum decode");
  maximum.fields[0].payload.push_back(std::byte{});
  Require(EncodeDeltaPacket(single, EncodeDelta(single, maximum, nullptr)).empty(),
          "one byte beyond64KiB refuses");
  std::vector<ReplicationField> fields;
  Snapshot many{1, {}, {}};
  for (std::uint16_t i = 1; i <= 256; ++i) {
    fields.push_back({i, WireType::Bytes, FieldCompatibility::Optional, {}, "field"});
    many.fields.push_back({i, WireType::Bytes, {}});
  }
  const ReplicationSchema schema256{10, 1, fields};
  encoded = EncodeDeltaPacket(schema256, EncodeDelta(schema256, many, nullptr));
  Require(!encoded.empty() && DecodeDeltaPacket(schema256, encoded, out) == DeltaWireError::None,
          "exact256 schema/full fields");
  many.unknown_fields = {{257, WireType::Bytes, {}}};
  Require(EncodeDeltaPacket(schema256, EncodeDelta(schema256, many, nullptr)).empty(),
          "257th decoded field rejected before publication");
  fields.push_back({257, WireType::Bytes, FieldCompatibility::Optional, {}, "extra"});
  const ReplicationSchema schema257{10, 1, fields};
  refused(schema257, encoded, {}, DeltaWireError::Capacity);
  std::cout << "NETWORK_DELTA_LIMITS framing=1 flags=1 schema=1 identities=1 required=1 padding=1 "
               "truncation=1 transactional=1 bytes65536=1 fields256=1 limits=1\n";
}
void Emit(std::string_view mode) {
  const auto schema = SmallSchema();
  const auto baseline = Small(100, 10);
  auto current = Small(mode == "foreign" ? 102 : 101, 11);
  if (mode == "foreign")
    current.unknown_fields = {{90, WireType::Bytes, {std::byte{0}, std::byte{255}}}};
  const auto packet = EncodeDelta(schema, current, mode == "full" ? nullptr : &baseline);
  const auto bytes = EncodeDeltaPacket(schema, packet);
  std::cout.write(reinterpret_cast<const char *>(bytes.data()),
                  static_cast<std::streamsize>(bytes.size()));
}
void Decode() {
  std::array<char, 65537> input{};
  std::cin.read(input.data(), static_cast<std::streamsize>(input.size()));
  const auto n = static_cast<std::size_t>(std::cin.gcount());
  DeltaPacket p;
  const auto result = DecodeDeltaPacket(SmallSchema(), std::as_bytes(std::span(input).first(n)), p);
  if (result != DeltaWireError::None) {
    std::cout << "REFUSED\n";
    return;
  }
  std::cout << "OK " << p.snapshot_id << ' ' << p.baseline_id << ' ' << p.full_snapshot << ' '
            << p.bytes.size() << '\n';
}
} // namespace
int main(int argc, char **argv) {
  try {
    const std::string_view mode = argc > 1 ? argv[1] : "model";
#if defined(_WIN32)
    if (mode == "--emit" || mode == "--decode") {
      // This process protocol compares exact wire bytes and LF replies. CRT text
      // translation must not rewrite output or treat incoming Ctrl-Z as EOF.
      Require(_setmode(_fileno(stdin), _O_BINARY) != -1 &&
                  _setmode(_fileno(stdout), _O_BINARY) != -1,
              "binary delta process standard streams");
    }
#endif
    if (mode == "--emit") {
      Require(argc == 3, "emission mode");
      Emit(argv[2]);
    } else if (mode == "--decode")
      Decode();
    else if (mode == "model")
      Model();
    else if (mode == "limits")
      Limits();
    else
      Require(false, "unknown delta mode");
    return 0;
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
