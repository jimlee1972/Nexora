#pragma once
#include "GeneratedRpcFixtureCodecs.h"
#include "RpcDispatchTestData.h"
namespace generated_rpc_test {
using namespace stream_test;
using rpc_test::ChannelOptions;
using rpc_test::ChannelState;
using rpc_test::EnvelopeSchema;
using rpc_test::Method;
using rpc_test::Options;
using rpc_test::Put;
using rpc_test::State;
using RegistryType = nexora::network::generated::TextRpcRegistry;
using ActionCodec = nexora::network::generated::RpcActionCodec;
using EmptyCodec = nexora::network::generated::RpcEmptyCodec;
inline constexpr std::uint64_t Registry = 12143888487525612278ULL;
inline std::span<const RpcMethod> Methods() { return RegistryType::Methods(); }
inline ActionCodec::Value Action(std::uint64_t id, std::size_t size = 4, bool server = true) {
  auto old = generated_text_test::Action(id, size, server);
  ActionCodec::Value result;
  result.id = old.id;
  result.value = std::move(old.value);
  result.present = old.present;
  result.unknown = std::move(old.unknown);
  return result;
}
inline bool Same(const ActionCodec::Value &a, const ActionCodec::Value &b) {
  return a.id == b.id && a.present == b.present && a.unknown == b.unknown &&
         a.value.body == b.value.body && a.value.sequence == b.value.sequence &&
         a.value.enabled == b.value.enabled && a.value.text == b.value.text;
}
inline GeneratedCodecResult Prepare(const RpcDispatchStream &stream, std::uint16_t method,
                                    NetworkEntityID target, const ActionCodec::Value &source,
                                    RpcCall &output) {
  switch (method) {
  case 11:
    return RegistryType::FromClient::Prepare(stream, target, source, output);
  case 12:
    return RegistryType::FromServer::Prepare(stream, target, source, output);
  case 31:
    return RegistryType::BothWays::Prepare(stream, target, source, output);
  default:
    return GeneratedCodecResult::InvalidValue;
  }
}
inline GeneratedCodecResult Decode(const RpcDispatchStream &stream, const RpcCall &source,
                                   ActionCodec::Value &output) {
  switch (source.method) {
  case 11:
    return RegistryType::FromClient::Decode(stream, source, output);
  case 12:
    return RegistryType::FromServer::Decode(stream, source, output);
  case 31:
    return RegistryType::BothWays::Decode(stream, source, output);
  default:
    return GeneratedCodecResult::InvalidSnapshot;
  }
}
inline RpcCall Call(std::uint64_t id, std::uint64_t epoch, std::size_t size, bool server,
                    const RpcDispatchStream &stream) {
  Require(epoch == stream.Epoch(), "caller explicitly agrees epoch");
  RpcCall result;
  Require(Prepare(stream, Method(id, server), {7, static_cast<std::uint32_t>(epoch)},
                  Action(id, size, server), result) == GeneratedCodecResult::None,
          "actual generated typed method Prepare");
  return result;
}
inline RpcCall ReferenceCall(std::uint64_t id, std::uint64_t epoch = 1, std::size_t size = 4,
                             bool server = true) {
  return {epoch,
          id,
          Registry,
          Method(id, server),
          {7, static_cast<std::uint32_t>(epoch)},
          generated_text_test::ReferenceEvent(id, epoch, size, server).payload};
}
inline void ValidateGeneratedCall(const RpcCall &call, bool server,
                                  const RpcDispatchStream &stream) {
  Require(call ==
              ReferenceCall(call.id, call.epoch, call.arguments.fields[0].payload.size(), server),
          "independent complete typed RPC registry-method-target-parameters");
  ActionCodec::Value decoded;
  Require(Decode(stream, call, decoded) == GeneratedCodecResult::None &&
              Same(decoded, Action(call.id, call.arguments.fields[0].payload.size(), server)),
          "actual generated method Decode typed values");
}
struct Pair final {
  TransportPair transports = CreateLoopbackTransportPair();
  Connection client_connection{*transports.client, {1, "rpc-dispatch"}, false},
      server_connection{*transports.server, {1, "rpc-dispatch"}, true};
  ReliableMessageChannel a, b;
  RpcDispatchStream client, server;
  std::uint64_t time{};
  explicit Pair(std::size_t slots = 8, RpcOptions options = Options(),
                std::span<const RpcMethod> definitions = Methods())
      : a(client_connection, 1, ChannelOptions(slots)),
        b(server_connection, 1, ChannelOptions(slots)),
        client(a, RpcRole::Client, definitions, options),
        server(b, RpcRole::Server, definitions, options) {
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
inline std::vector<std::byte> ReferenceWire(const RpcCall &call) {
  const auto &schema = call.method == 21 ? EmptyCodec::Schema() : ActionCodec::Schema();
  const auto arguments = EncodeSnapshot(schema, call.arguments);
  const Snapshot outer{call.id,
                       {{1, WireType::Unsigned, Integer(call.method)},
                        {2, WireType::Unsigned, Integer(call.registry)},
                        {3, WireType::Bytes, arguments}},
                       {}};
  const auto payload = EncodeSnapshot(EnvelopeSchema(), outer);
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
} // namespace generated_rpc_test
