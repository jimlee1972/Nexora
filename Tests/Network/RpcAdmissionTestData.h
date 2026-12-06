#pragma once
#include "GeneratedRpcTestData.h"
namespace rpc_admission_test {
using namespace stream_test;
using generated_rpc_test::Action;
using generated_rpc_test::ActionCodec;
using generated_rpc_test::Call;
using generated_rpc_test::Decode;
using generated_rpc_test::EmptyCodec;
using generated_rpc_test::Methods;
using generated_rpc_test::ReferenceCall;
using generated_rpc_test::ReferenceWire;
using generated_rpc_test::Registry;
using generated_rpc_test::RegistryType;
using generated_rpc_test::Same;
using generated_rpc_test::ValidateGeneratedCall;
using rpc_test::ChannelOptions;
using rpc_test::ChannelState;
using rpc_test::Method;
using rpc_test::Options;
using rpc_test::Put;
using rpc_test::State;
inline std::span<const RpcAdmissionRule> Rules() {
  static constexpr std::array rules{RpcAdmissionRule{31, {1, 1}, {65536, 65536}},
                                    RpcAdmissionRule{0, {2, 1}, {65536, 65536}}};
  return rules;
}
struct BudgetSnapshot final {
  std::uint64_t clock{};
  std::size_t count{};
  std::array<RpcAdmissionState, 65> states{};
  friend bool operator==(const BudgetSnapshot &, const BudgetSnapshot &) = default;
};
inline BudgetSnapshot Budget(const RpcDispatchStream &stream) noexcept {
  BudgetSnapshot result;
  result.clock = stream.AdmissionClock();
  result.count = stream.AdmissionRules().size();
  for (std::size_t n = 0; n < result.count; ++n)
    result.states[n] = *stream.AdmissionState(stream.AdmissionRules()[n].method);
  return result;
}
struct Pair final {
  TransportPair transports = CreateLoopbackTransportPair();
  Connection client_connection{*transports.client, {1, "rpc-dispatch"}, false},
      server_connection{*transports.server, {1, "rpc-dispatch"}, true};
  ReliableMessageChannel a, b;
  RpcDispatchStream client, server;
  std::uint64_t time{};
  explicit Pair(std::span<const RpcAdmissionRule> receive = Rules(),
                std::span<const RpcAdmissionRule> reverse = {}, std::size_t slots = 8,
                RpcOptions options = Options(), std::span<const RpcMethod> definitions = Methods())
      : a(client_connection, 1, ChannelOptions(slots)),
        b(server_connection, 1, ChannelOptions(slots)),
        client(a, RpcRole::Client, definitions, options, reverse),
        server(b, RpcRole::Server, definitions, options, receive) {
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
} // namespace rpc_admission_test
