#pragma once
#include "Nexora/Network/MessageChannel.h"
#include "Nexora/Network/Replication.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <stdexcept>
#include <thread>
namespace message_test {
using namespace nexora::network;
inline void Require(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}
inline std::vector<std::byte> Pattern(std::size_t size, unsigned seed) {
  std::vector<std::byte> result(size);
  for (std::size_t i = 0; i < size; ++i)
    result[i] = static_cast<std::byte>((i * 37 + i / 251 + seed) & 255U);
  return result;
}
inline ReplicationSchema Schema() {
  return {7, 1, {{1, WireType::Bytes, FieldCompatibility::Required, {}, "blob"}}};
}
inline std::vector<std::byte> Payload(std::size_t index, bool server, unsigned epoch) {
  const unsigned seed = server ? 17 : 71;
  if (epoch == 2)
    return index == 0 ? Pattern(8192, seed + 99) : std::vector<std::byte>{};
  if (index == 0)
    return Pattern(65536, seed);
  if (index == 1)
    return {};
  if (index == 2) {
    const Snapshot source{server ? 1001ULL : 2001ULL,
                          {{1, WireType::Bytes, Pattern(50000, seed + 2)}},
                          {{999, WireType::Bytes, Pattern(5000, seed + 3)}}};
    return EncodeSnapshot(Schema(), source);
  }
  return Pattern(2049, seed + 4);
}
inline void Check(const ReliableMessage &message, std::size_t index, bool source_server,
                  unsigned epoch) {
  Require(message.id == index + 1 && message.epoch == epoch &&
              message.bytes == Payload(index, source_server, epoch),
          "complete owning large message identity/bytes");
  if (epoch == 1 && index == 2) {
    Snapshot decoded;
    Require(DecodeSnapshot(Schema(), message.bytes, decoded) == SnapshotError::None,
            "actual large replication snapshot decode");
    const unsigned seed = source_server ? 17 : 71;
    Require(decoded.id == (source_server ? 1001ULL : 2001ULL) &&
                decoded.fields ==
                    std::vector<SnapshotField>{{1, WireType::Bytes, Pattern(50000, seed + 2)}} &&
                decoded.unknown_fields ==
                    std::vector<SnapshotField>{{999, WireType::Bytes, Pattern(5000, seed + 3)}},
            "canonical replication known/unknown field preservation");
  }
}
// Independent wire writer used for malformed/golden framing and old-epoch injection.
inline Packet Frame(std::uint64_t epoch, std::uint64_t id, std::size_t total, std::size_t offset,
                    std::span<const std::byte> bytes) {
  Packet p;
  p.channel = 3;
  p.semantics = ChannelSemantics::ReliableOrdered;
  p.payload = {std::byte{'N'}, std::byte{'X'}, std::byte{'R'}, std::byte{'1'}};
  const std::array<std::uint64_t, 4> fields{epoch, id, total, offset};
  for (std::size_t n = 0; n < fields.size(); ++n)
    for (unsigned shift = 0; shift < (n < 2 ? 64U : 32U); shift += 8)
      p.payload.push_back(static_cast<std::byte>((fields[n] >> shift) & 255U));
  if (!bytes.empty())
    p.payload.insert(p.payload.end(), bytes.begin(), bytes.end());
  return p;
}
inline std::uint64_t Now() {
  return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                        std::chrono::steady_clock::now().time_since_epoch())
                                        .count());
}
template <class Step, class Done>
inline void Until(Step step, Done done, const char *message, std::uint64_t timeout = 10000) {
  const auto start = Now();
  while (!done()) {
    Require(Now() - start < timeout, message);
    step();
    std::this_thread::sleep_for(std::chrono::milliseconds{1});
  }
}
} // namespace message_test
