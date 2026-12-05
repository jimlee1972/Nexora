#include "MessageChannelTestData.h"
#include <iostream>
#include <limits>
#include <string_view>
using namespace message_test;
namespace {
class Gate final : public INetTransport {
public:
  explicit Gate(std::unique_ptr<INetTransport> p) : transport(std::move(p)) {}
  bool Send(Packet p) override {
    if (!remaining)
      return false;
    if (!transport->Send(p))
      return false;
    --remaining;
    maximum_wire = std::max(maximum_wire, p.payload.size());
    return true;
  }
  bool Poll(Packet &p) override { return transport->Poll(p); }
  void Advance(std::uint64_t t) override { transport->Advance(t); }
  void Close() override { transport->Close(); }
  bool IsOpen() const noexcept override { return transport->IsOpen(); }
  std::size_t remaining{100000}, maximum_wire{};

private:
  std::unique_ptr<INetTransport> transport;
};
struct Pair {
  TransportPair transports = CreateLoopbackTransportPair();
  Gate gate{std::move(transports.client)};
  Connection client{gate, {1, "messages"}, false},
      server{*transports.server, {1, "messages"}, true};
  std::uint64_t time{};
  Pair() {
    Require(client.Connect(), "real Connection admission");
    for (unsigned i = 0; i < 10 && (client.State() != ConnectionState::Connected ||
                                    server.State() != ConnectionState::Connected);
         ++i)
      Tick();
    Require(client.State() == ConnectionState::Connected &&
                server.State() == ConnectionState::Connected,
            "real connected portable pair");
  }
  void Tick() {
    client.Tick(time);
    server.Tick(time++);
  }
  std::vector<Packet> Send(std::span<const std::byte> bytes) {
    ReliableMessageChannel sender(client);
    Require(sender.Queue(bytes), "owning actual fragment producer");
    std::vector<Packet> packets;
    do {
      sender.PumpSends();
      Tick();
      Packet p;
      while (server.Poll(p))
        packets.push_back(std::move(p));
    } while (sender.QueuedMessages());
    return packets;
  }
};
void Model() {
  Pair pair;
  ReliableMessageChannel tx(pair.client), rx(pair.server);
  auto input = Pattern(65536, 17);
  const auto expected = input;
  Require(tx.Queue(input), "maximum owning send");
  input.clear();
  pair.gate.remaining = 0;
  Require(tx.PumpSends() == 0 && tx.QueuedBytes() == 65536 && tx.QueuedMessages() == 1,
          "transport backpressure preserves whole TX reservation");
  pair.gate.remaining = 1;
  Require(tx.PumpSends() == 1 && tx.QueuedBytes() == 65536, "partial admission remains charged");
  pair.Tick();
  Packet first;
  Require(pair.server.Poll(first) && first.channel == 3 &&
              first.semantics == ChannelSemantics::ReliableOrdered &&
              first.payload == Frame(1, 1, 65536, 0, std::span(expected).first(934)).payload,
          "independent exact little-endian first fragment");
  Require(rx.Consume(first) == MessageConsumeResult::ClockUnavailable && !rx.HasAssembly(),
          "explicit caller clock prerequisite");
  Require(rx.Advance(0) && rx.Consume(first) == MessageConsumeResult::Accepted &&
              rx.BufferedBytes() == 65536 && !rx.TakeReady(),
          "one charged partial without publication");
  Require(rx.Consume(first) == MessageConsumeResult::Ignored,
          "identical prefix duplicate cannot republish");
  std::size_t offset = 934, fragments = 1;
  pair.gate.remaining = 100000;
  while (tx.QueuedMessages()) {
    Require(tx.PumpSends() <= 32, "bounded fragment admissions per pump");
    pair.Tick();
    Packet packet;
    while (pair.server.Poll(packet)) {
      const auto count = std::min<std::size_t>(934, expected.size() - offset);
      Require(
          packet.channel == 3 && packet.semantics == ChannelSemantics::ReliableOrdered &&
              packet.payload ==
                  Frame(1, 1, 65536, offset, std::span(expected).subspan(offset, count)).payload,
          "independent every fragment envelope/bytes/order");
      offset += count;
      ++fragments;
      Require(rx.Consume(packet) == (offset == expected.size() ? MessageConsumeResult::Complete
                                                               : MessageConsumeResult::Accepted),
              "contiguous full message only");
    }
  }
  Require(fragments == 71 && offset == 65536 &&
              pair.gate.maximum_wire <= MaximumDatagramPacketPayload && tx.QueuedBytes() == 0 &&
              !rx.HasAssembly(),
          "native MTU/full charge retirement");
  auto message = rx.TakeReady();
  Require(message && message->bytes == expected && message->id == 1 && message->epoch == 1 &&
              rx.BufferedBytes() == 0,
          "complete owning vector");
  Require(rx.Consume(first) == MessageConsumeResult::Ignored && !rx.TakeReady(),
          "late duplicate remains exact once");
  Require(tx.Queue({}) && tx.PumpSends() == 1, "empty message consumes one packet/identity");
  pair.Tick();
  Packet empty;
  Require(pair.server.Poll(empty) && empty.payload == Frame(1, 2, 0, 0, {}).payload &&
              rx.Consume(empty) == MessageConsumeResult::Complete,
          "empty wire and ordered message ID");
  auto zero = rx.TakeReady();
  Require(zero && zero->id == 2 && zero->bytes.empty(), "owning empty completion");
  const std::array control{std::byte{42}};
  Require(pair.client.Send(9, ChannelSemantics::ReliableOrdered, control),
          "unrelated routed channel");
  tx.PumpSends();
  pair.Tick();
  Packet other;
  Require(pair.server.Poll(other) && rx.Consume(other) == MessageConsumeResult::OtherChannel &&
              other.payload == std::vector<std::byte>(control.begin(), control.end()),
          "channel does not secretly poll unrelated traffic");
  Require(tx.Queue(expected), "next old epoch input");
  pair.gate.remaining = 1;
  Require(tx.PumpSends() == 1, "retain old partial");
  pair.Tick();
  Packet old;
  Require(pair.server.Poll(old) && rx.Consume(old) == MessageConsumeResult::Accepted,
          "old epoch assembly");
  pair.client.Disconnect();
  pair.gate.remaining = 100000;
  pair.Tick();
  Require(tx.Reset(2) && rx.Reset(2) && !rx.HasAssembly() && tx.QueuedBytes() == 0 &&
              rx.BufferedBytes() == 0,
          "explicit reconnect epoch clears all charges");
  Require(pair.client.Connect(), "reuse real Connection handshake");
  for (unsigned i = 0; i < 10 && (pair.client.State() != ConnectionState::Connected ||
                                  pair.server.State() != ConnectionState::Connected);
       ++i)
    pair.Tick();
  Require(pair.client.State() == ConnectionState::Connected &&
              pair.server.State() == ConnectionState::Connected,
          "fresh native wire2 session boundary");
  Require(rx.Advance(0) && rx.Consume(old) == MessageConsumeResult::StaleEpoch,
          "old application frame cannot allocate after reconnect");
  Require(tx.Queue(control) && tx.PumpSends() == 1, "fresh message retries with ID1");
  pair.Tick();
  Packet fresh;
  Require(pair.server.Poll(fresh) && rx.Consume(fresh) == MessageConsumeResult::Complete,
          "new epoch publication");
  auto recovered = rx.TakeReady();
  Require(recovered && recovered->epoch == 2 && recovered->id == 1, "fresh epoch IDs");
  Require(message->bytes == expected, "taken bytes outlive resets/source mutation");
  std::optional<ReliableMessage> survivor;
  {
    ReliableMessageChannel owner(pair.server, 7);
    Require(owner.Advance(0), "owned lifetime clock");
    const auto frame = Frame(7, 1, 65536, 0, std::span(expected).first(934));
    Require(owner.Consume(frame) == MessageConsumeResult::Accepted, "independent lifetime prefix");
    for (std::size_t at = 934; at < expected.size(); at += 934) {
      const auto n = std::min<std::size_t>(934, expected.size() - at);
      owner.Consume(Frame(7, 1, expected.size(), at, std::span(expected).subspan(at, n)));
    }
    survivor = owner.TakeReady();
  }
  Require(survivor && survivor->bytes == expected &&
              pair.server.State() == ConnectionState::Connected,
          "owning publication survives owner destruction without closing connection");
  std::cout
      << "NETWORK_MESSAGE_MODEL actual_connection=1 golden=1 fragments71=1 mtu=1 pump32=1 copied=1 "
         "full_charge=1 empty=1 duplicates=1 routing=1 reconnect=1 epoch=1 ownership=1\n";
}
void Limits() {
  Pair pair;
  const auto bytes = Pattern(65536, 91);
  const auto packets = pair.Send(bytes);
  Require(packets.size() == 71, "actual source fragments");
  for (unsigned which = 0; which < 12; ++which) {
    ReliableMessageChannel rx(pair.server);
    Require(rx.Advance(100), "fresh clock");
    auto p = packets[0];
    if (which == 0)
      p.semantics = ChannelSemantics::Unreliable;
    if (which == 1)
      p.payload[0] ^= std::byte{1};
    if (which == 2)
      p.payload.resize(27);
    if (which == 3)
      p.payload.push_back(std::byte{});
    if (which == 4)
      for (std::size_t i = 12; i < 20; ++i)
        p.payload[i] = std::byte{};
    if (which == 5)
      p.payload[22] = std::byte{2};
    if (which == 6)
      p.payload[24] = std::byte{1};
    if (which == 7)
      p.payload[27] = std::byte{1};
    if (which == 8)
      p.payload.pop_back();
    if (which == 9) {
      p = packets.back();
      p.payload.push_back(std::byte{});
    }
    if (which == 10)
      p = Frame(1, 1, 0, 1, {});
    if (which == 11)
      p = Frame(1, 1, 65536, 65536, {});
    Require(rx.Consume(p) == MessageConsumeResult::Malformed && !rx.HasAssembly() &&
                !rx.TakeReady() && rx.BufferedBytes() == 0,
            "malformed frame has no partial publication/allocation charge");
  }
  ReliableMessageChannel rx(pair.server);
  Require(rx.Advance(100), "clock");
  auto future = packets[0];
  future.payload[12] = std::byte{2};
  Require(rx.Consume(future) == MessageConsumeResult::OutOfOrder &&
              rx.Consume(packets[1]) == MessageConsumeResult::OutOfOrder && !rx.HasAssembly(),
          "future message/gap cannot overtake expected identity");
  Require(rx.Consume(packets[0]) == MessageConsumeResult::Accepted, "valid prefix");
  auto conflict = packets[0];
  conflict.payload.back() ^= std::byte{1};
  Require(rx.Consume(conflict) == MessageConsumeResult::Malformed && rx.BufferedBytes() == 65536,
          "conflicting duplicate preserves retained prefix");
  auto mismatch = Frame(1, 1, 65535, 934, std::span(bytes).subspan(934, 934));
  Require(rx.Consume(mismatch) == MessageConsumeResult::Malformed &&
              rx.Consume(packets[2]) == MessageConsumeResult::OutOfOrder,
          "changed total/gap preserves prefix");
  for (std::size_t i = 1; i < packets.size(); ++i)
    rx.Consume(packets[i]);
  auto complete = rx.TakeReady();
  Require(complete && complete->bytes == bytes,
          "all refused prefix operations leave exact content");
  ReliableMessageChannel capacity(pair.server);
  Require(capacity.Advance(0), "capacity clock");
  auto feed = [&](std::uint64_t id) {
    for (std::size_t index = 0; index < packets.size(); ++index) {
      auto p = packets[index];
      p.payload[12] = static_cast<std::byte>(id);
      Require(capacity.Consume(p) == (index + 1 == packets.size() ? MessageConsumeResult::Complete
                                                                  : MessageConsumeResult::Accepted),
              "full byte quota fixture");
    }
  };
  feed(1);
  feed(2);
  auto third = packets[0];
  third.payload[12] = std::byte{3};
  Require(capacity.BufferedBytes() == 131072 &&
              capacity.Consume(third) == MessageConsumeResult::Backpressure &&
              !capacity.HasAssembly(),
          "128KiB ready quota retains retry packet");
  Require(capacity.TakeReady().has_value() &&
              capacity.Consume(third) == MessageConsumeResult::Accepted &&
              capacity.BufferedBytes() == 131072,
          "ready plus full assembly share aggregate128KiB");
  ReliableMessageChannel timeout(pair.server);
  Require(timeout.Advance(100) && timeout.Consume(packets[0]) == MessageConsumeResult::Accepted &&
              timeout.Advance(5099) && timeout.Consume(packets[0]) == MessageConsumeResult::Ignored,
          "duplicate does not renew fixed deadline");
  Require(timeout.Advance(5100) && timeout.ExpiredMessages() == 1 && !timeout.HasAssembly() &&
              timeout.BufferedBytes() == 0 &&
              timeout.Consume(packets[1]) == MessageConsumeResult::Ignored,
          "timeout retires one identity and charge");
  Require(timeout.Consume(future) == MessageConsumeResult::Accepted && !timeout.Advance(5099) &&
              timeout.HasAssembly() && timeout.Advance(std::numeric_limits<std::uint64_t>::max()) &&
              !timeout.HasAssembly(),
          "nondecreasing clock and overflow-free expiration");
  Require(timeout.Reset(std::numeric_limits<std::uint64_t>::max()) && !timeout.Reset(1) &&
              !timeout.Reset(0) && timeout.Advance(std::numeric_limits<std::uint64_t>::max()),
          "terminal application epoch refuses wrapping");
  auto terminal = packets[0];
  for (std::size_t i = 4; i < 12; ++i)
    terminal.payload[i] = std::byte{255};
  Require(timeout.Consume(terminal) == MessageConsumeResult::Accepted &&
              timeout.Advance(std::numeric_limits<std::uint64_t>::max()) && timeout.HasAssembly(),
          "near-MAX clock does not fabricate elapsed timeout");
  ReliableMessageChannel slots(pair.server);
  Require(slots.Advance(0), "slot clock");
  for (std::uint64_t id = 1; id <= 8; ++id)
    Require(slots.Consume(Frame(1, id, 0, 0, {})) == MessageConsumeResult::Complete,
            "eight empty messages occupy eight slots");
  auto ninth = Frame(1, 9, 0, 0, {});
  Require(slots.Consume(ninth) == MessageConsumeResult::Backpressure &&
              slots.ReadyMessages() == 8 && slots.TakeReady().has_value() &&
              slots.Consume(ninth) == MessageConsumeResult::Complete,
          "empty-message backpressure and exact retry");
  ReliableMessageChannel tx(pair.client);
  pair.gate.remaining = 0;
  Require(!tx.Queue(Pattern(65537, 0)) && tx.QueuedMessages() == 0,
          "single message hard byte ceiling");
  Require(tx.Queue(bytes) && tx.Queue(bytes) && !tx.Queue(std::array{std::byte{1}}) &&
              tx.QueuedBytes() == 131072 && tx.PumpSends() == 0 && !tx.Reset(1),
          "TX full byte bound/stopped admission/failed reset");
  Require(tx.Reset(2), "clear TX byte charges");
  for (unsigned i = 0; i < 8; ++i)
    Require(tx.Queue({}), "eight TX slots");
  Require(!tx.Queue({}) && tx.QueuedMessages() == 8, "ninth empty TX refusal");
  for (unsigned which = 0; which < 8; ++which) {
    MessageChannelOptions o;
    if (which == 0)
      o.maximum_message_bytes = 0;
    if (which == 1)
      o.maximum_message_bytes = 65537;
    if (which == 2)
      o.maximum_queued_bytes = 65535;
    if (which == 3)
      o.maximum_queued_bytes = 131073;
    if (which == 4)
      o.maximum_queued_messages = 9;
    if (which == 5)
      o.maximum_fragments_per_pump = 65;
    if (which == 6)
      o.assembly_timeout_milliseconds = 0;
    if (which == 7)
      o.assembly_timeout_milliseconds = 60001;
    bool threw = false;
    try {
      ReliableMessageChannel invalid(pair.client, 1, o);
    } catch (const std::invalid_argument &) {
      threw = true;
    }
    Require(threw, "invalid constructor bounds");
  }
  std::cout
      << "NETWORK_MESSAGE_LIMITS framing=1 gaps=1 prefix_rollback=1 bytes128k=1 slots8=1 empty=1 "
         "timeout=1 duplicates_no_renew=1 clock=1 epoch_max=1 tx_backpressure=1 constructor=1\n";
}
} // namespace
int main(int argc, char **argv) {
  try {
    if (argc == 1 || std::string_view(argv[1]) == "model")
      Model();
    else if (std::string_view(argv[1]) == "limits")
      Limits();
    else
      Require(false, "unknown message mode");
    return 0;
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
