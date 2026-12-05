#pragma once
#include "SnapshotStreamTestData.h"
namespace stream_native {
using namespace stream_test;
// An explicit test host: socket/Connection ticking, packet routing, channel pumping and epoch
// barriers stay here. The stream never performs hidden I/O or owns a worker.
class Host final {
public:
  Host(Connection &c, bool server)
      : connection(c), channel(c), stream(channel, LargeSchema(), Options()),
        source_server(server) {}
  void Step(std::uint64_t now) {
    connection.Tick(now);
    Require(connection.State() == ConnectionState::Connected && channel.Advance(now),
            "live stream host clock/connection");
    Pump();
    if (pending_message) {
      if (!Message(*pending_message))
        return;
      pending_message.reset();
    }
    if (!Drain())
      return;
    if (pending_packet) {
      if (!Route(*pending_packet, now))
        return;
      pending_packet.reset();
    }
    for (unsigned n = 0; n < 64; ++n) {
      Packet p;
      if (!connection.Poll(p))
        break;
      if (!Route(p, now)) {
        pending_packet = std::move(p);
        break;
      }
      if (pending_message)
        break;
    }
    Progress(now);
    Pump();
    Progress(now);
  }
  bool Done() const { return phase == 2 && final_sent && peer_final; }
  bool Backpressure() const { return backpressure; }
  bool StaleObserved() const { return stale_received; }

private:
  static SnapshotStreamOptions Options() {
    SnapshotStreamOptions options;
    options.maximum_receive_baselines = 1;
    return options;
  }
  void Pump() {
    const bool work = channel.QueuedMessages() != 0;
    const auto admitted = channel.PumpSends();
    Require(admitted <= 32, "bounded real stream fragment pump");
    backpressure = backpressure || (work && admitted < 32 && channel.QueuedMessages() != 0);
  }
  bool Message(const ReliableMessage &message) {
    const bool data = message.bytes.size() >= 4 && message.bytes[0] == std::byte{'N'} &&
                      message.bytes[1] == std::byte{'D'} && message.bytes[2] == std::byte{'P'} &&
                      message.bytes[3] == std::byte{'1'};
    unsigned index = 0;
    if (data) {
      DeltaPacket packet;
      Require(DecodeDeltaPacket(LargeSchema(), message.bytes, packet) == DeltaWireError::None,
              "actual native stream framing");
      Require(packet.snapshot_id >= std::uint64_t(phase) * 1000,
              "native stream snapshot epoch namespace");
      index = static_cast<unsigned>(packet.snapshot_id - std::uint64_t(phase) * 1000);
      Require(index < (phase == 1 ? 12U : 2U) && packet.full_snapshot == IsFull(index, phase),
              "actual forced/full/foreign/sparse native policy");
      const auto baseline =
          packet.full_snapshot
              ? 0
              : (phase == 1 && index == 2 ? 1000 : std::uint64_t(phase) * 1000 + index - 1);
      Require(packet.baseline_id == baseline, "native delta chooses actually ACKed baseline only");
    }
    const auto before = stream.ReceiveBytes();
    const auto result = stream.Consume(message);
    if (result == SnapshotConsumeResult::Backpressure)
      return false;
    if (result == SnapshotConsumeResult::SnapshotReady) {
      Require(data && !(phase == 1 && index == 2),
              "native publication only after complete valid baseline");
      auto ready = stream.TakeReady();
      Require(bool(ready), "native owning complete stream output");
      CheckState(*ready, !source_server, phase);
      last_peer = ready->id;
      ++decoded;
    } else if (result == SnapshotConsumeResult::BaselineMissing) {
      Require(data && phase == 1 && index == 2 && ++missing == 1 && !stream.TakeReady() &&
                  stream.ReceiveBytes() == before,
              "native baseline eviction requests full with no publication");
    } else {
      Require(!data && (result == SnapshotConsumeResult::Acknowledged ||
                        result == SnapshotConsumeResult::FullRequested ||
                        result == SnapshotConsumeResult::Ignored),
              "native typed ACK/full-request routing");
      if (result == SnapshotConsumeResult::FullRequested)
        ++requests;
      if (result == SnapshotConsumeResult::Ignored && phase == 1 &&
          message.bytes == Reply(false, 1010))
        ++late_acks;
    }
    return true;
  }
  bool Drain() {
    while (auto message = channel.TakeReady()) {
      if (!Message(*message)) {
        pending_message = std::move(*message);
        return false;
      }
    }
    return true;
  }
  bool Route(const Packet &p, std::uint64_t now) {
    if (p.channel == 9) {
      Require(p.semantics == ChannelSemantics::ReliableOrdered && p.payload.size() == 1,
              "stream host control channel");
      if (p.payload[0] == std::byte{1})
        peer_ready = true;
      else {
        Require(p.payload[0] == std::byte{2}, "stream host control kind");
        peer_final = true;
      }
      Progress(now);
      return true;
    }
    const auto result = channel.Consume(p);
    if (result == MessageConsumeResult::Backpressure)
      return false;
    if (result == MessageConsumeResult::StaleEpoch) {
      Require(phase == 2, "stale stream data only after coordinated reset");
      stale_received = true;
    } else
      Require(result == MessageConsumeResult::Accepted ||
                  result == MessageConsumeResult::Complete ||
                  result == MessageConsumeResult::Ignored,
              "native stream fragment route");
    Drain();
    return true;
  }
  bool Control(unsigned value) {
    const std::array bytes{static_cast<std::byte>(value)};
    return connection.Send(9, ChannelSemantics::ReliableOrdered, bytes);
  }
  bool Submit(unsigned index) {
    const auto result = stream.Submit(StreamState(index, source_server, phase));
    Require(result == SnapshotSubmitResult::Accepted ||
                result == SnapshotSubmitResult::Backpressure,
            "native valid stream snapshot admission");
    return result == SnapshotSubmitResult::Accepted;
  }
  void Progress(std::uint64_t now) {
    const auto base = std::uint64_t(phase) * 1000;
    if (phase == 2 && !stale_sent) {
      const auto bytes = Reply(false, 1000);
      const auto packet = Frame(1, 99, bytes.size(), 0, bytes);
      stale_sent = connection.Send(packet.channel, packet.semantics, packet.payload);
      if (!stale_sent)
        return;
    }
    if (!next) {
      if (Submit(0))
        next = 1;
      else
        return;
    }
    if (next == 1 && stream.AcknowledgedBaseline() == base && last_peer >= base) {
      if (!Submit(1))
        return;
      next = 2;
      if (phase == 1) {
        // Build both sparse packets before consuming any ACK. Three34KiB canonical snapshots
        // fit the shared TX128KiB budget; the one-entry receiver evicts baseline1000 after1001.
        Require(Submit(2), "bounded deterministic two-delta batch");
        next = 3;
      }
    }
    if (phase == 1 && next == 3 && stream.NeedsFullSnapshot() &&
        stream.AcknowledgedBaseline() == 1001 && last_peer >= 1001 && missing == 1) {
      if (Submit(3))
        next = 4;
    }
    if (phase == 1 && next >= 4 && next <= 9 && stream.AcknowledgedBaseline() == base + next - 1 &&
        last_peer >= base + next - 1) {
      if (Submit(next))
        ++next;
    }
    if (phase == 1 && next == 10 && stream.AcknowledgedBaseline() == 1009 && last_peer >= 1009) {
      if (!Submit(10))
        return;
      Require(stream.AbandonPending() && stream.AcknowledgedBaseline() == 1009 &&
                  stream.NeedsFullSnapshot(),
              "native explicit pending abandonment");
      Require(Submit(11), "bounded newer forced full after abandonment");
      next = 12;
    }
    if (phase == 1 && next == 12 && stream.AcknowledgedBaseline() == 1011 && last_peer == 1011 &&
        !channel.QueuedMessages()) {
      Require(decoded == 11 && missing == 1 && requests == 1 && late_acks == 1 &&
                  !stream.PendingSnapshots(),
              "native exact decoded/missing/request/late-ACK totals");
      if (!ready_sent)
        ready_sent = Control(1);
      if (ready_sent && peer_ready) {
        Require(channel.Reset(2) && stream.Reset(2) && channel.Advance(now),
                "native coordinated channel then stream epoch reset");
        phase = 2;
        next = 0;
        decoded = missing = requests = late_acks = 0;
        last_peer = 0;
      }
    }
    if (phase == 2 && next == 2 && stream.AcknowledgedBaseline() == 2001 && last_peer == 2001 &&
        !channel.QueuedMessages() && stale_sent && stale_received) {
      Require(decoded == 2 && !missing && !requests && !stream.PendingSnapshots(),
              "native fresh epoch independent retained baselines");
      if (!final_sent)
        final_sent = Control(2);
    }
  }
  Connection &connection;
  ReliableMessageChannel channel;
  SnapshotReplicationStream stream;
  bool source_server{};
  unsigned phase{1}, next{};
  std::uint64_t last_peer{};
  std::size_t decoded{}, missing{}, requests{}, late_acks{};
  bool ready_sent{}, peer_ready{}, stale_sent{}, stale_received{}, final_sent{}, peer_final{},
      backpressure{};
  std::optional<Packet> pending_packet;
  std::optional<ReliableMessage> pending_message;
};
} // namespace stream_native
