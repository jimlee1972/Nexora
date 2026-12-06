#include "RpcDispatchTestData.h"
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
using namespace rpc_test;
namespace {
void Model() {
  Pair p;
  Require(p.client.RegistryHash() == Registry && p.server.RegistryHash() == Registry &&
              RpcEnvelopeSchema().Hash() == 0xc2b6aa14a5fb765aULL &&
              ActionCodec::Schema().Hash() == 0x64e90b29ed73ef53ULL &&
              ScalarSchema().Hash() == 0x67901abeefebfb09ULL && p.client.Methods().size() == 4 &&
              p.client.Methods()[0].id == 11 && p.client.Methods()[1].id == 12 &&
              p.client.Methods()[2].id == 21 && p.client.Methods()[3].id == 31,
          "independent complete registry/schema golden identities");
  std::optional<RpcCall> held;
  std::optional<ReliableMessage> old_message;
  unsigned effects = 0;
  for (std::uint64_t first = 1; first <= 255; first += 2) {
    const std::array client_calls{Call(first, 1, 64, false), Call(first + 1, 1, 0, false)};
    const std::array server_calls{Call(first, 1, 64, true), Call(first + 1, 1, 0, true)};
    for (unsigned n = 0; n < 2; ++n)
      Require(p.client.Submit(client_calls[n]) == RpcSubmitResult::Accepted &&
                  p.server.Submit(server_calls[n]) == RpcSubmitResult::Accepted,
              "two pending multi-method calls in both directions");
    const auto c_state = State(p.client), s_state = State(p.server);
    const auto next_client = Call(first + 2, 1, 4, false),
               next_server = Call(first + 2, 1, 4, true);
    allocation_failure_after = 0;
    const auto client_pressure = p.client.Submit(next_client);
    const auto server_pressure = p.server.Submit(next_server);
    const bool no_pressure_alloc = allocation_failure_after == 0;
    allocation_failure_after = -1;
    Require(client_pressure == RpcSubmitResult::Backpressure &&
                server_pressure == RpcSubmitResult::Backpressure && no_pressure_alloc &&
                State(p.client) == c_state && State(p.server) == s_state,
            "logical source slots held until application ACK, no admitted-ID gap");
    const std::array from_client{p.Transfer(), p.Transfer()};
    const std::array from_server{p.Transfer(false), p.Transfer(false)};
    for (unsigned n = 0; n < 2; ++n)
      Require(from_client[n].bytes == ReferenceWire(client_calls[n]) &&
                  from_server[n].bytes == ReferenceWire(server_calls[n]),
              "complete independent nested NRE1/PRSN RPC envelope bytes");
    if (!old_message)
      old_message = from_client[0];
    const auto initial = State(p.server);
    allocation_failure_after = 0;
    const auto denied = p.server.Consume(from_client[0]);
    const bool no_alloc = allocation_failure_after == 0;
    allocation_failure_after = -1;
    Require(denied == RpcConsumeResult::OwnershipDenied && no_alloc && State(p.server) == initial,
            "trusted host ownership admission defaults to deny without allocation");
    Require(p.server.Consume(from_client[0], true) == RpcConsumeResult::CallReady &&
                p.client.Consume(from_server[0]) == RpcConsumeResult::CallReady,
            "same retained input retries after authoritative host admission");
    Require(p.server.Commit(1, first) == EntityEventCommitResult::InvalidState &&
                p.client.Commit(1, first) == EntityEventCommitResult::InvalidState,
            "internal event take never permits ACK before host TakeCall");
    allocation_failure_after = 0;
    auto a = p.server.TakeCall(), b = p.client.TakeCall();
    const bool no_take_alloc = allocation_failure_after == 0;
    allocation_failure_after = -1;
    Require(a && b && no_take_alloc && *a == ReferenceCall(first, 1, 64, false) &&
                *b == ReferenceCall(first, 1, 64, true),
            "owning noalloc call transfer");
    ValidateGeneratedCall(*a, false);
    ValidateGeneratedCall(*b, true);
    if (!held)
      held = *a;
    effects += 2; // Explicit simulated host effect once, after actual typed decode.
    Require(p.server.Consume(from_client[1], true) == RpcConsumeResult::Backpressure &&
                p.client.Consume(from_server[1], true) == RpcConsumeResult::Backpressure &&
                p.client.PendingCalls() == 2 && p.server.PendingCalls() == 2 &&
                p.client.LastAcknowledged() == first - 1 &&
                p.server.LastAcknowledged() == first - 1,
            "taking calls is not commit; next complete call stays caller-owned");
    Require(p.server.Commit(1, first) == EntityEventCommitResult::Accepted &&
                p.client.Commit(1, first) == EntityEventCommitResult::Accepted &&
                p.server.Consume(from_client[1], true) == RpcConsumeResult::CallReady &&
                p.client.Consume(from_server[1], true) == RpcConsumeResult::CallReady,
            "explicit first commit admits deferred next calls");
    a = p.server.TakeCall();
    b = p.client.TakeCall();
    Require(a && b && *a == ReferenceCall(first + 1, 1, 0, false) &&
                *b == ReferenceCall(first + 1, 1, 0, true),
            "second-method complete owning values");
    ValidateGeneratedCall(*a, false);
    ValidateGeneratedCall(*b, true);
    effects += 2;
    Require(p.server.Commit(1, first + 1) == EntityEventCommitResult::Accepted &&
                p.client.Commit(1, first + 1) == EntityEventCommitResult::Accepted,
            "host commits second typed calls exactly once");
    for (unsigned n = 0; n < 2; ++n)
      Require(p.server.Consume(p.Transfer()) == RpcConsumeResult::Acknowledged &&
                  p.client.Consume(p.Transfer(false)) == RpcConsumeResult::Acknowledged,
              "only exact remote commit ACKs release pending RPC source obligations");
    Require(!p.client.PendingCalls() && !p.server.PendingCalls() && !p.client.PendingCommit() &&
                !p.server.PendingCommit() && !p.client.TransmitBytes() && !p.server.ReceiveBytes(),
            "duplex release after actual application ACKs");
  }
  Require(effects == 512 && p.client.LastAcknowledged() == 256 && p.server.LastCommitted() == 256,
          "512 explicitly decoded/handled calls, no hidden callback or duplicated effect");
  const RpcCall empty{1, 257, Registry, 21, {0, 1}, {257, {}, {}}};
  Require(p.client.Submit(empty) == RpcSubmitResult::Accepted &&
              p.server.Consume(p.Transfer()) == RpcConsumeResult::CallReady,
          "different schema method can emit zero optional arguments");
  const auto minimal = p.server.TakeCall();
  Require(minimal && *minimal == empty &&
              p.server.Commit(1, 257) == EntityEventCommitResult::Accepted &&
              p.client.Consume(p.Transfer(false)) == RpcConsumeResult::Acknowledged,
          "zero-argument frame identity and explicit completion");
  Require(p.client.Reset(2) && p.server.Reset(2) && p.server.RegistryHash() == Registry &&
              !p.client.LastSubmitted() && !p.server.LastReceived() && held &&
              *held == ReferenceCall(1, 1, 64, false),
          "owning registry-stamped call survives reset");
  Require(p.server.Consume(*old_message, true) == RpcConsumeResult::EpochMismatch &&
              p.server.Commit(held->epoch, held->id) == EntityEventCommitResult::EpochMismatch,
          "old complete and taken calls cannot commit a new epoch");
  old_message->epoch = 2;
  Require(p.server.Consume(*old_message, true) == RpcConsumeResult::EpochMismatch,
          "outer RMC relabel cannot bypass NRE epoch");
  std::cout << "NETWORK_RPC_MODEL actual_channel=1 registry_golden=1 multi_method=1 direction=1 "
               "ownership=1 "
               "generated_arguments=1 typed_decode=1 calls512=1 receive_take_commit=1 exact_ack=1 "
               "nested_wire=1 noalloc_take=1 owning_registry=1 zero_arguments=1 epoch2=1\n";
}
void Constructors() {
  Portable p;
  const auto before = ChannelState(p.a);
  auto reject = [&](RpcRole role, const std::vector<RpcMethod> &methods, RpcOptions options) {
    bool rejected = false;
    try {
      RpcDispatchStream trial(p.a, role, methods, options);
    } catch (const std::invalid_argument &) {
      rejected = true;
    }
    Require(rejected && ChannelState(p.a) == before,
            "invalid RPC construction leaves borrowed channel alone");
  };
  reject(static_cast<RpcRole>(0), Methods(), Options());
  reject(RpcRole::Client, {}, Options());
  for (unsigned n = 0; n < 9; ++n) {
    auto o = Options();
    switch (n) {
    case 0:
      o.maximum_wire_bytes = 124;
      break;
    case 1:
      o.maximum_wire_bytes = 65537;
      break;
    case 2:
      o.maximum_argument_bytes = 27;
      break;
    case 3:
      o.maximum_argument_bytes = 65440;
      break;
    case 4:
      o.maximum_argument_fields = 0;
      break;
    case 5:
      o.maximum_argument_fields = 257;
      break;
    case 6:
      o.maximum_pending_calls = 9;
      break;
    case 7:
      o.maximum_pending_bytes = 65535;
      break;
    default:
      o.maximum_pending_bytes = 524289;
      break;
    }
    reject(RpcRole::Client, Methods(), o);
  }
  for (unsigned n = 0; n < 7; ++n) {
    auto definitions = Methods();
    switch (n) {
    case 0:
      definitions[0].id = 0;
      break;
    case 1:
      definitions[0].id = definitions[1].id;
      break;
    case 2:
      definitions[0].direction = static_cast<RpcDirection>(4);
      break;
    case 3:
      definitions[0].argument_contract = 0;
      break;
    case 4:
      definitions[0].arguments = ReplicationSchema{0, 1, {}};
      break;
    case 5:
      definitions[0].arguments = ReplicationSchema{
          1, 1, {{1, static_cast<WireType>(4), FieldCompatibility::Optional, {}, "x"}}};
      break;
    default:
      definitions[0].arguments = ReplicationSchema{
          1, 1, {{1, WireType::Bytes, FieldCompatibility::Optional, {}, std::string(65, 'x')}}};
      break;
    }
    reject(RpcRole::Server, definitions, Options());
  }
  std::vector<RpcMethod> definitions;
  for (unsigned id = 1; id <= 65; ++id)
    definitions.push_back(
        {static_cast<std::uint16_t>(id), RpcDirection::Both, false, id, ScalarSchema()});
  reject(RpcRole::Server, definitions, Options());
  definitions.pop_back();
  {
    RpcDispatchStream maximum(p.a, RpcRole::Client, definitions);
    Require(maximum.Methods().size() == 64 && maximum.FindMethod(64) && !maximum.FindMethod(65),
            "64 immutable sorted definitions");
    definitions.clear();
    Require(maximum.FindMethod(64)->argument_contract == 64,
            "method/schema storage copies source definitions");
  }
  std::vector<ReplicationField> fields;
  for (unsigned n = 1; n <= 256; ++n)
    fields.push_back({static_cast<std::uint16_t>(n),
                      WireType::Unsigned,
                      FieldCompatibility::Optional,
                      {},
                      std::string(64, 'x')});
  const ReplicationSchema many{17, 1, fields};
  for (unsigned n = 1; n <= 4; ++n)
    definitions.push_back({static_cast<std::uint16_t>(n), RpcDirection::Both, false, n, many});
  {
    RpcDispatchStream maximum(p.a, RpcRole::Client, definitions);
    Require(maximum.Methods().size() == 4 &&
                maximum.FindMethod(1)->arguments.Fields().size() == 256,
            "1024 total fields and64-byte copied names accepted");
  }
  definitions.push_back({5, RpcDirection::Both, false, 5, many});
  reject(RpcRole::Client, definitions, Options());
  auto reordered = Methods();
  std::reverse(reordered.begin(), reordered.end());
  auto local_options = Options(8);
  local_options.maximum_pending_bytes = 262144;
  RpcDispatchStream original(p.a, RpcRole::Client, reordered, local_options);
  Require(original.RegistryHash() == Registry,
          "registry order and local pending resource caps do not change consistency identity");
  reordered[0].argument_contract ^= 1;
  RpcDispatchStream changed(p.b, RpcRole::Server, reordered, Options());
  Require(changed.RegistryHash() != Registry &&
              changed.FindMethod(reordered[0].id)->arguments.Hash() ==
                  original.FindMethod(reordered[0].id)->arguments.Hash(),
          "typed argument contract differs even when ordinary parameter schema is identical");
  const auto source = Call(1, 1, 4, false);
  const auto message = Message(source);
  const auto before_change = State(changed);
  allocation_failure_after = 0;
  const auto inbound = changed.Consume(message, true);
  const auto outbound = changed.Submit(source);
  const bool no_alloc = allocation_failure_after == 0;
  allocation_failure_after = -1;
  Require(
      inbound == RpcConsumeResult::WrongRegistry && outbound == RpcSubmitResult::WrongRegistry &&
          no_alloc && State(changed) == before_change,
      "owning registry-stamped call cannot cross a different contract on either admission path");
}
void Refusals() {
  Pair p;
  const auto value = Call(1, 1, 4, false);
  const auto initial = State(p.client);
  const auto channel = ChannelState(p.a);
  for (unsigned n = 0; n < 9; ++n) {
    auto invalid = value;
    switch (n) {
    case 0:
      invalid.registry ^= 1;
      break;
    case 1:
      invalid.method = 65535;
      break;
    case 2:
      invalid.method = 12;
      break;
    case 3:
      invalid.epoch = 2;
      break;
    case 4:
      invalid.id = 0;
      break;
    case 5:
      invalid.arguments.id = 2;
      break;
    case 6:
      invalid.target.generation = 0;
      break;
    case 7:
      invalid.arguments.fields[0].wire_type = WireType::Unsigned;
      break;
    default:
      invalid.arguments.unknown_fields.push_back(invalid.arguments.fields[0]);
      break;
    }
    const auto result = p.client.Submit(invalid);
    const auto expected = n == 0   ? RpcSubmitResult::WrongRegistry
                          : n == 1 ? RpcSubmitResult::UnknownMethod
                          : n == 2 ? RpcSubmitResult::DirectionDenied
                          : n == 3 ? RpcSubmitResult::EpochMismatch
                                   : RpcSubmitResult::InvalidCall;
    Require(result == expected && State(p.client) == initial && ChannelState(p.a) == channel,
            "rejected source preserves all fences/charges/channel");
  }
  auto message = Message(value);
  struct Mutation final {
    std::size_t at;
    std::uint64_t value;
    unsigned bytes;
    RpcConsumeResult expected;
  };
  const std::array mutations{Mutation{67, 0, 8, RpcConsumeResult::Malformed},
                             Mutation{67, 65536, 8, RpcConsumeResult::Malformed},
                             Mutation{67, 65535, 8, RpcConsumeResult::UnknownMethod},
                             Mutation{67, 12, 8, RpcConsumeResult::DirectionDenied},
                             Mutation{67, 21, 8, RpcConsumeResult::ArgumentsRejected},
                             Mutation{82, Registry ^ 1, 8, RpcConsumeResult::WrongRegistry},
                             Mutation{50, 2, 8, RpcConsumeResult::Malformed},
                             Mutation{60, 2, 2, RpcConsumeResult::Malformed},
                             Mutation{77, 3, 1, RpcConsumeResult::Malformed},
                             Mutation{93, 1, 4, RpcConsumeResult::Malformed},
                             Mutation{101, 1, 4, RpcConsumeResult::ArgumentsRejected},
                             Mutation{115, 2, 8, RpcConsumeResult::ArgumentsRejected},
                             Mutation{123, 257, 2, RpcConsumeResult::ArgumentsRejected},
                             Mutation{127, 1, 1, RpcConsumeResult::ArgumentsRejected},
                             Mutation{136, 1, 2, RpcConsumeResult::ArgumentsRejected},
                             Mutation{4, 2, 8, RpcConsumeResult::EpochMismatch},
                             Mutation{24, 0, 4, RpcConsumeResult::Malformed},
                             Mutation{28, 0, 4, RpcConsumeResult::Malformed}};
  const auto receiver = State(p.server);
  const auto rx_channel = ChannelState(p.b);
  for (const auto &mutation : mutations) {
    auto invalid = message;
    Put(invalid.bytes, mutation.at, mutation.value, mutation.bytes);
    allocation_failure_after = 0;
    const auto result = p.server.Consume(invalid, true);
    const bool no_alloc = allocation_failure_after == 0;
    allocation_failure_after = -1;
    Require(result == mutation.expected && no_alloc && State(p.server) == receiver &&
                ChannelState(p.b) == rx_channel,
            "noalloc malformed/registry/role/parameter preflight preserves state");
  }
  for (unsigned n = 0; n < 3; ++n) {
    auto invalid = message;
    if (n == 0)
      invalid.id = 0;
    else if (n == 1)
      invalid.epoch = 2;
    else
      invalid.bytes[0] = std::byte{};
    Require(p.server.Consume(invalid, true) ==
                    (n == 1 ? RpcConsumeResult::EpochMismatch : RpcConsumeResult::Malformed) &&
                State(p.server) == receiver,
            "outer router identity/magic errors");
  }
  Require(p.server.Consume(message, true) == RpcConsumeResult::CallReady,
          "valid retry after all malformed probes");
  const auto pending = State(p.server);
  auto stale = message;
  stale.bytes[32] = std::byte{};
  auto later = Message(Call(2, 1, 4, false));
  later.bytes[32] = std::byte{};
  allocation_failure_after = 0;
  const auto duplicate = p.server.Consume(stale, true), pressure = p.server.Consume(later, true);
  const bool no_alloc = allocation_failure_after == 0;
  allocation_failure_after = -1;
  Require(duplicate == RpcConsumeResult::StaleCall && pressure == RpcConsumeResult::Backpressure &&
              no_alloc && State(p.server) == pending && p.server.HasCall(),
          "stale/no-redelivery and pending BP precede argument decode");
  const auto taken = p.server.TakeCall();
  Require(taken && *taken == value, "refusals retain original owning parameters");
  // The generic RPC layer validates schema/shape. Host typed decoding remains explicit before
  // effects.
  Pair typed;
  auto semantic = value;
  semantic.arguments.fields[2].payload = {std::byte{2}};
  Require(typed.client.Submit(semantic) == RpcSubmitResult::Accepted &&
              typed.server.Consume(typed.Transfer(), true) == RpcConsumeResult::CallReady,
          "wire-valid generic parameters staged");
  const auto call = typed.server.TakeCall();
  ActionCodec::Value decoded;
  Require(call &&
              ActionCodec::Decode(call->arguments, decoded) ==
                  GeneratedCodecResult::InvalidSnapshot &&
              typed.server.Commit(1, 1) == EntityEventCommitResult::Accepted &&
              typed.client.Consume(typed.Transfer(false)) == RpcConsumeResult::Acknowledged,
          "host can explicitly handle rejected typed parameters without executing effects");
}
void Queues() {
  Pair p(1);
  const auto client_call = Call(1, 1, 64, false), server_call = Call(1, 1, 64, true);
  Require(p.client.Submit(client_call) == RpcSubmitResult::Accepted &&
              p.server.Consume(p.Transfer(), true) == RpcConsumeResult::CallReady,
          "commit queue pressure setup");
  auto taken = p.server.TakeCall();
  Require(taken && *taken == client_call, "explicit host applies once");
  unsigned effects = 1;
  Require(p.server.Submit(server_call) == RpcSubmitResult::Accepted,
          "legitimate duplex source fills sole queue slot");
  const auto before = State(p.server);
  const auto channel = ChannelState(p.b);
  Require(p.server.Commit(1, 1) == EntityEventCommitResult::Backpressure &&
              State(p.server) == before && ChannelState(p.b) == channel,
          "failed ACK admission retains pending identity and charges");
  const auto other = p.Transfer(false);
  Require(p.server.Commit(1, 1) == EntityEventCommitResult::Accepted && effects == 1 &&
              p.client.Consume(other) == RpcConsumeResult::CallReady && p.client.HasCall() &&
              p.client.Consume(p.Transfer(false)) == RpcConsumeResult::Acknowledged &&
              p.client.HasCall(),
          "ACK progresses while an incoming host call remains untaken; no repeated effects or "
          "duplex loss");
  taken = p.client.TakeCall();
  Require(taken && *taken == server_call, "duplex call remains complete");
  Require(p.client.Commit(1, 1) == EntityEventCommitResult::Accepted &&
              p.server.Consume(p.Transfer()) == RpcConsumeResult::Acknowledged &&
              !p.client.PendingCalls() && !p.server.PendingCalls(),
          "duplex obligations all released");
  RpcOptions minimum = Options();
  minimum.maximum_wire_bytes = 125;
  minimum.maximum_argument_bytes = 28;
  Pair small(8, minimum);
  const RpcCall empty{1, 1, small.client.RegistryHash(), 21, {0, 1}, {1, {}, {}}};
  Require(small.client.Submit(empty) == RpcSubmitResult::Accepted,
          "exact125-byte minimal RPC wire");
  const auto minimal = small.Transfer();
  Require(minimal.bytes.size() == 125 &&
              small.server.Consume(minimal) == RpcConsumeResult::CallReady,
          "zero emitted optional parameters respect exact minimal envelope");
  Pair bytes(8, Options(8));
  auto a = Call(1, 1, 0, false), b = Call(2, 1, 0, false), c = Call(3, 1, 0, false);
  for (auto *call : {&a, &b, &c}) {
    const auto overhead = EncodeSnapshot(ActionCodec::Schema(), call->arguments).size();
    call->arguments.fields[0].payload = Pattern(60000 - overhead, 7);
    Require(EncodeSnapshot(ActionCodec::Schema(), call->arguments).size() == 60000,
            "independent exact argument byte charge");
  }
  Require(bytes.client.Submit(a) == RpcSubmitResult::Accepted &&
              bytes.client.Submit(b) == RpcSubmitResult::Accepted,
          "two large source obligations");
  auto first = bytes.Transfer();
  auto second = bytes.Transfer();
  (void)second;
  const auto state = State(bytes.client);
  Require(!bytes.a.QueuedMessages() && bytes.client.TransmitBytes() == 120194 &&
              bytes.client.Submit(c) == RpcSubmitResult::Backpressure &&
              State(bytes.client) == state,
          "logical pending byte charge survives RMC fragmentation completion");
  Require(bytes.server.Consume(first, true) == RpcConsumeResult::CallReady &&
              bytes.server.TakeCall() &&
              bytes.server.Commit(1, 1) == EntityEventCommitResult::Accepted &&
              bytes.client.Consume(bytes.Transfer(false)) == RpcConsumeResult::Acknowledged &&
              bytes.client.PendingCalls() == 1 && bytes.client.TransmitBytes() == 60097 &&
              bytes.client.Submit(c) == RpcSubmitResult::Accepted,
          "exact ACK retires one charge, same next ID retries");
  Pair terminal;
  const auto maximum = std::numeric_limits<std::uint64_t>::max();
  Require(terminal.client.Reset(maximum) && terminal.server.Reset(maximum), "terminal epoch reset");
  auto last = Call(maximum, maximum, 4, false);
  last.target = {0, std::numeric_limits<std::uint32_t>::max()};
  Require(terminal.client.Submit(last) == RpcSubmitResult::Accepted &&
              terminal.server.Consume(terminal.Transfer(), true) == RpcConsumeResult::CallReady &&
              terminal.server.TakeCall() &&
              terminal.server.Commit(maximum, maximum) == EntityEventCommitResult::Accepted &&
              terminal.client.Consume(terminal.Transfer(false)) == RpcConsumeResult::Acknowledged &&
              terminal.client.Submit(last) == RpcSubmitResult::InvalidCall &&
              !terminal.client.Reset(1),
          "full terminal call and epoch identities never wrap");
}
void Allocations() {
  (void)Methods();
  (void)RpcEnvelopeSchema();
  bool constructed = false, construction_failed = false;
  for (long point = 0; point < 256 && !constructed; ++point) {
    Portable p;
    const auto before = ChannelState(p.a);
    allocation_failure_after = point;
    try {
      RpcDispatchStream trial(p.a, RpcRole::Client, Methods(), Options());
      constructed = true;
    } catch (const std::bad_alloc &) {
      construction_failed = true;
    }
    allocation_failure_after = -1;
    Require(ChannelState(p.a) == before, "every constructor allocation preserves borrowed channel");
  }
  Require(constructed && construction_failed, "constructor allocation sweep exhausted");
  for (unsigned operation = 0; operation < 3; ++operation) {
    bool failed = false, succeeded = false;
    for (long point = 0; point < 256 && !succeeded; ++point) {
      Pair p;
      const auto call = Call(1, 1, 512, false);
      const auto original = call;
      auto *owner = operation == 0 ? &p.client : &p.server;
      auto *channel = operation == 0 ? &p.a : &p.b;
      std::optional<ReliableMessage> message;
      if (operation != 0) {
        Require(p.client.Submit(call) == RpcSubmitResult::Accepted, "fault source setup");
        message = p.Transfer();
      }
      if (operation == 2) {
        Require(p.server.Consume(*message, true) == RpcConsumeResult::CallReady &&
                    p.server.TakeCall(),
                "fault host-taken call setup");
      }
      const auto state = State(*owner);
      const auto counters = ChannelState(*channel);
      const auto *methods = owner->Methods().data();
      auto act = [&] {
        if (operation == 0)
          return p.client.Submit(call) == RpcSubmitResult::Accepted;
        if (operation == 1)
          return p.server.Consume(*message, true) == RpcConsumeResult::CallReady;
        return p.server.Commit(1, 1) == EntityEventCommitResult::Accepted;
      };
      bool threw = false, accepted = false;
      allocation_failure_after = point;
      try {
        accepted = act();
      } catch (const std::bad_alloc &) {
        threw = true;
      }
      allocation_failure_after = -1;
      if (threw) {
        failed = true;
        Require(
            State(*owner) == state && ChannelState(*channel) == counters && call == original &&
                owner->Methods().data() == methods,
            "all allocation failures preserve source/registry/state/fences/call/charges/channel");
        Require(act(), "same operation retries without repeated host effects");
      } else {
        Require(accepted, "allocation sweep eventual accepted operation");
        succeeded = true;
      }
      if (operation == 1) {
        allocation_failure_after = 0;
        const auto taken = p.server.TakeCall();
        const bool no_alloc = allocation_failure_after == 0;
        allocation_failure_after = -1;
        Require(taken && *taken == call && no_alloc,
                "candidate and final backend allocation failures retain full owning parameters");
      }
    }
    Require(failed && succeeded, "each allocating operation exhausted full fault sweep");
  }
}
void Limits() {
  Constructors();
  Refusals();
  Queues();
  Allocations();
  std::cout
      << "NETWORK_RPC_LIMITS registry=1 role=1 options=1 methods64=1 fields1024=1 contract=1 "
         "malformed=1 nested_schema=1 ownership_retry=1 noalloc_preflight=1 byte_charge=1 "
         "queue_retry=1 "
         "constructor_allocation=1 submit_allocation=1 consume_allocation=1 commit_allocation=1 "
         "strong_state=1 noalloc_take=1 terminal=1 host_typed_validation=1\n";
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
    Pair p;
    Require(epoch > 1 && p.client.Reset(epoch) && p.server.Reset(epoch),
            "wire negotiated RPC epoch");
    auto call = Call(id, epoch, size, server != 0);
    call.target = {index, generation};
    call.method = static_cast<std::uint16_t>(method);
    if (method == 21) {
      call.arguments = {id, {}, {}};
      if (presence)
        call.arguments.fields = {{1, WireType::Unsigned, Integer(id)}};
    }
    auto &sender = server ? p.server : p.client;
    auto &receiver = server ? p.client : p.server;
    Require(sender.Submit(call) == RpcSubmitResult::Accepted, "wire actual generated RPC submit");
    auto data = p.Transfer(!server);
    Require(receiver.Consume(data, true) == RpcConsumeResult::CallReady,
            "wire explicit RPC admission");
    const auto taken = receiver.TakeCall();
    Require(taken && *taken == call, "wire full owning RPC parameters");
    if (method != 21) {
      ActionCodec::Value typed;
      Require(ActionCodec::Decode(taken->arguments, typed) == GeneratedCodecResult::None &&
                  Same(typed, Action(id, size, server != 0)),
              "wire actual generated typed argument decode");
    }
    Require(receiver.Commit(epoch, id) == EntityEventCommitResult::Accepted,
            "wire explicit host commit");
    auto ack = p.Transfer(server != 0);
    Require(sender.Consume(ack) == RpcConsumeResult::Acknowledged && !sender.PendingCalls(),
            "wire real exact RPC ACK");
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
    if (mode == "limits")
      Limits();
    else if (mode == "--wire")
      Wire();
    else {
      Require(mode == "model", "RPC test mode");
      Model();
    }
  } catch (const std::exception &e) {
    allocation_failure_after = -1;
    std::cerr << e.what() << '\n';
    return 1;
  }
}
