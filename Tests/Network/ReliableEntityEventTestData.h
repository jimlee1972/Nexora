#pragma once
#include "Nexora/Network/ReliableEntityEvents.h"
#include "SnapshotStreamTestData.h"
namespace event_test {
using namespace stream_test;
inline ReplicationSchema EventSchema() {
  return {0x31564552,
          1,
          {{1, WireType::Bytes, FieldCompatibility::Required, {}, "body"},
           {2, WireType::Unsigned, FieldCompatibility::Optional, {}, "sequence"}}};
}
inline ReliableEntityEvent Event(std::uint64_t id, std::uint64_t epoch = 1, std::size_t size = 4,
                                 bool server = true) {
  return {epoch,
          id,
          {7, static_cast<std::uint32_t>(epoch)},
          {id,
           {{1, WireType::Bytes, Pattern(size, (server ? 17U : 71U) + static_cast<unsigned>(id))},
            {2, WireType::Unsigned, Integer(id)}},
           {{999, WireType::Bytes, {std::byte{0xab}, std::byte{0xcd}}}}}};
}
inline ReliableEntityEventOptions EventOptions(std::size_t slots = 2, std::size_t bytes = 131072,
                                               std::size_t wire = 65536) {
  ReliableEntityEventOptions o;
  o.maximum_pending_events = slots;
  o.maximum_pending_bytes = bytes;
  o.maximum_wire_bytes = wire;
  return o;
}
struct EventPair final {
  Portable transport;
  ReliableEntityEventStream sender, receiver;
  explicit EventPair(ReliableEntityEventOptions options = EventOptions())
      : sender(transport.a, EventSchema(), options), receiver(transport.b, EventSchema(), options) {
  }
};
inline auto Stats(const ReliableEntityEventStream &s) {
  return std::array<std::uint64_t, 10>{s.Epoch(),         s.LastSubmitted(),    s.LastReceived(),
                                       s.LastCommitted(), s.LastAcknowledged(), s.PendingCommit(),
                                       s.PendingEvents(), s.TransmitBytes(),    s.ReceiveBytes(),
                                       s.HasEvent()};
}
inline auto ChannelStats(const ReliableMessageChannel &c) {
  return std::array<std::uint64_t, 6>{c.Epoch(),         c.QueuedBytes(),   c.QueuedMessages(),
                                      c.BufferedBytes(), c.ReadyMessages(), c.HasAssembly()};
}
inline std::vector<std::byte> CommitBytes(std::uint64_t epoch, std::uint64_t id) {
  std::vector<std::byte> b{std::byte{'N'}, std::byte{'R'}, std::byte{'C'}, std::byte{'1'}};
  for (auto v : {epoch, id})
    for (unsigned n = 0; n < 8; ++n)
      b.push_back(static_cast<std::byte>((v >> (8 * n)) & 255U));
  return b;
}
inline void Put(std::vector<std::byte> &b, std::size_t offset, std::uint64_t value,
                unsigned count) {
  for (unsigned n = 0; n < count; ++n)
    b[offset + n] = static_cast<std::byte>((value >> (8 * n)) & 255U);
}
inline ReliableEntityEvent Take(ReliableEntityEventStream &receiver,
                                const ReliableEntityEvent &expected) {
  auto event = receiver.TakeEvent();
  Require(event && *event == expected, "complete owning event target/epoch/id/known/opaque bytes");
  return std::move(*event);
}
inline void Commit(EventPair &p, std::uint64_t epoch, std::uint64_t id) {
  Require(p.receiver.Commit(epoch, id) == EntityEventCommitResult::Accepted,
          "explicit application commit ACK queued");
  Require(p.sender.Consume(p.transport.Transfer(false)) == EntityEventConsumeResult::Acknowledged,
          "actual remote application commit ACK");
}
} // namespace event_test
