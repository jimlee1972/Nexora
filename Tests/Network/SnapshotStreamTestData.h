#pragma once
#include "DeltaPacketTestData.h"
#include "Nexora/Network/SnapshotStream.h"
namespace stream_test {
using namespace delta_test;
inline std::vector<std::byte> Reply(bool request, std::uint64_t id) {
  std::vector<std::byte> b{std::byte{'N'}, std::byte{'R'},
                           request ? std::byte{'R'} : std::byte{'A'}, std::byte{'1'}};
  for (unsigned n = 0; n < 8; ++n)
    b.push_back(static_cast<std::byte>((id >> (8 * n)) & 255U));
  return b;
}
inline Snapshot StreamState(unsigned index, bool server, unsigned epoch = 1) {
  const unsigned seed = (server ? 17 : 71) + (epoch == 2 ? 100 : 0);
  Snapshot s{std::uint64_t(epoch) * 1000 + index,
             {{1, WireType::Bytes, Pattern(30000, seed)}, {2, WireType::Unsigned, Integer(index)}},
             {}};
  if (index < 6)
    s.unknown_fields = {{999, WireType::Bytes, Pattern(4000, seed + (index == 5 ? 1 : 0))}};
  else if (index >= 7)
    s.unknown_fields = {{999, WireType::Unsigned, Integer(seed)}};
  if (index >= 8)
    s.unknown_fields.push_back({1000, WireType::Bytes, {}});
  if (index == 9) {
    s.fields.insert(s.fields.begin(), s.unknown_fields.begin(), s.unknown_fields.end());
    s.unknown_fields.clear();
    std::ranges::reverse(s.fields);
  }
  return s;
}
inline bool IsFull(unsigned index, unsigned epoch = 1) {
  return index == 0 || (epoch == 1 && (index == 3 || (index >= 5 && index <= 8) || index == 11));
}
inline void CheckState(const Snapshot &snapshot, bool server, unsigned epoch = 1) {
  Require(snapshot.id >= std::uint64_t(epoch) * 1000, "snapshot stream output epoch namespace");
  const auto index = static_cast<unsigned>(snapshot.id - std::uint64_t(epoch) * 1000);
  Require(snapshot == Normalize(LargeSchema(), StreamState(index, server, epoch)),
          "complete independent known/foreign stream state");
}
struct Portable final {
  TransportPair transports = CreateLoopbackTransportPair();
  Connection client{*transports.client, {1, "snapshot-stream"}, false},
      server{*transports.server, {1, "snapshot-stream"}, true};
  ReliableMessageChannel a{client}, b{server};
  std::uint64_t time{};
  Portable() {
    Require(client.Connect(), "actual portable stream handshake");
    for (unsigned n = 0; n < 10 && (client.State() != ConnectionState::Connected ||
                                    server.State() != ConnectionState::Connected);
         ++n)
      Tick();
    Require(client.State() == ConnectionState::Connected &&
                server.State() == ConnectionState::Connected,
            "connected portable stream pair");
  }
  void Tick() {
    client.Tick(time);
    server.Tick(time++);
  }
  ReliableMessage Transfer(bool forward = true) {
    auto &from = forward ? a : b;
    auto &to = forward ? b : a;
    auto &connection = forward ? server : client;
    if (auto ready = to.TakeReady())
      return std::move(*ready);
    for (unsigned n = 0; n < 1000; ++n) {
      Require(a.Advance(time) && b.Advance(time), "explicit stream channel clocks");
      from.PumpSends();
      Tick();
      Packet p;
      while (connection.Poll(p)) {
        const auto result = to.Consume(p);
        Require(result == MessageConsumeResult::Accepted ||
                    result == MessageConsumeResult::Complete ||
                    result == MessageConsumeResult::Ignored,
                "actual portable fragment route");
      }
      if (auto ready = to.TakeReady())
        return std::move(*ready);
    }
    throw std::runtime_error("portable stream message deadline");
  }
};
} // namespace stream_test
