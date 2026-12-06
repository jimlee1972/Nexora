#include "SnapshotStreamTestData.h"
#include <cstdlib>
#include <iostream>
#include <limits>
#include <new>
#include <string_view>
#if defined(_WIN32)
#include <cstdio>
#include <fcntl.h>
#include <io.h>
#endif
namespace {
long allocation_failure_after = -1;
}
// Test-only, caller-thread allocation failure injection. The stream fixtures create no workers.
#if defined(__GNUC__)
__attribute__((visibility("default")))
#endif
void *
operator new(std::size_t size) {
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
using namespace stream_test;
namespace {
void AllocationRollback() {
  const auto state = StreamState(0, false);
  const ReliableMessage input{
      1, 1, EncodeDeltaPacket(LargeSchema(), EncodeDelta(LargeSchema(), state, nullptr))};
  for (bool receiving : {false, true}) {
    std::size_t failures = 0;
    bool completed = false;
    for (long point = 0; point < 256; ++point) {
      Portable pair;
      SnapshotReplicationStream stream(receiving ? pair.b : pair.a, LargeSchema());
      auto &channel = receiving ? pair.b : pair.a;
      bool threw = false;
      bool accepted = false;
      allocation_failure_after = point;
      try {
        accepted = receiving ? stream.Consume(input) == SnapshotConsumeResult::SnapshotReady
                             : stream.Submit(state) == SnapshotSubmitResult::Accepted;
      } catch (const std::bad_alloc &) {
        threw = true;
      } catch (...) {
        allocation_failure_after = -1;
        throw;
      }
      allocation_failure_after = -1;
      if (!threw) {
        Require(accepted && channel.QueuedMessages() == 1,
                "allocation sweep reaches actual complete data/ACK admission");
        completed = true;
        break;
      }
      ++failures;
      Require(!stream.PendingSnapshots() && !stream.TransmitBytes() && !stream.ReceiveBytes() &&
                  !stream.AcknowledgedBaseline() && stream.NeedsFullSnapshot() &&
                  !stream.TakeReady() && !channel.QueuedMessages(),
              "every allocation refusal preserves IDs/ledgers/ready/channel admission");
      Require(receiving ? stream.Consume(input) == SnapshotConsumeResult::SnapshotReady
                        : stream.Submit(state) == SnapshotSubmitResult::Accepted,
              "same owner/input recovers after allocation refusal");
    }
    Require(completed && failures >= 5, "actual native stream/channel allocation stages covered");
  }
}
void CheckPacket(const ReliableMessage &message, std::uint64_t snapshot, std::uint64_t baseline,
                 bool full) {
  DeltaPacket p;
  Require(DecodeDeltaPacket(LargeSchema(), message.bytes, p) == DeltaWireError::None &&
              p.snapshot_id == snapshot && p.baseline_id == baseline && p.full_snapshot == full,
          "actual stream selects remotely acknowledged baseline and canonical NDP1 bytes");
}
void Model() {
  Portable pair;
  SnapshotStreamOptions options;
  options.maximum_receive_baselines = 1;
  SnapshotReplicationStream left(pair.a, LargeSchema()), right(pair.b, LargeSchema(), options);
  auto source = StreamState(0, false);
  auto expected = source;
  Require(left.Submit(source) == SnapshotSubmitResult::Accepted &&
              left.AcknowledgedBaseline() == 0 && left.PendingSnapshots() == 1,
          "queueing does not acknowledge remote retention");
  source.fields.clear();
  source.unknown_fields.clear();
  auto data = pair.Transfer();
  CheckPacket(data, 1000, 0, true);
  Require(right.Consume(data) == SnapshotConsumeResult::SnapshotReady &&
              !left.AcknowledgedBaseline(),
          "remote decode independently owns initial data");
  auto ready = right.TakeReady();
  Require(ready && *ready == Normalize(LargeSchema(), expected),
          "input mutation cannot change retained/output state");
  auto ack = pair.Transfer(false);
  Require(ack.bytes == Reply(false, 1000), "independent NRA1 little-endian ACK bytes");
  Require(left.Consume(ack) == SnapshotConsumeResult::Acknowledged &&
              left.AcknowledgedBaseline() == 1000 && !left.PendingSnapshots(),
          "only actual received confirmation selects baseline");
  Require(left.Consume(ack) == SnapshotConsumeResult::Ignored,
          "duplicate ACK does not advance state");
  Require(left.Submit(StreamState(1, false)) == SnapshotSubmitResult::Accepted &&
              left.Submit(StreamState(2, false)) == SnapshotSubmitResult::Accepted,
          "two deltas retain the same ACKed baseline while ACKs are withheld");
  data = pair.Transfer();
  CheckPacket(data, 1001, 1000, false);
  Require(right.Consume(data) == SnapshotConsumeResult::SnapshotReady,
          "first sparse state applies");
  ready = right.TakeReady();
  Require(bool(ready), "first sparse output");
  CheckState(*ready, false);
  data = pair.Transfer();
  CheckPacket(data, 1002, 1000, false);
  const auto old_bytes = right.ReceiveBytes();
  Require(right.Consume(data) == SnapshotConsumeResult::BaselineMissing && !right.TakeReady() &&
              right.ReceiveBytes() == old_bytes,
          "evicted baseline queues a full request without application publication");
  auto delayed_ack = pair.Transfer(false);
  Require(delayed_ack.bytes == Reply(false, 1001), "ordered delayed ACK");
  Require(left.Consume(delayed_ack) == SnapshotConsumeResult::Acknowledged,
          "bounded pending prefix retirement");
  auto request = pair.Transfer(false);
  Require(request.bytes == Reply(true, 1002), "independent NRR1 missing-baseline request");
  Require(left.Consume(request) == SnapshotConsumeResult::FullRequested && left.NeedsFullSnapshot(),
          "actual request forces a newer full send");
  Require(left.Submit(StreamState(3, false)) == SnapshotSubmitResult::Accepted,
          "explicit full recovery admission");
  data = pair.Transfer();
  CheckPacket(data, 1003, 0, true);
  Require(right.Consume(data) == SnapshotConsumeResult::SnapshotReady,
          "full recovery does not need missing baseline");
  ready = right.TakeReady();
  Require(bool(ready), "recovery output");
  CheckState(*ready, false);
  Require(left.Consume(pair.Transfer(false)) == SnapshotConsumeResult::Acknowledged &&
              left.AcknowledgedBaseline() == 1003 && !left.PendingSnapshots(),
          "recovery ACK retires the unacknowledged missing delta");
  for (unsigned n = 4; n <= 9; ++n) {
    Require(left.Submit(StreamState(n, false)) == SnapshotSubmitResult::Accepted,
            "successive foreign stream changes");
    data = pair.Transfer();
    CheckPacket(data, 1000 + n, IsFull(n) ? 0 : 999 + n, IsFull(n));
    Require(right.Consume(data) == SnapshotConsumeResult::SnapshotReady, "foreign change decode");
    ready = right.TakeReady();
    Require(bool(ready), "foreign output");
    CheckState(*ready, false);
    Require(left.Consume(pair.Transfer(false)) == SnapshotConsumeResult::Acknowledged,
            "foreign-state retention ACK");
  }
  Require(left.Submit(StreamState(10, false)) == SnapshotSubmitResult::Accepted &&
              left.AbandonPending() && !left.PendingSnapshots() &&
              left.AcknowledgedBaseline() == 1009 && left.NeedsFullSnapshot(),
          "explicit abandonment preserves ACKed baseline and retires only unacknowledged state");
  Require(left.Submit(StreamState(10, false)) == SnapshotSubmitResult::InvalidSnapshot,
          "abandoned snapshot IDs cannot be reused");
  Require(left.Submit(StreamState(11, false)) == SnapshotSubmitResult::Accepted,
          "newer full after abandoned pending snapshot");
  for (unsigned n = 10; n <= 11; ++n) {
    data = pair.Transfer();
    CheckPacket(data, 1000 + n, n == 11 ? 0 : 1009, n == 11);
    Require(right.Consume(data) == SnapshotConsumeResult::SnapshotReady,
            "already queued abandoned data still belongs to channel");
    ready = right.TakeReady();
    Require(bool(ready), "abandon sequence output");
    CheckState(*ready, false);
    const auto result = left.Consume(pair.Transfer(false));
    Require(result ==
                (n == 10 ? SnapshotConsumeResult::Ignored : SnapshotConsumeResult::Acknowledged),
            "late abandoned ACK cannot revive a baseline");
  }
  Require(left.AcknowledgedBaseline() == 1011 && !left.PendingSnapshots(),
          "only retained live ACK wins");
  Require(!left.Reset(2) && pair.a.Reset(2) &&
              left.Submit(StreamState(0, false, 2)) == SnapshotSubmitResult::EpochMismatch &&
              !left.TakeReady() && !left.AbandonPending() && left.Reset(2),
          "channel-first coordinated owner reset required");
  Require(pair.b.Reset(2) && right.Reset(2) && !left.Reset(2) && !left.Reset(0),
          "strictly newer independent epoch ownership");
  Require(left.Consume(ack) == SnapshotConsumeResult::EpochMismatch &&
              !left.AcknowledgedBaseline() && !left.TransmitBytes() && !right.ReceiveBytes(),
          "old epoch cannot acknowledge or retain content");
  for (unsigned n = 0; n < 2; ++n) {
    Require(left.Submit(StreamState(n, false, 2)) == SnapshotSubmitResult::Accepted,
            "fresh epoch stream submit");
    data = pair.Transfer();
    CheckPacket(data, 2000 + n, n ? 2000 : 0, !n);
    Require(right.Consume(data) == SnapshotConsumeResult::SnapshotReady,
            "fresh epoch baseline independent");
    ready = right.TakeReady();
    Require(bool(ready), "fresh epoch output");
    CheckState(*ready, false, 2);
    Require(left.Consume(pair.Transfer(false)) == SnapshotConsumeResult::Acknowledged,
            "fresh epoch ACK");
  }
  // Duplex ownership is independent even though peers share the same application channel/schema.
  Require(right.Submit(StreamState(0, true, 2)) == SnapshotSubmitResult::Accepted,
          "reverse stream admission");
  data = pair.Transfer(false);
  Require(left.Consume(data) == SnapshotConsumeResult::SnapshotReady, "reverse independent decode");
  ready = left.TakeReady();
  Require(bool(ready), "reverse output");
  CheckState(*ready, true, 2);
  Require(right.Consume(pair.Transfer()) == SnapshotConsumeResult::Acknowledged &&
              right.AcknowledgedBaseline() == 2000 && left.AcknowledgedBaseline() == 2001,
          "ACKed baselines do not leak across directions");
  std::optional<Snapshot> survives;
  {
    Portable local;
    SnapshotReplicationStream owner(local.b, LargeSchema());
    auto bytes =
        EncodeDeltaPacket(LargeSchema(), EncodeDelta(LargeSchema(), StreamState(0, true), nullptr));
    Require(owner.Consume({1, 1, bytes}) == SnapshotConsumeResult::SnapshotReady,
            "owned lifetime candidate");
    survives = owner.TakeReady();
    bytes.clear();
    Require(local.b.Reset(2) && owner.Reset(2), "owner lifetime reset");
  }
  Require(bool(survives), "taken snapshot survives owner/channel/source destruction");
  CheckState(*survives, true);
  std::cout << "NETWORK_SNAPSHOT_STREAM_MODEL actual_channel=1 golden=1 no_early_ack=1 sparse=1 "
               "foreign=1 eviction=1 full_request=1 recovery=1 abandon=1 late_ack=1 ownership=1 "
               "duplex=1 epoch2=1\n";
}
void Limits() {
  Portable pair;
  const auto schema = SmallSchema();
  SnapshotReplicationStream left(pair.a, schema), right(pair.b, schema);
  auto control = [&](bool request, std::uint64_t id) {
    return ReliableMessage{1, 1, Reply(request, id)};
  };
  for (auto id : {0ULL, 999ULL})
    Require(left.Consume(control(false, id)) == SnapshotConsumeResult::Malformed,
            "zero/future ACK refuses without state");
  for (unsigned n = 1; n <= 8; ++n)
    Require(left.Submit(Small(n, n)) == SnapshotSubmitResult::Accepted,
            "exact eight retained TX slots");
  Require(left.PendingSnapshots() == 8 &&
              left.Submit(Small(9, 9)) == SnapshotSubmitResult::Backpressure,
          "ninth snapshot refuses before channel/ID admission");
  Require(left.AbandonPending() && !left.PendingSnapshots() && !left.TransmitBytes(),
          "abandon releases all unacknowledged logical charges");
  Require(left.Consume(control(false, 8)) == SnapshotConsumeResult::Ignored &&
              left.Consume(control(true, 8)) == SnapshotConsumeResult::Ignored,
          "retired control cannot recover or acknowledge absent snapshot");
  // Eight previously queued messages remain in the borrowed channel; drain them explicitly.
  for (unsigned n = 1; n <= 8; ++n)
    pair.Transfer();
  Require(left.Submit(Small(9, 9)) == SnapshotSubmitResult::Accepted,
          "backpressure did not advance refused snapshot ID");
  auto first = pair.Transfer();
  Require(right.Consume(first) == SnapshotConsumeResult::SnapshotReady, "bounded initial output");
  auto decoded = right.TakeReady();
  Require(decoded && decoded->id == 9, "single owning ready snapshot");
  auto ack = pair.Transfer(false);
  Require(left.Consume(ack) == SnapshotConsumeResult::Acknowledged, "live baseline confirmation");
  // Unknown but previously submitted identities cannot replace the current ACKed baseline.
  for (unsigned n = 1; n <= 8; ++n)
    Require(left.Consume(control(false, n)) == SnapshotConsumeResult::Ignored,
            "retired ACK prefix ignored");
  Require(left.Consume(control(true, 10)) == SnapshotConsumeResult::Malformed &&
              left.AcknowledgedBaseline() == 9 && !left.NeedsFullSnapshot(),
          "future full request preserves current baseline policy");
  const auto before = left.TransmitBytes();
  for (unsigned kind = 0; kind < 6; ++kind) {
    auto invalid = Small(10, 1);
    if (kind == 0)
      invalid.id = 0;
    if (kind == 1)
      invalid.id = 9;
    if (kind == 2)
      invalid.fields[0].id = 0;
    if (kind == 3)
      invalid.fields[0].wire_type = WireType::Bytes;
    if (kind == 4)
      invalid.fields.erase(invalid.fields.begin());
    if (kind == 5)
      invalid.fields[0].payload = Pattern(65536, 1);
    Require(left.Submit(invalid) == SnapshotSubmitResult::InvalidSnapshot &&
                left.TransmitBytes() == before && !left.PendingSnapshots(),
            "invalid bounded input preserves stream and channel");
  }
  Require(left.Submit(Small(10, 10)) == SnapshotSubmitResult::Accepted,
          "valid after invalid candidates");
  auto second = pair.Transfer();
  Require(right.Consume(second) == SnapshotConsumeResult::SnapshotReady, "one ready slot filled");
  Require(left.Submit(Small(11, 11)) == SnapshotSubmitResult::Accepted,
          "following pending snapshot");
  auto third = pair.Transfer();
  const auto bytes = right.ReceiveBytes();
  Require(right.Consume(third) == SnapshotConsumeResult::Backpressure &&
              right.ReceiveBytes() == bytes,
          "ready slot refuses complete next data without partial state");
  decoded = right.TakeReady();
  Require(decoded && decoded->id == 10, "exact old ready data retained");
  Require(right.Consume(third) == SnapshotConsumeResult::SnapshotReady,
          "retry retained message after ready drain");
  decoded = right.TakeReady();
  Require(decoded && decoded->id == 11, "retry publishes complete next data");
  // Fresh pair exercises ACK-admission backpressure with a full outbound message queue.
  Portable blocked;
  SnapshotReplicationStream tx(blocked.a, schema), rx(blocked.b, schema);
  Require(tx.Submit(Small(1, 1)) == SnapshotSubmitResult::Accepted, "blocked receiver source");
  auto input = blocked.Transfer();
  for (unsigned n = 0; n < 8; ++n)
    Require(blocked.b.Queue({}), "fill external channel TX slots");
  Require(rx.Consume(input) == SnapshotConsumeResult::Backpressure && !rx.TakeReady() &&
              !rx.ReceiveBytes(),
          "ACK refusal cannot publish baseline or application output");
  for (unsigned n = 0; n < 8; ++n)
    blocked.Transfer(false);
  Require(rx.Consume(input) == SnapshotConsumeResult::SnapshotReady,
          "ACK admission retry commits complete state");
  decoded = rx.TakeReady();
  Require(decoded && decoded->id == 1, "strong publication after external backpressure");
  // Both stream budgets reach exactly128KiB independently of the channel's own wire charges.
  Portable budget;
  const ReplicationSchema bytes_schema{
      9, 1, {{1, WireType::Bytes, FieldCompatibility::Required, {}, "blob"}}};
  SnapshotReplicationStream budget_tx(budget.a, bytes_schema), budget_rx(budget.b, bytes_schema);
  for (unsigned n = 1; n <= 3; ++n) {
    Snapshot state{n, {{1, WireType::Bytes, Pattern(n < 3 ? 65458 : 51, n)}}, {}};
    Require(budget_tx.Submit(state) == SnapshotSubmitResult::Accepted,
            "exact bounded largest/remaining retention admission");
    const auto message = budget.Transfer();
    Require(budget_rx.Consume(message) == SnapshotConsumeResult::SnapshotReady,
            "exact bounded RX retention");
    auto output = budget_rx.TakeReady();
    Require(output && *output == state, "maximum exact output bytes");
  }
  Require(budget_tx.TransmitBytes() == 131072 && budget_rx.ReceiveBytes() == 131072 &&
              budget_tx.PendingSnapshots() == 3,
          "canonical bytes charge the entire retained snapshot, including metadata");
  Snapshot tiny{4, {{1, WireType::Bytes, {}}}, {}};
  Require(budget_tx.Submit(tiny) == SnapshotSubmitResult::Backpressure &&
              budget_tx.TransmitBytes() == 131072,
          "one more byte budget refuses despite free slots");
  Require(budget_tx.AbandonPending() && budget_tx.Submit(tiny) == SnapshotSubmitResult::Accepted,
          "explicit recovery releases unacknowledged budget without ID reuse");
  Require(budget_rx.Consume(budget.Transfer()) == SnapshotConsumeResult::SnapshotReady &&
              budget_rx.ReceiveBytes() == 131072 - 65493 + 35,
          "RX evicts oldest full canonical reservation before bounded publication");
  Require(bool(budget_rx.TakeReady()), "RX eviction keeps current output");
  Portable many;
  auto schema_input = bytes_schema;
  SnapshotReplicationStream fields(many.a, schema_input);
  schema_input =
      ReplicationSchema{99, 2, {{2, WireType::Bytes, FieldCompatibility::Required, {}, "other"}}};
  Snapshot state{1, {{1, WireType::Bytes, {}}}, {}};
  for (std::uint16_t n = 2; n <= 256; ++n)
    state.unknown_fields.push_back({n, WireType::Bytes, {}});
  Require(fields.Submit(state) == SnapshotSubmitResult::Accepted,
          "exact256 fields with independently copied original schema");
  auto field_wire = many.Transfer();
  DeltaPacket field_packet;
  Require(DecodeDeltaPacket(bytes_schema, field_wire.bytes, field_packet) == DeltaWireError::None,
          "caller schema replacement cannot relabel owned packet");
  state.id = 2;
  state.unknown_fields.push_back({257, WireType::Bytes, {}});
  Require(fields.Submit(state) == SnapshotSubmitResult::InvalidSnapshot &&
              fields.PendingSnapshots() == 1,
          "257th field refuses before copying or admission");
  // Constructor lower/hard bounds are validated before retaining public input.
  for (unsigned kind = 0; kind < 12; ++kind) {
    auto options = SnapshotStreamOptions{};
    if (kind == 0)
      options.maximum_wire_bytes = 77;
    if (kind == 1)
      options.maximum_wire_bytes = 65537;
    if (kind == 2)
      options.maximum_fields = 0;
    if (kind == 3)
      options.maximum_fields = 257;
    if (kind == 4)
      options.maximum_transmit_snapshots = 1;
    if (kind == 5)
      options.maximum_transmit_snapshots = 9;
    if (kind == 6)
      options.maximum_receive_baselines = 0;
    if (kind == 7)
      options.maximum_receive_baselines = 9;
    if (kind == 8)
      options.maximum_retained_bytes = 131071;
    if (kind == 9)
      options.maximum_retained_bytes = 131073;
    MessageChannelOptions channel_options;
    if (kind == 10)
      channel_options.maximum_message_bytes = 128;
    ReliableMessageChannel channel(blocked.client, 1, channel_options);
    const ReplicationSchema source = kind == 11 ? ReplicationSchema{7,
                                                                    1,
                                                                    {{1,
                                                                      WireType::Bytes,
                                                                      FieldCompatibility::Required,
                                                                      {},
                                                                      std::string(65, 'x')}}}
                                                : schema;
    bool threw = false;
    try {
      SnapshotReplicationStream invalid(channel, source, options);
    } catch (const std::invalid_argument &) {
      threw = true;
    }
    Require(threw, "invalid stream construction must refuse");
  }
  Portable terminal;
  SnapshotReplicationStream end(terminal.a, schema);
  const auto maximum = std::numeric_limits<std::uint64_t>::max();
  Require(end.Submit(Small(maximum, 1)) == SnapshotSubmitResult::Accepted && end.AbandonPending() &&
              end.Submit(Small(maximum, 1)) == SnapshotSubmitResult::InvalidSnapshot &&
              end.Submit(Small(1, 1)) == SnapshotSubmitResult::InvalidSnapshot,
          "terminal IDs do not wrap or revive after abandon");
  AllocationRollback();
  std::cout << "NETWORK_SNAPSHOT_STREAM_LIMITS slots8=1 bytes128k=1 fields256=1 schema_copy=1 "
               "controls=1 retired=1 required=1 input_bounds=1 "
               "ready_retry=1 ack_backpressure=1 transactional=1 allocation_rollback=1 "
               "constructor=1 id_max=1\n";
}
void Emit(bool request) {
  Portable pair;
  SnapshotStreamOptions options;
  options.maximum_receive_baselines = 1;
  SnapshotReplicationStream tx(pair.a, SmallSchema()), rx(pair.b, SmallSchema(), options);
  Require(tx.Submit(Small(1, 1)) == SnapshotSubmitResult::Accepted,
          "wire reference initial submit");
  Require(rx.Consume(pair.Transfer()) == SnapshotConsumeResult::SnapshotReady,
          "wire reference decode");
  auto ready = rx.TakeReady();
  Require(bool(ready), "wire reference output");
  auto reply = pair.Transfer(false);
  if (request) {
    Require(tx.Consume(reply) == SnapshotConsumeResult::Acknowledged,
            "wire reference baseline ACK");
    Require(tx.Submit(Small(2, 2)) == SnapshotSubmitResult::Accepted &&
                tx.Submit(Small(3, 3)) == SnapshotSubmitResult::Accepted,
            "wire reference withheld confirmations");
    Require(rx.Consume(pair.Transfer()) == SnapshotConsumeResult::SnapshotReady,
            "wire reference first sparse decode");
    Require(bool(rx.TakeReady()), "wire reference first sparse output");
    Require(rx.Consume(pair.Transfer()) == SnapshotConsumeResult::BaselineMissing,
            "wire reference actual eviction request");
    pair.Transfer(false);
    reply = pair.Transfer(false);
  }
  std::cout.write(reinterpret_cast<const char *>(reply.bytes.data()),
                  static_cast<std::streamsize>(reply.bytes.size()));
}
void ControlInput(bool retired) {
  Portable pair;
  SnapshotReplicationStream stream(pair.a, SmallSchema());
  for (unsigned n = 1; n <= 8; ++n)
    Require(stream.Submit(Small(n, n)) == SnapshotSubmitResult::Accepted,
            "independent control fixture pending ledger");
  if (retired)
    Require(stream.AbandonPending(), "independent control fixture retired ledger");
  std::array<char, 13> input{};
  std::cin.read(input.data(), input.size());
  const auto bytes =
      std::as_bytes(std::span(input).first(static_cast<std::size_t>(std::cin.gcount())));
  const auto result = stream.Consume({1, 1, {bytes.begin(), bytes.end()}});
  const char *name = result == SnapshotConsumeResult::Acknowledged    ? "ACK"
                     : result == SnapshotConsumeResult::FullRequested ? "REQUEST"
                     : result == SnapshotConsumeResult::Ignored       ? "IGNORED"
                                                                      : "REFUSED";
  std::cout << name << ' ' << stream.AcknowledgedBaseline() << ' ' << stream.PendingSnapshots()
            << ' ' << stream.NeedsFullSnapshot() << '\n';
}
} // namespace
int main(int argc, char **argv) {
  try {
    const std::string_view mode = argc > 1 ? argv[1] : "model";
#if defined(_WIN32)
    if (mode == "--emit-control" || mode == "--consume-control") {
      // The subprocess protocol requires exact binary controls and LF replies.
      Require(_setmode(_fileno(stdin), _O_BINARY) != -1 &&
                  _setmode(_fileno(stdout), _O_BINARY) != -1,
              "binary snapshot stream process standard streams");
    }
#endif
    if (mode == "--emit-control") {
      Require(argc == 3, "control emission mode");
      Emit(std::string_view(argv[2]) == "request");
    } else if (mode == "--consume-control") {
      ControlInput(argc > 2 && std::string_view(argv[2]) == "retired");
    } else if (mode == "model")
      Model();
    else if (mode == "limits")
      Limits();
    else
      Require(false, "unknown stream test mode");
    return 0;
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
