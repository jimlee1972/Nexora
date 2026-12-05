#pragma once
#include "MessageChannelTestData.h"
namespace pacing_test {
using namespace message_test;
inline const SocketEndpoint Peer{"127.0.0.1", 5001};
inline std::vector<std::byte> Wire(unsigned kind, const Packet &packet = {}, std::uint64_t id = 0) {
  std::vector<std::byte> b{std::byte{'N'},
                           std::byte{'X'},
                           std::byte{'D'},
                           std::byte{1},
                           static_cast<std::byte>(kind),
                           static_cast<std::byte>(packet.channel),
                           static_cast<std::byte>(packet.semantics),
                           std::byte{0}};
  auto put = [&](std::uint64_t value, unsigned count) {
    for (unsigned n = 0; n < count; ++n)
      b.push_back(static_cast<std::byte>((value >> (8 * n)) & 255U));
  };
  put(id, 8);
  put(packet.sequence, 8);
  put(packet.payload.size(), 4);
  b.insert(b.end(), packet.payload.begin(), packet.payload.end());
  return b;
}
inline bool IsData(std::span<const std::byte> b) {
  return b.size() >= 28 && b[0] == std::byte{'N'} && b[1] == std::byte{'X'} &&
         b[2] == std::byte{'D'} && b[3] == std::byte{1} && b[4] == std::byte{1};
}
inline Packet Data(std::size_t bytes, std::uint64_t sequence, bool reliable = false) {
  return {7, reliable ? ChannelSemantics::ReliableOrdered : ChannelSemantics::Unreliable, sequence,
          Pattern(bytes, static_cast<unsigned>(sequence))};
}
inline DatagramTransportOptions Options(std::uint64_t rate = 1024, std::uint64_t burst = 1024) {
  DatagramTransportOptions o;
  o.data_bytes_per_second = rate;
  o.burst_data_bytes = burst;
  o.heartbeat_milliseconds = 60000;
  o.peer_timeout_milliseconds = 3600000;
  return o;
}
struct Write final {
  std::uint64_t time{};
  std::vector<std::byte> bytes;
};
struct FakeState final {
  std::uint64_t time{};
  std::size_t blocked{};
  bool open{true}, ready{true}, block_data{};
  std::deque<SocketDatagram> incoming;
  std::vector<Write> writes;
  void Inject(unsigned kind, std::uint64_t id, const Packet &packet = {}) {
    incoming.push_back({Peer, Wire(kind, packet, id)});
  }
  std::vector<Write> DataWrites() const {
    std::vector<Write> out;
    for (const auto &write : writes)
      if (IsData(write.bytes))
        out.push_back(write);
    return out;
  }
};
class FakeSocket final : public IDatagramSocket {
public:
  explicit FakeSocket(std::shared_ptr<FakeState> s) : state(std::move(s)) {}
  ~FakeSocket() override { Close(); }
  bool Bind(const SocketEndpoint &) override { return false; }
  bool SendTo(const SocketEndpoint &peer, std::span<const std::byte> bytes) override {
    Require(peer == Peer, "actual normalized paced peer");
    if (!state->open || !state->ready)
      return false;
    if (state->block_data && IsData(bytes)) {
      ++state->blocked;
      return false;
    }
    state->writes.push_back({state->time, {bytes.begin(), bytes.end()}});
    return true;
  }
  bool Poll(SocketDatagram &out) override {
    if (state->incoming.empty())
      return false;
    out = std::move(state->incoming.front());
    state->incoming.pop_front();
    return true;
  }
  void Advance(std::uint64_t now) override { state->time = now; }
  void Close() override { state->open = false; }
  bool IsOpen() const noexcept override { return state->open; }
  bool IsReady() const noexcept override { return state->open && state->ready; }
  std::optional<SocketEndpoint> LocalEndpoint() const override {
    return SocketEndpoint{"127.0.0.1", 5000};
  }

private:
  std::shared_ptr<FakeState> state;
};
struct Rig final {
  std::shared_ptr<FakeState> state = std::make_shared<FakeState>();
  std::unique_ptr<INetTransport> transport;
  explicit Rig(DatagramTransportOptions options = Options()) {
    transport = CreateDatagramTransport(std::make_unique<FakeSocket>(state), Peer, options);
    Require(bool(transport), "actual paced datagram factory");
  }
  void Tick(std::uint64_t time) { transport->Advance(time); }
  void Send(std::size_t bytes, std::uint64_t sequence, bool reliable = false) {
    Require(transport->Send(Data(bytes, sequence, reliable)), "bounded actual datagram admission");
  }
};
} // namespace pacing_test
