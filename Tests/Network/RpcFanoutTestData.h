#pragma once
#include "GeneratedRpcTestData.h"
#include "Nexora/Network/RpcFanout.h"
namespace rpc_fanout_test {
using namespace generated_rpc_test;
inline std::size_t Charge(const RpcCall &call) {
  std::size_t result = 125;
  for (const auto *fields : {&call.arguments.fields, &call.arguments.unknown_fields})
    for (const auto &field : *fields)
      result += 7 + field.payload.size();
  return result;
}
inline RpcFanoutEvent Attempt(RpcFanout &fanout) {
  Require(fanout.Pump() == RpcFanoutPumpResult::Published, "one explicit RPC fanout attempt");
  auto event = fanout.TakeEvent();
  Require(bool(event), "one owning RPC fanout attempt event");
  return *event;
}
inline auto SchedulerState(const RpcFanout &s) {
  return std::array<std::uint64_t, 4>{s.LastCycle(), s.Remaining(), s.SourceBytes(), s.HasEvent()};
}
inline RpcFanoutEvent Expected(std::uint64_t cycle, ConnectionID peer, const RpcCall &call,
                               std::uint64_t epoch, unsigned attempt, RpcSubmitResult result,
                               bool retry = false) {
  return {cycle,       peer,        call.epoch, call.id, call.registry, epoch,
          call.target, call.method, attempt,    result,  retry};
}
inline RpcCall Deliver(Pair &pair, bool forward = true) {
  auto &receiver = forward ? pair.server : pair.client;
  auto message = pair.Transfer(forward);
  Require(receiver.Consume(message, true) == RpcConsumeResult::CallReady,
          "actual frozen RPC delivered to independent receiver");
  auto call = receiver.TakeCall();
  Require(bool(call), "actual owning RPC Take");
  ValidateGeneratedCall(*call, !forward, receiver);
  Require(receiver.Commit(call->epoch, call->id) == EntityEventCommitResult::Accepted,
          "explicit host typed handling commit");
  return std::move(*call);
}
inline void Confirm(Pair &pair, bool forward = true) {
  auto ack = pair.Transfer(!forward);
  auto &sender = forward ? pair.client : pair.server;
  Require(sender.Consume(ack) == RpcConsumeResult::Acknowledged, "exact actual per-peer RPC ACK");
}
} // namespace rpc_fanout_test
