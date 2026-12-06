#include "ReliableEntityEventTestData.h"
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
using namespace event_test;
namespace {
void Model() {
  EventPair p;
  const auto first = Event(1), second = Event(7), third = Event(9);
  Require(p.sender.Submit(first) == EntityEventSubmitResult::Accepted &&
              p.sender.Submit(second) == EntityEventSubmitResult::Accepted,
          "strict source gaps allowed, two admitted events");
  Require(p.sender.Submit(third) == EntityEventSubmitResult::Backpressure &&
              p.sender.PendingEvents() == 2 && p.sender.TransmitBytes() == 190,
          "pending exact charge retained before application commit");
  auto raw = p.transport.Transfer();
  Require(p.receiver.Consume(raw) == EntityEventConsumeResult::EventReady &&
              p.receiver.PendingCommit() == 1 && p.receiver.ReceiveBytes() == 95,
          "one decoded owning event retained");
  Require(p.receiver.Commit(1, 1) == EntityEventCommitResult::InvalidState,
          "no commit before owning Take");
  auto saved = Take(p.receiver, first);
  const auto before = Stats(p.receiver);
  Require(p.receiver.Consume(raw) == EntityEventConsumeResult::StaleEvent &&
              Stats(p.receiver) == before,
          "stale event never redelivers or ACKs");
  auto next = p.transport.Transfer();
  Require(p.receiver.Consume(next) == EntityEventConsumeResult::Backpressure &&
              !p.receiver.TakeEvent() && p.sender.PendingEvents() == 2,
          "Take alone neither ACKs nor frees source/receive obligations");
  Commit(p, 1, 1);
  Require(p.sender.PendingEvents() == 1 && p.sender.TransmitBytes() == 95 &&
              p.sender.LastAcknowledged() == 1,
          "exact application ACK releases only its pending ID");
  Require(p.receiver.Consume(next) == EntityEventConsumeResult::EventReady,
          "retry exact unaccepted next owning message");
  Take(p.receiver, second);
  Commit(p, 1, 7);
  Require(p.sender.PendingEvents() == 0 && !p.sender.TransmitBytes() &&
              p.receiver.LastCommitted() == 7,
          "two independent application commits, no duplicate delivery");
  Require(p.sender.Consume({1, 0, CommitBytes(1, 9)}) ==
                  EntityEventConsumeResult::IgnoredAcknowledgement &&
              p.sender.LastAcknowledged() == 7,
          "future never admitted ACK cannot release a source");
  Require(p.sender.Submit(third) == EntityEventSubmitResult::Accepted,
          "capacity reused only after exact ACK");
  Require(p.receiver.Consume(p.transport.Transfer()) == EntityEventConsumeResult::EventReady,
          "new admitted source after commit");
  auto owning = Take(p.receiver, third);
  Require(p.sender.Reset(2) && p.receiver.Reset(2), "strict channel-first epoch reset");
  Require(saved == first && owning == third &&
              p.receiver.Commit(1, 9) == EntityEventCommitResult::EpochMismatch,
          "owning taken events survive reset but cannot commit another session");
  const auto restart = Event(9, 2);
  Require(p.sender.Submit(restart) == EntityEventSubmitResult::Accepted &&
              p.receiver.Consume(p.transport.Transfer()) == EntityEventConsumeResult::EventReady,
          "same numeric event ID is a new epoch identity");
  Take(p.receiver, restart);
  Require(p.receiver.Commit(1, 9) == EntityEventCommitResult::EpochMismatch &&
              p.receiver.PendingCommit() == 9,
          "old taken event cannot commit new session same ID");
  Require(p.receiver.Consume(raw) == EntityEventConsumeResult::EpochMismatch,
          "old complete data cannot advance new epoch");
  Commit(p, 2, 9);
  std::optional<ReliableEntityEvent> after_owner;
  {
    EventPair short_lived;
    auto e = Event(1);
    Require(short_lived.sender.Submit(e) == EntityEventSubmitResult::Accepted &&
                short_lived.receiver.Consume(short_lived.transport.Transfer()) ==
                    EntityEventConsumeResult::EventReady,
            "lifetime source");
    after_owner = short_lived.receiver.TakeEvent();
  }
  Require(after_owner && *after_owner == first, "event outlives receiver/channel/socket owners");
  std::cout << "NETWORK_RELIABLE_ENTITY_EVENT_MODEL commit_barrier=1 take_no_ack=1 exact_ack=1 "
               "owning=1 pending_retry=1 stale=1 epochs=1 old_commit=1 source_gaps=1\n";
}
void Limits() {
  EventPair p(EventOptions(8, 200, 200));
  auto a = Event(1), b = Event(2), c = Event(3);
  Require(p.sender.Submit(a) == EntityEventSubmitResult::Accepted &&
              p.sender.Submit(b) == EntityEventSubmitResult::Accepted &&
              p.sender.Submit(c) == EntityEventSubmitResult::Backpressure &&
              p.sender.TransmitBytes() == 190,
          "aggregate pending byte cap is independent of source slot count");
  auto bad = Event(3);
  bad.target.generation = 0;
  Require(p.sender.Submit(bad) == EntityEventSubmitResult::InvalidEvent, "invalid target");
  bad = Event(3);
  bad.payload.id = 4;
  Require(p.sender.Submit(bad) == EntityEventSubmitResult::InvalidEvent,
          "event and payload IDs exact");
  bad = Event(3);
  bad.payload.fields.clear();
  Require(p.sender.Submit(bad) == EntityEventSubmitResult::InvalidEvent,
          "required schema fields cannot be omitted");
  bad = Event(3);
  bad.payload.unknown_fields.push_back(bad.payload.fields[0]);
  Require(p.sender.Submit(bad) == EntityEventSubmitResult::InvalidEvent,
          "duplicate across known/unknown rejected");
  bad = Event(3);
  bad.payload.unknown_fields[0].wire_type = static_cast<WireType>(0);
  Require(p.sender.Submit(bad) == EntityEventSubmitResult::InvalidEvent,
          "foreign wire type checked");
  bad = Event(3, 1, 110);
  Require(p.sender.Submit(bad) == EntityEventSubmitResult::InvalidEvent,
          "full event wire bound, no truncation");
  auto raw = p.transport.Transfer();
  const auto unchanged = Stats(p.receiver);
  auto reject = [&](ReliableMessage m, EntityEventConsumeResult expected) {
    Require(p.receiver.Consume(m) == expected && Stats(p.receiver) == unchanged,
            "malformed or foreign source leaves receiver unchanged");
  };
  auto forged = raw;
  forged.bytes.pop_back();
  reject(forged, EntityEventConsumeResult::Malformed);
  forged = raw;
  Put(forged.bytes, 24, 0, 4);
  reject(forged, EntityEventConsumeResult::Malformed);
  forged = raw;
  Put(forged.bytes, 4, 2, 8);
  reject(forged, EntityEventConsumeResult::EpochMismatch);
  forged = raw;
  forged.bytes[32 + 10] ^= std::byte{1};
  reject(forged, EntityEventConsumeResult::PayloadRejected);
  forged = raw;
  Put(forged.bytes, 32 + 8, 2, 2);
  reject(forged, EntityEventConsumeResult::PayloadRejected);
  forged = raw;
  Put(forged.bytes, 32 + 26, 257, 2);
  reject(forged, EntityEventConsumeResult::PayloadRejected);
  forged = raw;
  Put(forged.bytes, 32 + 28 + 3, 0xffffffffU, 4);
  reject(forged, EntityEventConsumeResult::PayloadRejected);
  forged = raw;
  Put(forged.bytes, 32 + 18, 9, 8);
  reject(forged, EntityEventConsumeResult::PayloadRejected);
  Require(p.receiver.Consume(raw) == EntityEventConsumeResult::EventReady,
          "exact source after refusal");
  Take(p.receiver, a);
  // Force ACK queue pressure without changing application commit identity.
  for (unsigned n = 0; n < 8; ++n)
    Require(p.transport.b.Queue({}), "fill actual commit backend slots");
  const auto awaiting = Stats(p.receiver);
  const auto channel = ChannelStats(p.transport.b);
  Require(p.receiver.Commit(1, 1) == EntityEventCommitResult::Backpressure &&
              Stats(p.receiver) == awaiting && ChannelStats(p.transport.b) == channel,
          "commit queue refusal is retryable without reapplying event");
  Require(p.receiver.Reset(2) && !p.receiver.Reset(2) && !p.receiver.Reset(0),
          "strict reset, no implicit abandon");
  EventPair maximum;
  const auto last = Event(UINT64_MAX);
  Require(maximum.sender.Submit(last) == EntityEventSubmitResult::Accepted &&
              maximum.receiver.Consume(maximum.transport.Transfer()) ==
                  EntityEventConsumeResult::EventReady,
          "terminal nonzero source IDs");
  Take(maximum.receiver, last);
  Commit(maximum, 1, UINT64_MAX);
  Require(maximum.sender.Submit(Event(1)) == EntityEventSubmitResult::InvalidEvent &&
              maximum.sender.Reset(UINT64_MAX) && maximum.receiver.Reset(UINT64_MAX),
          "source and epoch never wrap");
  const auto epoch_last = Event(1, UINT64_MAX);
  Require(maximum.sender.Submit(epoch_last) == EntityEventSubmitResult::Accepted &&
              maximum.receiver.Consume(maximum.transport.Transfer()) ==
                  EntityEventConsumeResult::EventReady,
          "terminal epoch actual message");
  Take(maximum.receiver, epoch_last);
  Commit(maximum, UINT64_MAX, 1);
  Require(!maximum.receiver.Reset(1), "terminal epoch cannot wrap");
  for (unsigned mode = 0; mode < 7; ++mode) {
    Portable t;
    auto o = EventOptions();
    if (mode == 0)
      o.maximum_wire_bytes = 59;
    if (mode == 1)
      o.maximum_wire_bytes = 65537;
    if (mode == 2)
      o.maximum_fields = 0;
    if (mode == 3)
      o.maximum_fields = 257;
    if (mode == 4)
      o.maximum_pending_events = 9;
    if (mode == 5)
      o.maximum_pending_bytes = 524289;
    if (mode == 6)
      o.maximum_pending_bytes = 65535;
    bool threw = false;
    try {
      ReliableEntityEventStream invalid(t.a, EventSchema(), o);
    } catch (const std::invalid_argument &) {
      threw = true;
    }
    Require(threw, "invalid options throw before publication");
  }
  for (unsigned mode = 0; mode < 4; ++mode) {
    Portable t;
    auto schema = EventSchema();
    if (mode == 0)
      schema = {0, 1, {{1, WireType::Bytes, FieldCompatibility::Required, {}, "x"}}};
    if (mode == 1)
      schema = {
          1, 1, {{1, WireType::Bytes, FieldCompatibility::Required, {}, std::string(65, 'x')}}};
    if (mode == 2)
      schema = {1, 1, {{1, static_cast<WireType>(0), FieldCompatibility::Required, {}, "x"}}};
    if (mode == 3)
      schema = {1, 1, {{1, WireType::Bytes, static_cast<FieldCompatibility>(9), {}, "x"}}};
    bool threw = false;
    try {
      ReliableEntityEventStream invalid(t.a, schema);
    } catch (const std::invalid_argument &) {
      threw = true;
    }
    Require(threw, "invalid bounded schema");
  }
  // ACKs retire only exact pending IDs, even when a newer admitted ID is acknowledged first.
  EventPair exact;
  Require(exact.sender.Submit(Event(1)) == EntityEventSubmitResult::Accepted &&
              exact.sender.Submit(Event(9)) == EntityEventSubmitResult::Accepted,
          "two exact pending records");
  Require(exact.sender.Consume({1, 0, CommitBytes(1, 9)}) ==
                  EntityEventConsumeResult::Acknowledged &&
              exact.sender.PendingEvents() == 1 && exact.sender.TransmitBytes() == 95,
          "newer ACK never cumulatively evicts older event");
  Require(exact.sender.Consume({1, 0, CommitBytes(1, 1)}) ==
                  EntityEventConsumeResult::Acknowledged &&
              !exact.sender.PendingEvents() && exact.sender.LastAcknowledged() == 9,
          "older exact ACK still releases its own event");
  unsigned constructor_failures = 0, submit_failures = 0, consume_failures = 0, commit_failures = 0;
  for (long step = 0; step < 128; ++step) {
    Portable t;
    auto schema = EventSchema();
    try {
      allocation_failure_after = step;
      ReliableEntityEventStream s(t.a, schema);
      allocation_failure_after = -1;
      break;
    } catch (const std::bad_alloc &) {
      allocation_failure_after = -1;
      ++constructor_failures;
      Require(t.a.QueuedMessages() == 0 && t.a.Epoch() == 1,
              "constructor failure never changes borrowed backend");
    }
  }
  for (long step = 0; step < 128; ++step) {
    EventPair q;
    auto event = Event(1);
    const auto before = Stats(q.sender);
    const auto backend = ChannelStats(q.transport.a);
    try {
      allocation_failure_after = step;
      const auto result = q.sender.Submit(event);
      allocation_failure_after = -1;
      Require(result == EntityEventSubmitResult::Accepted, "submit sweep eventually accepted");
      break;
    } catch (const std::bad_alloc &) {
      allocation_failure_after = -1;
      ++submit_failures;
      Require(Stats(q.sender) == before && ChannelStats(q.transport.a) == backend &&
                  event == Event(1),
              "all Submit allocations rollback stream/channel/source");
      Require(q.sender.Submit(event) == EntityEventSubmitResult::Accepted,
              "same source retries after allocation failure");
    }
  }
  for (long step = 0; step < 128; ++step) {
    EventPair q;
    auto event = Event(1);
    Require(q.sender.Submit(event) == EntityEventSubmitResult::Accepted, "consume sweep source");
    auto message = q.transport.Transfer();
    const auto before = Stats(q.receiver);
    const auto backend = ChannelStats(q.transport.b);
    try {
      allocation_failure_after = step;
      const auto result = q.receiver.Consume(message);
      allocation_failure_after = -1;
      Require(result == EntityEventConsumeResult::EventReady, "consume sweep eventually ready");
      break;
    } catch (const std::bad_alloc &) {
      allocation_failure_after = -1;
      ++consume_failures;
      Require(Stats(q.receiver) == before && ChannelStats(q.transport.b) == backend,
              "all Consume allocations rollback receiver/channel");
      Require(q.receiver.Consume(message) == EntityEventConsumeResult::EventReady,
              "same bytes retry after allocation failure");
    }
  }
  for (long step = 0; step < 32; ++step) {
    EventPair q;
    auto event = Event(1);
    Require(q.sender.Submit(event) == EntityEventSubmitResult::Accepted &&
                q.receiver.Consume(q.transport.Transfer()) == EntityEventConsumeResult::EventReady,
            "commit sweep source");
    allocation_failure_after = 0;
    auto own = q.receiver.TakeEvent();
    allocation_failure_after = -1;
    Require(own && *own == event, "TakeEvent has no allocations");
    const auto before = Stats(q.receiver);
    const auto backend = ChannelStats(q.transport.b);
    try {
      allocation_failure_after = step;
      const auto result = q.receiver.Commit(1, 1);
      allocation_failure_after = -1;
      Require(result == EntityEventCommitResult::Accepted, "commit sweep eventually accepted");
      break;
    } catch (const std::bad_alloc &) {
      allocation_failure_after = -1;
      ++commit_failures;
      Require(Stats(q.receiver) == before && ChannelStats(q.transport.b) == backend &&
                  *own == event,
              "all Commit allocations preserve retryable identity/backend/owning event");
      Commit(q, 1, 1);
    }
  }
  Require(constructor_failures > 2 && submit_failures > 8 && consume_failures > 3 &&
              commit_failures > 0,
          "full allocation sweeps exercised staging/backend paths");
  std::cout
      << "NETWORK_RELIABLE_ENTITY_EVENT_LIMITS bytes=1 slots=1 shapes=1 exact_schema=1 required=1 "
         "malformed=1 commit_backpressure=1 epochs=1 maximum=1 constructor=1 submit_allocation=1 "
         "consume_allocation=1 commit_allocation=1 noalloc_take=1 exact_ack=1\n";
}
void Hex(const std::vector<std::byte> &bytes) {
  for (auto b : bytes)
    std::cout << std::hex << std::setw(2) << std::setfill('0') << std::to_integer<unsigned>(b);
  std::cout << std::dec;
}
void DecodeCorpus() {
  std::string text;
  while (std::cin >> text) {
    Require(text.size() % 2 == 0, "even corpus hex");
    std::vector<std::byte> bytes;
    for (std::size_t i = 0; i < text.size(); i += 2)
      bytes.push_back(static_cast<std::byte>(std::stoul(text.substr(i, 2), nullptr, 16)));
    EventPair p;
    const auto before = Stats(p.receiver);
    const auto result = p.receiver.Consume({1, 1, std::move(bytes)});
    std::cout << static_cast<unsigned>(result) << ' ' << (Stats(p.receiver) == before) << '\n';
  }
}
void Wire() {
  std::uint64_t id = 0, epoch = 0;
  std::size_t size = 0;
  while (std::cin >> id >> epoch >> size) {
    EventPair p;
    if (epoch != 1)
      Require(p.sender.Reset(epoch) && p.receiver.Reset(epoch), "wire epoch reset");
    auto event = Event(id, epoch, size);
    Require(p.sender.Submit(event) == EntityEventSubmitResult::Accepted, "wire source admitted");
    auto raw = p.transport.Transfer();
    Require(p.receiver.Consume(raw) == EntityEventConsumeResult::EventReady &&
                p.receiver.Commit(epoch, id) == EntityEventCommitResult::InvalidState,
            "wire commit barrier");
    Take(p.receiver, event);
    Require(p.sender.PendingEvents() == 1 && p.receiver.PendingCommit() == id,
            "owning Take is not commit");
    Require(p.receiver.Commit(epoch, id) == EntityEventCommitResult::Accepted,
            "wire application commit");
    auto ack = p.transport.Transfer(false);
    Require(p.sender.Consume(ack) == EntityEventConsumeResult::Acknowledged &&
                p.sender.Consume(ack) == EntityEventConsumeResult::IgnoredAcknowledgement &&
                p.receiver.Consume(raw) == EntityEventConsumeResult::StaleEvent,
            "wire exact ACK/stale references");
    std::cout << "{\"wire\":\"";
    Hex(raw.bytes);
    std::cout << "\",\"ack\":\"";
    Hex(ack.bytes);
    std::cout << "\",\"pending\":" << p.sender.PendingEvents()
              << ",\"bytes\":" << p.sender.TransmitBytes()
              << ",\"commit\":" << p.receiver.LastCommitted() << "}\n";
  }
}
} // namespace
int main(int argc, char **argv) {
  try {
    std::string_view mode = argc > 1 ? argv[1] : "model";
    if (mode == "model")
      Model();
    else if (mode == "limits")
      Limits();
    else if (mode == "--wire")
      Wire();
    else if (mode == "--decode")
      DecodeCorpus();
    else
      throw std::runtime_error("event test mode");
    return 0;
  } catch (const std::exception &e) {
    allocation_failure_after = -1;
    std::cerr << e.what() << '\n';
    return 1;
  }
}
