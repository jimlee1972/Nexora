#include "EntityViewStreamTestData.h"
#include <bit>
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
using namespace entity_stream_test;
namespace {
void Model() {
  OwnedPair pair;
  Require(pair.receiver.PumpViews() == EntityViewPumpResult::Empty && !pair.receiver.TakeEvent(),
          "unpublished owner has no implicit application work");
  const auto first = ViewState(0, false), second = ViewState(1, false), third = ViewState(2, false);
  pair.Send(first);
  pair.Ack();
  Require(pair.sender.AcknowledgedBaseline() == first.id && pair.receiver.Current().id == 0,
          "actual baseline ACK does not implicitly apply application view");
  Require(pair.receiver.PumpViews() == EntityViewPumpResult::Published &&
              pair.receiver.Current() == first &&
              pair.receiver.PumpViews() == EntityViewPumpResult::Backpressure,
          "explicit publication holds one owning event and applies event backpressure");
  pair.Send(second);
  pair.Ack();
  Require(pair.receiver.Current() == first &&
              pair.receiver.PumpViews() == EntityViewPumpResult::Backpressure,
          "backend ACK/control can progress while application event is held");
  Require(pair.sender.Submit(third).status == SnapshotSubmitResult::Accepted,
          "newer valid view source admission");
  auto blocked = pair.transport.Transfer();
  Require(pair.receiver.Consume(blocked) == SnapshotConsumeResult::Backpressure,
          "one backend ready snapshot bounds additional application demand");
  auto event = pair.receiver.TakeEvent();
  Require(event && event->epoch == 1 && event->snapshot_id == first.id && event->view == first &&
              event->changes.spawned.size() == 2 &&
              event->stage == EntityViewEventStage::Admission &&
              event->error == EntityViewError::None,
          "first owning complete lifecycle event");
  const auto retained = *event;
  Require(pair.receiver.PumpViews() == EntityViewPumpResult::Published &&
              pair.receiver.Current() == second,
          "drained event permits already ACKed backend ready application");
  event = pair.receiver.TakeEvent();
  Require(event && event->view == second &&
              event->changes.updated == std::vector<NetworkEntityID>{{2, 1}},
          "per-record sparse update yields exact owning application change");
  Require(pair.receiver.Consume(blocked) == SnapshotConsumeResult::SnapshotReady &&
              pair.receiver.PumpViews() == EntityViewPumpResult::Published &&
              pair.receiver.Current() == third,
          "same complete backpressured message retries without loss");
  Require(bool(pair.receiver.TakeEvent()), "take third event");
  pair.Ack();
  for (unsigned i = 3; i < 12; ++i) {
    const auto view = ViewState(i, false);
    const auto applied = Apply(
        pair, view, i == 10 ? EntityViewPumpResult::Rejected : EntityViewPumpResult::Published);
    Require(applied.view == view && applied.stage == EntityViewEventStage::Admission &&
                applied.error == (i == 10 ? EntityViewError::StaleEntity : EntityViewError::None),
            "owned generation/empty/re-entry/opaque and admission rejection events");
    if (i == 10)
      Require(pair.receiver.Current().id == 1009 && pair.sender.AcknowledgedBaseline() == 1010,
              "rejected old generation cannot commit despite actual remote baseline ACK");
  }
  Require(!pair.sender.PendingSnapshots() && pair.sender.LastSubmitted() == 1011 &&
              pair.receiver.HistoryIndices() == 2 && retained.view == first && retained.epoch == 1,
          "bounded owner diagnostics and independent retained event");
  Require(!pair.receiver.Reset(2) && pair.receiver.Current().id == 1011,
          "channel-first coordinated reset required");
  Require(pair.transport.a.Reset(2) && pair.transport.b.Reset(2) &&
              pair.receiver.PumpViews() == EntityViewPumpResult::EpochMismatch &&
              pair.sender.Submit(ViewState(0, false, 2)).status ==
                  SnapshotSubmitResult::EpochMismatch &&
              pair.sender.Reset(2) && pair.receiver.Reset(2),
          "borrowed channel reset fences owner until same strictly newer reset");
  Require(pair.receiver.Current().epoch == 2 && !pair.receiver.Current().id &&
              pair.receiver.HistoryIndices() == 0 && !pair.receiver.TakeEvent() &&
              !pair.receiver.HasPendingView() && pair.sender.LastSubmitted() == 0 &&
              pair.sender.NeedsFullSnapshot() && pair.sender.TransmitBytes() == 0 &&
              pair.receiver.ReceiveBytes() == 0,
          "coordinated reset clears all bounded source/baseline/application/event identities");
  const auto fresh = Apply(pair, ViewState(0, false, 2));
  Require(fresh.error == EntityViewError::None && fresh.view.epoch == 2 && retained.view == first &&
              retained.epoch == 1,
          "fresh epoch admits old generation1 and owning old observations remain independent");
  std::optional<EntityViewStreamEvent> escaped;
  {
    OwnedPair owner;
    escaped = Apply(owner, Fixture(0));
  }
  Require(escaped && escaped->view == Fixture(0) &&
              escaped->changes.spawned == std::vector<NetworkEntityID>{{7, 1}},
          "owning event survives stream/channel/source destruction");
  std::cout << "NETWORK_ENTITY_VIEW_STREAM_MODEL owned=1 explicit_pump=1 event=1 "
               "event_backpressure=1 ready_backpressure=1 same_message=1 ack_separate=1 "
               "generation=1 opaque=1 reset=1 owning=1\n";
}
void Rejection() {
  Portable pair;
  const auto schema = Schema();
  SnapshotReplicationStream raw(pair.a, EntityViewSnapshotSchema());
  EntityViewReplicationStream receiver(pair.b, schema);
  auto invalid = ViewStreamState(0, false);
  invalid.fields.back().payload[0] ^= std::byte{1};
  Require(raw.Submit(invalid) == SnapshotSubmitResult::Accepted &&
              receiver.Consume(pair.Transfer()) == SnapshotConsumeResult::SnapshotReady &&
              raw.Consume(pair.Transfer(false)) == SnapshotConsumeResult::Acknowledged &&
              receiver.PumpViews() == EntityViewPumpResult::Rejected,
          "valid outer stream can ACK a structurally rejected inner view");
  auto event = receiver.TakeEvent();
  Require(event && event->epoch == 1 && event->stage == EntityViewEventStage::Conversion &&
              event->error == EntityViewError::Malformed && event->view.entities.empty() &&
              event->snapshot_id == 1000 && receiver.Current().id == 0 &&
              receiver.HistoryIndices() == 0 && raw.AcknowledgedBaseline() == 1000,
          "codec refusal publishes diagnostic event without application state");
  auto wrong_epoch = ViewStreamState(1, false, 2);
  wrong_epoch.id = 1001;
  Require(raw.Submit(wrong_epoch) == SnapshotSubmitResult::Accepted &&
              receiver.Consume(pair.Transfer()) == SnapshotConsumeResult::SnapshotReady &&
              receiver.PumpViews() == EntityViewPumpResult::Rejected,
          "inner epoch cannot choose application session namespace");
  event = receiver.TakeEvent();
  Require(event && event->epoch == 1 && event->stage == EntityViewEventStage::Admission &&
              event->error == EntityViewError::EpochMismatch && event->view.epoch == 2 &&
              receiver.Current().epoch == 1 && !receiver.Current().id,
          "epoch admission rejection distinct from codec failure");
}
void AllocationRollback() {
  for (bool submit : {false, true}) {
    bool complete = false;
    std::size_t failures = 0;
    for (long point = 0; point < 512; ++point) {
      OwnedPair pair;
      const auto view = Fixture(0);
      if (!submit) {
        pair.Send(view);
        pair.Ack();
      }
      const auto current = pair.receiver.Current();
      const auto history = pair.receiver.HistoryIndices();
      const auto queued = pair.transport.a.QueuedMessages();
      const auto ack_queued = pair.transport.b.QueuedMessages();
      const auto tx = pair.sender.TransmitBytes(), rx = pair.receiver.ReceiveBytes();
      bool threw = false, accepted = false;
      allocation_failure_after = point;
      try {
        accepted = submit ? pair.sender.Submit(view).status == SnapshotSubmitResult::Accepted
                          : pair.receiver.PumpViews() == EntityViewPumpResult::Published;
      } catch (const std::bad_alloc &) {
        threw = true;
      } catch (...) {
        allocation_failure_after = -1;
        throw;
      }
      allocation_failure_after = -1;
      if (accepted && !threw) {
        complete = true;
        break;
      }
      ++failures;
      Require(pair.receiver.Current() == current && pair.receiver.HistoryIndices() == history &&
                  !pair.receiver.TakeEvent() && pair.transport.a.QueuedMessages() == queued &&
                  pair.transport.b.QueuedMessages() == ack_queued &&
                  pair.sender.TransmitBytes() == tx && pair.receiver.ReceiveBytes() == rx,
              "every allocation exception preserves current/history/event/channel/baseline "
              "publication");
      if (submit) {
        Require(pair.sender.LastSubmitted() == 0 && !pair.sender.PendingSnapshots() &&
                    pair.sender.Submit(view).status == SnapshotSubmitResult::Accepted,
                "same source/fence retries after complete Submit staging exception");
      } else {
        Require(pair.receiver.HasPendingView() &&
                    pair.receiver.PumpViews() == EntityViewPumpResult::Published,
                "same retained raw view retries without re-consuming or re-ACKing message");
        auto event = pair.receiver.TakeEvent();
        Require(event && event->view == view && pair.receiver.Current() == view,
                "retried application publishes complete owning event once");
      }
    }
    Require(complete && failures > 10, "full Submit/Pump allocation stages exercised");
  }
}
void Limits() {
  Portable pair;
  const auto schema = Schema();
  auto refuses = [&](EntityViewStreamOptions options) {
    bool invalid = false;
    try {
      EntityViewReplicationStream owner(pair.a, schema, options);
    } catch (const std::invalid_argument &) {
      invalid = true;
    }
    Require(invalid && pair.a.QueuedMessages() == 0,
            "invalid owner options refuse without channel changes");
  };
  EntityViewStreamOptions options;
  options.views.maximum_bytes = 105;
  refuses(options);
  options = {};
  options.views.maximum_entities = 0;
  refuses(options);
  options = {};
  options.views.maximum_entities = 65;
  refuses(options);
  options = {};
  options.views.maximum_history_indices = 4097;
  refuses(options);
  options = {};
  options.views.maximum_fields = 0;
  refuses(options);
  options = {};
  options.snapshots.maximum_fields = 64;
  refuses(options);
  options = {};
  options.snapshots.maximum_wire_bytes = 65537;
  refuses(options);
  options = {};
  options.snapshots.maximum_transmit_snapshots = 1;
  refuses(options);
  options = {};
  options.snapshots.maximum_receive_baselines = 0;
  refuses(options);
  auto bad_schema = ReplicationSchema(
      7, 1, {{1, WireType::Bytes, FieldCompatibility::Required, {}, std::string(65, 'x')}});
  bool rejected = false;
  try {
    EntityViewReplicationStream invalid(pair.a, bad_schema);
  } catch (const std::invalid_argument &) {
    rejected = true;
  }
  Require(rejected, "schema names bounded before owning copy");
  options = {};
  options.views.maximum_bytes = 106;
  options.views.maximum_fields = 1;
  EntityViewReplicationStream tiny(pair.a, schema, options);
  Require(tiny.Submit({1, 1, {}}).status == SnapshotSubmitResult::Accepted &&
              tiny.LastSubmitted() == 1,
          "exact106-byte empty EVS1 fits normalized effective budget");
  Require(tiny.Submit(Fixture(1)).error == EntityViewError::Capacity && tiny.LastSubmitted() == 1 &&
              tiny.Submit({1, 1, {}}).error == EntityViewError::StaleFrame &&
              tiny.Submit({2, 2, {}}).status == SnapshotSubmitResult::EpochMismatch,
          "full byte/quota/epoch/frame rejection consumes no source fence");
  OwnedPair terminal;
  const auto maximum = std::numeric_limits<std::uint64_t>::max();
  const auto event = Apply(terminal, {1, maximum, {}});
  Require(event.view.id == maximum && terminal.sender.LastSubmitted() == maximum &&
              terminal.sender.Submit({1, maximum, {}}).error == EntityViewError::StaleFrame,
          "terminal frame accepted once without increment or wrap");
  Require(!terminal.receiver.Reset(1) && !terminal.receiver.Reset(2) &&
              terminal.receiver.Current().id == maximum,
          "wrong/old reset preserves live application state");
  Rejection();
  AllocationRollback();
  std::cout << "NETWORK_ENTITY_VIEW_STREAM_LIMITS options=1 schema=1 effective106=1 "
               "source_fences=1 codec_rejection=1 epoch_rejection=1 uint64_max=1 reset=1 "
               "submit_allocation=1 pump_allocation=1 retry_raw=1\n";
}
void PrintIDs(std::span<const NetworkEntityID> ids) {
  std::cout << '[';
  for (std::size_t i = 0; i < ids.size(); ++i) {
    if (i)
      std::cout << ',';
    std::cout << '[' << ids[i].index << ',' << ids[i].generation << ']';
  }
  std::cout << ']';
}
void Emit() {
  OwnedPair pair;
  std::cout << '[';
  for (unsigned i = 0; i < 6; ++i) {
    const auto view = Fixture(i);
    const auto event = Apply(
        pair, view, i == 5 ? EntityViewPumpResult::Rejected : EntityViewPumpResult::Published);
    if (i)
      std::cout << ',';
    std::cout << '[' << event.epoch << ',' << event.snapshot_id << ',' << unsigned(event.error)
              << ',' << unsigned(event.stage) << ',' << pair.receiver.Current().id << ','
              << pair.sender.AcknowledgedBaseline() << ',' << pair.receiver.HistoryIndices()
              << ",[";
    for (std::size_t e = 0; e < event.view.entities.size(); ++e) {
      if (e)
        std::cout << ',';
      const auto &record = event.view.entities[e];
      std::cout << '[' << record.entity.index << ',' << record.entity.generation << ','
                << std::to_integer<unsigned>(record.fields[0].payload[0]) << ']';
    }
    std::cout << "],";
    PrintIDs(event.changes.spawned);
    std::cout << ',';
    PrintIDs(event.changes.updated);
    std::cout << ',';
    PrintIDs(event.changes.departed);
    std::cout << ']';
  }
  std::cout << "]\n";
}
} // namespace
int main(int argc, char **argv) {
  try {
    const std::string_view mode = argc > 1 ? argv[1] : "model";
    if (mode == "model")
      Model();
    else if (mode == "limits")
      Limits();
    else if (mode == "--events")
      Emit();
    else
      Require(false, "unknown owned view stream mode");
    return 0;
  } catch (const std::exception &e) {
    allocation_failure_after = -1;
    std::cerr << e.what() << '\n';
    return 1;
  }
}
