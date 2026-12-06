#include "GeneratedRpcTestData.h"
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <limits>
#include <new>
#include <string_view>
namespace {
long allocation_failure_after = -1;
}
// Test-only, caller-thread allocation failure injection. The stream fixtures create no workers.
#if defined(__GNUC__)
__attribute__((visibility("default")))
#endif
void *operator new(std::size_t size) {
  if (allocation_failure_after == 0) {
    allocation_failure_after = -1;
    throw std::bad_alloc();
  }
  if (allocation_failure_after > 0)
    --allocation_failure_after;
  if (auto *p = std::malloc(size ? size : 1))
    return p;
  throw std::bad_alloc();
}
void *operator new[](std::size_t size) { return ::operator new(size); }
void operator delete(void *p) noexcept { std::free(p); }
void operator delete[](void *p) noexcept { std::free(p); }
void operator delete(void *p, std::size_t) noexcept { std::free(p); }
void operator delete[](void *p, std::size_t) noexcept { std::free(p); }
using namespace generated_rpc_test;
namespace {
void Model() {
  Pair p;
  Require(p.client.RegistryHash() == 12143888487525612278ULL &&
              p.server.RegistryHash() == Registry &&
              RegistryType::FromClient::ArgumentContract == 7896271480591288765ULL &&
              RegistryType::Empty::ArgumentContract == 17583567689481429090ULL &&
              EmptyCodec::Schema().Hash() == 8969324604154709614ULL && Methods().size() == 4 &&
              Methods()[0].id == 11 && Methods()[1].id == 12 && Methods()[2].id == 21 &&
              Methods()[3].id == 31,
          "independent generated typed contract-schema-registry golden identities");
  unsigned effects = 0;
  std::optional<RpcCall> retained;
  for (std::uint64_t id = 1; id <= 256; ++id)
    for (const bool server : {false, true}) {
      auto &sender = server ? p.server : p.client;
      auto &receiver = server ? p.client : p.server;
      const auto state = State(sender);
      const auto channel = ChannelState(server ? p.b : p.a);
      auto call = Call(id, 1, id == 1 ? 50000 : static_cast<std::size_t>(id % 32), server, sender);
      Require(call == ReferenceCall(id, 1, id == 1 ? 50000 : static_cast<std::size_t>(id % 32),
                                    server) &&
                  State(sender) == state && ChannelState(server ? p.b : p.a) == channel,
              "Prepare has no queue/effect side effects");
      Require(sender.Submit(call) == RpcSubmitResult::Accepted, "generated call actual queue gate");
      auto data = p.Transfer(!server);
      Require(data.bytes == ReferenceWire(call), "independent complete nested method wire");
      if (!server && id % 2) {
        const auto before = State(receiver);
        allocation_failure_after = 0;
        const auto denied = receiver.Consume(data);
        allocation_failure_after = -1;
        Require(denied == RpcConsumeResult::OwnershipDenied && State(receiver) == before,
                "generated method owner guard retry");
      }
      Require(receiver.Consume(data, true) == RpcConsumeResult::CallReady &&
                  receiver.Commit(1, id) == EntityEventCommitResult::InvalidState,
              "explicit Take before Commit");
      allocation_failure_after = 0;
      auto taken = receiver.TakeCall();
      allocation_failure_after = -1;
      Require(taken && *taken == call, "owning noalloc generated call Take");
      ValidateGeneratedCall(*taken, server, receiver);
      ++effects;
      if (id == 256 && server)
        retained = std::move(*taken);
      Require(receiver.Commit(1, id) == EntityEventCommitResult::Accepted,
              "host explicit typed handling Commit");
      auto ack = p.Transfer(server);
      Require(sender.Consume(ack) == RpcConsumeResult::Acknowledged && !sender.PendingCalls(),
              "exact remote application ACK retires generated call");
    }
  Require(effects == 512 && retained, "512 explicitly handled typed calls");
  EmptyCodec::Value empty;
  empty.id = 257;
  RpcCall empty_call;
  Require(RegistryType::Empty::Prepare(p.client, {0, 1}, empty, empty_call) ==
                  GeneratedCodecResult::None &&
              empty_call.method == 21 && empty_call.arguments.fields.size() == 1 &&
              empty_call.arguments.fields[0].payload.empty(),
          "second event codec exact zero-byte UTF8 argument");
  Require(p.client.Submit(empty_call) == RpcSubmitResult::Accepted, "empty typed call queue");
  auto message = p.Transfer();
  Require(p.server.Consume(message) == RpcConsumeResult::CallReady, "empty method both directions");
  auto taken = p.server.TakeCall();
  EmptyCodec::Value decoded;
  Require(taken &&
              RegistryType::Empty::Decode(p.server, *taken, decoded) ==
                  GeneratedCodecResult::None &&
              decoded.id == 257 && decoded.value.text.empty(),
          "typed empty method decoded");
  Require(p.server.Commit(1, 257) == EntityEventCommitResult::Accepted,
          "empty explicit host Commit");
  auto ack = p.Transfer(false);
  Require(p.client.Consume(ack) == RpcConsumeResult::Acknowledged, "empty exact ACK");
  const auto owned = *retained;
  Require(p.client.Reset(2) && p.server.Reset(2), "coordinated fresh epoch");
  auto sentinel = Action(999, 7);
  const auto old = sentinel;
  allocation_failure_after = 0;
  const auto stale = Decode(p.client, owned, sentinel);
  allocation_failure_after = -1;
  Require(stale == GeneratedCodecResult::InvalidSnapshot && Same(old, sentinel) &&
              *retained == owned,
          "stale owning call refused without decode/allocation");
  auto next = Call(1, 2, 4, false, p.client);
  Require(next.epoch == 2 && next.id == 1, "new epoch generated framing");
  std::cout << "NETWORK_GENERATED_RPC_MODEL compiled_header=1 typed_contract=1 registry_golden=1 "
               "methods4=1 codecs2=1 calls512=1 actual_channel=1 nested_wire=1 no_implicit_queue=1 "
               "explicit_commit=1 ownership=1 noalloc_take=1 owning=1 epoch2=1 exact_ack=1\n";
}
void Limits() {
  Pair p;
  auto source = Action(1, 64, false);
  const auto original = Call(1, 1, 64, false, p.client);
  auto call = ReferenceCall(999, 1, 17, true);
  const auto call_before = call;
  auto output = Action(999, 17);
  const auto previous = output;
  for (unsigned fault = 0; fault < 8; ++fault) {
    auto bad = original;
    if (fault == 0)
      bad.epoch = 0;
    if (fault == 1)
      bad.epoch = 2;
    if (fault == 2)
      bad.id = 0;
    if (fault == 3)
      bad.registry ^= 1;
    if (fault == 4)
      bad.method = 12;
    if (fault == 5)
      bad.target.generation = 0;
    if (fault == 6)
      bad.arguments.id = 2;
    if (fault == 7)
      bad.registry = 0;
    const auto state = State(p.client);
    allocation_failure_after = 0;
    const auto result = RegistryType::FromClient::Decode(p.client, bad, output);
    allocation_failure_after = -1;
    Require(result == GeneratedCodecResult::InvalidSnapshot && Same(output, previous) &&
                State(p.client) == state,
            "full generated incoming identity guards are noalloc and strong");
  }
  auto definitions = std::vector<RpcMethod>(Methods().begin(), Methods().end());
  for (unsigned fault = 0; fault < 6; ++fault) {
    auto changed = definitions;
    if (fault == 0)
      changed.erase(changed.begin());
    if (fault == 1)
      changed[0].direction = RpcDirection::Both;
    if (fault == 2)
      changed[0].requires_ownership = false;
    if (fault == 3)
      changed[0].argument_contract ^= 1;
    if (fault == 4)
      changed[0].arguments =
          ReplicationSchema{99, 1, {{1, WireType::Bytes, FieldCompatibility::Required, {}, "arg"}}};
    if (fault == 5)
      changed[0].arguments =
          ReplicationSchema{ActionCodec::Schema().ID(), 2, ActionCodec::Schema().Fields()};
    Pair other(8, Options(), changed);
    const auto before = State(other.client);
    allocation_failure_after = 0;
    const auto result = RegistryType::FromClient::Prepare(other.client, {7, 1}, source, call);
    allocation_failure_after = -1;
    Require(result == GeneratedCodecResult::InvalidValue && call == call_before &&
                State(other.client) == before,
            "generated binding rejects altered registry descriptor before allocations");
  }
  for (unsigned fault = 0; fault < 4; ++fault) {
    auto bad = source;
    auto target = NetworkEntityID{7, 1};
    if (fault == 0)
      bad.id = 0;
    if (fault == 1)
      target.generation = 0;
    if (fault == 2)
      bad.value.text = std::string(4097, 'x');
    if (fault == 3)
      bad.value.text = "\xc0\x80";
    allocation_failure_after = 0;
    const auto result = RegistryType::FromClient::Prepare(p.client, target, bad, call);
    allocation_failure_after = -1;
    Require(result != GeneratedCodecResult::None && call == call_before,
            "source invalid/UTF8/capacity noalloc strong output");
  }
  auto semantic = original;
  semantic.arguments.fields[2].payload = {std::byte{2}};
  const auto result = RegistryType::FromClient::Decode(p.client, semantic, output);
  Require(result == GeneratedCodecResult::InvalidSnapshot && Same(output, previous),
          "actual generated canonical Boolean validation");
  unsigned prepare_failures = 0, decode_failures = 0;
  for (const bool decoding : {false, true}) {
    bool complete = false;
    for (long allowed = 0; allowed < 128 && !complete; ++allowed) {
      auto candidate = call_before;
      auto decoded = previous;
      const auto state = State(p.client);
      const auto channel = ChannelState(p.a);
      allocation_failure_after = allowed;
      try {
        const auto status =
            decoding ? RegistryType::FromClient::Decode(p.client, original, decoded)
                     : RegistryType::FromClient::Prepare(p.client, {7, 1}, source, candidate);
        allocation_failure_after = -1;
        Require(status == GeneratedCodecResult::None, "generated successful retry");
        Require(decoding ? Same(decoded, source) : candidate == original,
                "full successful owning output");
        complete = true;
      } catch (const std::bad_alloc &) {
        allocation_failure_after = -1;
        Require(candidate == call_before && Same(decoded, previous) && State(p.client) == state &&
                    ChannelState(p.a) == channel,
                "strong generated staging during every allocation failure");
        if (decoding)
          ++decode_failures;
        else
          ++prepare_failures;
      }
    }
    Require(complete, "bounded generated allocation sweep reached completion");
  }
  Require(prepare_failures && decode_failures, "actual allocation failures on both typed paths");
  // Generated helpers frame/check typed values; direction and ownership remain dispatcher/host
  // gates.
  RpcCall opposite;
  Require(RegistryType::FromServer::Prepare(p.client, {7, 1}, source, opposite) ==
                  GeneratedCodecResult::None &&
              p.client.Submit(opposite) == RpcSubmitResult::DirectionDenied &&
              !p.client.PendingCalls(),
          "no hidden authorization/queue in helper");
  std::cout << "NETWORK_GENERATED_RPC_LIMITS identity=1 full_descriptor=1 source_preflight=1 "
               "typed_semantics=1 noalloc_refusal=1 prepare_allocation=1 decode_allocation=1 "
               "strong_output=1 no_implicit_queue=1 direction_gate=1\n";
}
void Hex(std::span<const std::byte> bytes) {
  for (const auto b : bytes)
    std::cout << std::hex << std::setw(2) << std::setfill('0') << std::to_integer<unsigned>(b);
  std::cout << std::dec;
}
void Wire() {
  std::uint64_t id{}, epoch{};
  std::size_t size{};
  unsigned server{}, index{}, generation{}, method{}, presence{};
  while (std::cin >> id >> size >> epoch >> server >> index >> generation >> method >> presence) {
    (void)presence;
    Pair p;
    Require(epoch > 1 && p.client.Reset(epoch) && p.server.Reset(epoch), "wire fresh epoch");
    auto &sender = server ? p.server : p.client;
    auto &receiver = server ? p.client : p.server;
    RpcCall call;
    if (method == 21) {
      EmptyCodec::Value value;
      value.id = id;
      Require(RegistryType::Empty::Prepare(sender, {index, generation}, value, call) ==
                  GeneratedCodecResult::None,
              "wire actual empty typed method");
    } else
      Require(Prepare(sender, static_cast<std::uint16_t>(method), {index, generation},
                      Action(id, size, server != 0), call) == GeneratedCodecResult::None,
              "wire actual generated method Prepare");
    Require(sender.Submit(call) == RpcSubmitResult::Accepted, "wire actual queue");
    auto data = p.Transfer(!server);
    Require(receiver.Consume(data, true) == RpcConsumeResult::CallReady, "wire actual admission");
    auto taken = receiver.TakeCall();
    Require(taken && *taken == call, "wire full owning parameters");
    if (method == 21) {
      EmptyCodec::Value decoded;
      Require(RegistryType::Empty::Decode(receiver, *taken, decoded) ==
                      GeneratedCodecResult::None &&
                  decoded.id == id && decoded.value.text.empty(),
              "wire actual empty typed Decode");
    } else {
      ActionCodec::Value decoded;
      Require(Decode(receiver, *taken, decoded) == GeneratedCodecResult::None &&
                  Same(decoded, Action(id, size, server != 0)),
              "wire actual generated method Decode");
    }
    Require(receiver.Commit(epoch, id) == EntityEventCommitResult::Accepted, "wire host Commit");
    auto ack = p.Transfer(server != 0);
    Require(sender.Consume(ack) == RpcConsumeResult::Acknowledged && !sender.PendingCalls(),
            "wire exact application ACK");
    std::cout << "{\"wire\":\"";
    Hex(data.bytes);
    std::cout << "\",\"ack\":\"";
    Hex(ack.bytes);
    std::cout << "\",\"method\":" << taken->method << ",\"registry\":" << taken->registry
              << ",\"id\":" << taken->id << ",\"fields\":" << taken->arguments.fields.size()
              << ",\"unknown\":" << taken->arguments.unknown_fields.size() << "}\n";
  }
}
} // namespace
int main(int argc, char **argv) {
  try {
    const std::string_view mode = argc > 1 ? argv[1] : "model";
    if (mode == "--wire")
      Wire();
    else if (mode == "limits")
      Limits();
    else {
      Require(mode == "model", "generated RPC mode");
      Model();
    }
    return 0;
  } catch (const std::exception &e) {
    allocation_failure_after = -1;
    std::cerr << e.what() << '\n';
    return 1;
  }
}
