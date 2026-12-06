#pragma once
#include "GeneratedTextTestData.h"
#include "Nexora/Network/RpcDispatch.h"
namespace rpc_test {
using namespace generated_text_test;
inline constexpr std::uint64_t Registry = 2773469689191780579ULL;
inline const ReplicationSchema &ScalarSchema() {
  static const ReplicationSchema schema{
      0x31504341, 1, {{1, WireType::Unsigned, FieldCompatibility::Optional, {}, "value"}}};
  return schema;
}
inline const ReplicationSchema &EnvelopeSchema() {
  static const ReplicationSchema schema{
      0x31435052,
      1,
      {{1, WireType::Unsigned, FieldCompatibility::Required, {}, "method"},
       {2, WireType::Unsigned, FieldCompatibility::Required, {}, "registry"},
       {3, WireType::Bytes, FieldCompatibility::Required, {}, "arguments"}}};
  return schema;
}
inline const std::vector<RpcMethod> &Methods() {
  static const std::vector<RpcMethod> definitions{
      {31, RpcDirection::Both, false, 0x33445566778899aaULL, ActionCodec::Schema()},
      {11, RpcDirection::ClientToServer, true, 0x1122334455667788ULL, ActionCodec::Schema()},
      {21, RpcDirection::Both, false, 0x445566778899aabbULL, ScalarSchema()},
      {12, RpcDirection::ServerToClient, false, 0x2233445566778899ULL, ActionCodec::Schema()}};
  return definitions;
}
inline RpcOptions Options(std::size_t calls = 2) {
  RpcOptions o;
  o.maximum_pending_calls = calls;
  return o;
}
inline std::uint16_t Method(std::uint64_t id, bool server) {
  return id % 2 == 0 ? 31 : (server ? 12 : 11);
}
inline RpcCall Call(std::uint64_t id, std::uint64_t epoch = 1, std::size_t size = 4,
                    bool server = true) {
  Snapshot arguments;
  Require(ActionCodec::Encode(Action(id, size, server), arguments) == GeneratedCodecResult::None,
          "actual generated bool/UTF8 RPC source arguments");
  return {epoch,
          id,
          Registry,
          Method(id, server),
          {7, static_cast<std::uint32_t>(epoch)},
          std::move(arguments)};
}
inline RpcCall ReferenceCall(std::uint64_t id, std::uint64_t epoch = 1, std::size_t size = 4,
                             bool server = true) {
  return {epoch,
          id,
          Registry,
          Method(id, server),
          {7, static_cast<std::uint32_t>(epoch)},
          ReferenceEvent(id, epoch, size, server).payload};
}
inline void ValidateGeneratedCall(const RpcCall &call, bool server) {
  Require(call ==
              ReferenceCall(call.id, call.epoch, call.arguments.fields[0].payload.size(), server),
          "independent complete RPC identity/registry/method/target/parameter bytes");
  ActionCodec::Value decoded;
  Require(ActionCodec::Decode(call.arguments, decoded) == GeneratedCodecResult::None &&
              Same(decoded, Action(call.id, call.arguments.fields[0].payload.size(), server)),
          "actual generated RPC arguments typed Boolean/UTF8 roundtrip");
}
inline MessageChannelOptions ChannelOptions(std::size_t slots = 8) {
  MessageChannelOptions o;
  o.maximum_queued_messages = slots;
  return o;
}
struct Pair final {
  TransportPair transports = CreateLoopbackTransportPair();
  Connection client_connection{*transports.client, {1, "rpc-dispatch"}, false},
      server_connection{*transports.server, {1, "rpc-dispatch"}, true};
  ReliableMessageChannel a, b;
  RpcDispatchStream client, server;
  std::uint64_t time{};
  explicit Pair(std::size_t slots = 8, RpcOptions options = Options())
      : a(client_connection, 1, ChannelOptions(slots)),
        b(server_connection, 1, ChannelOptions(slots)),
        client(a, RpcRole::Client, Methods(), options),
        server(b, RpcRole::Server, Methods(), options) {
    Require(client_connection.Connect(), "actual RPC handshake");
    for (unsigned n = 0; n < 10 && (client_connection.State() != ConnectionState::Connected ||
                                    server_connection.State() != ConnectionState::Connected);
         ++n)
      Tick();
    Require(client_connection.State() == ConnectionState::Connected &&
                server_connection.State() == ConnectionState::Connected,
            "connected RPC pair");
  }
  void Tick() {
    client_connection.Tick(time);
    server_connection.Tick(time++);
  }
  ReliableMessage Transfer(bool forward = true) {
    auto &from = forward ? a : b;
    auto &to = forward ? b : a;
    auto &connection = forward ? server_connection : client_connection;
    if (auto ready = to.TakeReady())
      return std::move(*ready);
    for (unsigned n = 0; n < 2000; ++n) {
      Require(a.Advance(time) && b.Advance(time), "explicit RPC channel clocks");
      from.PumpSends();
      Tick();
      Packet packet;
      while (connection.Poll(packet)) {
        const auto r = to.Consume(packet);
        Require(r == MessageConsumeResult::Accepted || r == MessageConsumeResult::Complete ||
                    r == MessageConsumeResult::Ignored,
                "real RPC reliable fragment route");
      }
      if (auto ready = to.TakeReady())
        return std::move(*ready);
    }
    throw std::runtime_error("RPC transfer deadline");
  }
};
inline auto State(const RpcDispatchStream &s) {
  return std::array<std::uint64_t, 13>{static_cast<unsigned>(s.Role()),
                                       s.RegistryHash(),
                                       s.Epoch(),
                                       s.LastSubmitted(),
                                       s.LastReceived(),
                                       s.LastCommitted(),
                                       s.LastAcknowledged(),
                                       s.PendingCommit(),
                                       s.PendingCalls(),
                                       s.TransmitBytes(),
                                       s.ReceiveBytes(),
                                       s.HasCall(),
                                       s.Methods().size()};
}
inline auto ChannelState(const ReliableMessageChannel &s) {
  return std::array<std::uint64_t, 6>{s.Epoch(),         s.QueuedBytes(),   s.QueuedMessages(),
                                      s.ReadyMessages(), s.BufferedBytes(), s.HasAssembly()};
}
inline void Put(std::vector<std::byte> &bytes, std::size_t at, std::uint64_t value,
                unsigned width) {
  Require(at <= bytes.size() && width <= bytes.size() - at, "reference RPC mutation offset");
  for (unsigned n = 0; n < width; ++n)
    bytes[at + n] = static_cast<std::byte>((value >> (8 * n)) & 255U);
}
inline std::vector<std::byte> ReferenceWire(const RpcCall &call) {
  const auto &schema = call.method == 21 ? ScalarSchema() : ActionCodec::Schema();
  const auto arguments = EncodeSnapshot(schema, call.arguments);
  const Snapshot envelope{call.id,
                          {{1, WireType::Unsigned, Integer(call.method)},
                           {2, WireType::Unsigned, Integer(call.registry)},
                           {3, WireType::Bytes, arguments}},
                          {}};
  const auto payload = EncodeSnapshot(EnvelopeSchema(), envelope);
  std::vector<std::byte> bytes(32 + payload.size());
  bytes[0] = std::byte{'N'};
  bytes[1] = std::byte{'R'};
  bytes[2] = std::byte{'E'};
  bytes[3] = std::byte{'1'};
  Put(bytes, 4, call.epoch, 8);
  Put(bytes, 12, call.id, 8);
  Put(bytes, 20, call.target.index, 4);
  Put(bytes, 24, call.target.generation, 4);
  Put(bytes, 28, payload.size(), 4);
  std::copy(payload.begin(), payload.end(), bytes.begin() + 32);
  return bytes;
}
inline ReliableMessage Message(const RpcCall &call) {
  return {call.epoch, 17, ReferenceWire(call)};
}
} // namespace rpc_test
