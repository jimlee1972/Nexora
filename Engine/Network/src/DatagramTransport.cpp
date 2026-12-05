#include "NetworkInternal.h"
#include "Nexora/Network/DatagramCongestion.h"

#include <algorithm>
#include <deque>
#include <limits>
#include <map>
#include <utility>

namespace nexora::network {
namespace {
constexpr std::size_t kHeader = 28;
enum class Kind : std::uint8_t { Data = 1, Ack = 2, Close = 3, Ping = 4, Pong = 5 };
void Append(std::vector<std::byte> &bytes, std::uint64_t value, unsigned count) {
  for (unsigned i = 0; i < count; ++i)
    bytes.push_back(static_cast<std::byte>((value >> (8U * i)) & 255U));
}
std::uint64_t Read(std::span<const std::byte> bytes, std::size_t offset, unsigned count) {
  std::uint64_t value = 0;
  for (unsigned i = 0; i < count; ++i)
    value |= std::to_integer<std::uint64_t>(bytes[offset + i]) << (8U * i);
  return value;
}
std::vector<std::byte> Encode(Kind kind, const Packet &packet, std::uint64_t reliable_id) {
  std::vector<std::byte> bytes{std::byte{'N'},
                               std::byte{'X'},
                               std::byte{'D'},
                               std::byte{1},
                               static_cast<std::byte>(kind),
                               static_cast<std::byte>(packet.channel),
                               static_cast<std::byte>(packet.semantics),
                               std::byte{0}};
  bytes.reserve(kHeader + packet.payload.size());
  Append(bytes, reliable_id, 8);
  Append(bytes, packet.sequence, 8);
  Append(bytes, packet.payload.size(), 4);
  bytes.insert(bytes.end(), packet.payload.begin(), packet.payload.end());
  return bytes;
}
struct Frame final {
  Kind kind;
  Packet packet;
  std::uint64_t reliable_id{};
};
std::optional<Frame> Decode(std::span<const std::byte> bytes) {
  if (bytes.size() < kHeader || bytes.size() > kHeader + MaximumDatagramPacketPayload ||
      bytes[0] != std::byte{'N'} || bytes[1] != std::byte{'X'} || bytes[2] != std::byte{'D'} ||
      bytes[3] != std::byte{1} || bytes[7] != std::byte{0} ||
      Read(bytes, 24, 4) != bytes.size() - kHeader)
    return {};
  const auto kind = static_cast<Kind>(bytes[4]);
  const auto semantics = static_cast<ChannelSemantics>(bytes[6]);
  if (std::to_integer<unsigned>(bytes[6]) >
      static_cast<unsigned>(ChannelSemantics::ReliableOrdered))
    return {};
  Frame frame{kind,
              {std::to_integer<std::uint8_t>(bytes[5]), semantics, Read(bytes, 16, 8), {}},
              Read(bytes, 8, 8)};
  if (kind == Kind::Data) {
    if ((semantics == ChannelSemantics::ReliableOrdered) != (frame.reliable_id != 0))
      return {};
    frame.packet.payload.assign(bytes.begin() + kHeader, bytes.end());
  } else if (kind == Kind::Ack || kind == Kind::Close || kind == Kind::Ping || kind == Kind::Pong) {
    if (bytes.size() != kHeader || frame.packet.channel != 0 || frame.packet.sequence != 0 ||
        semantics != ChannelSemantics::Unreliable ||
        (kind != Kind::Close) != (frame.reliable_id != 0))
      return {};
  } else {
    return {};
  }
  return frame;
}
class DatagramTransport final : public IAdaptiveDatagramTransport {
public:
  DatagramTransport(std::unique_ptr<IDatagramSocket> socket, SocketEndpoint peer,
                    DatagramTransportOptions options,
                    std::optional<DatagramCongestionOptions> congestion = {})
      : socket_(std::move(socket)), peer_(std::move(peer)), options_(options),
        congestion_(congestion), data_credit_milli_(options.burst_data_bytes * 1000) {
    state_.rto_milliseconds = options.retransmit_milliseconds;
    if (congestion_) {
      state_.enabled = true;
      state_.window_packets = state_.peak_window_packets = congestion_->initial_window_packets;
      state_.threshold_packets = congestion_->slow_start_threshold_packets;
    }
  }
  ~DatagramTransport() override { Close(); }
  bool Send(Packet packet) override {
    if (!IsOpen() || packet.payload.size() > MaximumDatagramPacketPayload ||
        static_cast<unsigned>(packet.semantics) >
            static_cast<unsigned>(ChannelSemantics::ReliableOrdered) ||
        outgoing_.size() >= options_.max_queued_packets)
      return false;
    const bool reliable = packet.semantics == ChannelSemantics::ReliableOrdered;
    if (reliable && next_send_ == std::numeric_limits<std::uint64_t>::max())
      return false;
    const auto id = reliable ? next_send_ : 0;
    auto bytes = Encode(Kind::Data, packet, id);
    outgoing_.push_back({id, std::move(bytes), 0, 0});
    if (reliable)
      ++next_send_;
    return true;
  }
  bool Poll(Packet &packet) override {
    if (received_.empty() || !IsOpen())
      return false;
    packet = std::move(received_.front());
    received_.pop_front();
    return true;
  }
  void Advance(std::uint64_t now) override {
    if (!IsOpen())
      return;
    now_ = std::max(now_, now);
    socket_->Advance(now_);
    if (!socket_->IsOpen()) {
      Close();
      return;
    }
    if (!socket_->IsReady())
      return;
    if (!clock_started_) {
      clock_started_ = true;
      last_received_ = last_ping_ = now_;
      last_data_refill_ = now_;
    }
    RefillData();
    SocketDatagram datagram;
    for (std::size_t count = 0; count < options_.max_datagrams_per_advance; ++count) {
      if (!socket_->Poll(datagram))
        break;
      if (datagram.peer != peer_)
        continue;
      const auto frame = Decode(datagram.bytes);
      if (!frame)
        continue;
      if (frame->kind == Kind::Pong) {
        if (frame->reliable_id == pending_ping_) {
          last_received_ = now_;
          pending_ping_ = 0;
        }
        continue;
      }
      last_received_ = now_;
      if (frame->kind == Kind::Ping) {
        const auto pong = Encode(Kind::Pong, {}, frame->reliable_id);
        (void)socket_->SendTo(peer_, pong);
        continue;
      }
      if (frame->kind == Kind::Close) {
        Close();
        return;
      }
      if (frame->kind == Kind::Ack) {
        const auto found =
            std::find_if(outgoing_.begin(), outgoing_.end(), [&](const Outbound &entry) {
              return entry.id == frame->reliable_id && entry.attempts != 0;
            });
        if (found != outgoing_.end()) {
          const bool was_oldest = congestion_ && found->id == oldest_flight_;
          Acknowledged(found->id, found->attempts, found->last_sent);
          outgoing_.erase(found);
          if (was_oldest)
            RestartOldestTimer();
        }
        continue;
      }
      if (frame->packet.semantics != ChannelSemantics::ReliableOrdered) {
        if (received_.size() + reordered_.size() < options_.max_received_packets)
          received_.push_back(frame->packet);
        continue;
      }
      const auto id = frame->reliable_id;
      if (id >= next_receive_ && !reordered_.contains(id)) {
        const auto used = received_.size() + reordered_.size();
        // Reserve a slot for the missing in-order packet: out-of-order traffic must not deadlock
        // a full receive window while preventing the gap from ever entering it.
        const auto reserve = id == next_receive_ ? 0U : 1U;
        if (id - next_receive_ >= options_.max_received_packets ||
            used + reserve >= options_.max_received_packets)
          continue;
        reordered_.emplace(id, frame->packet);
        while (reordered_.contains(next_receive_)) {
          received_.push_back(std::move(reordered_.at(next_receive_)));
          reordered_.erase(next_receive_);
          if (next_receive_ == std::numeric_limits<std::uint64_t>::max()) {
            Close();
            return;
          }
          ++next_receive_;
        }
      }
      const auto ack = Encode(Kind::Ack, {}, id);
      (void)socket_->SendTo(peer_, ack); // A lost/blocked ACK is retried on duplicate data.
    }
    if (now_ - last_received_ >= options_.peer_timeout_milliseconds) {
      Close();
      return;
    }
    if (now_ - last_ping_ >= options_.heartbeat_milliseconds) {
      if (pending_ping_ == 0) {
        if (next_ping_ == std::numeric_limits<std::uint64_t>::max()) {
          Close();
          return;
        }
        pending_ping_ = next_ping_++;
      }
      const auto ping = Encode(Kind::Ping, {}, pending_ping_);
      if (socket_->SendTo(peer_, ping))
        last_ping_ = now_;
    }
    std::size_t sent = 0;
    for (auto at = outgoing_.begin();
         at != outgoing_.end() && sent < options_.max_datagrams_per_advance;) {
      if (at->attempts != 0 &&
          (congestion_ ? at->id != oldest_flight_ || now_ - timer_start_ < timer_rto_
                       : now_ - at->last_sent < options_.retransmit_milliseconds)) {
        ++at;
        continue;
      }
      if (at->attempts >= options_.max_send_attempts) {
        Close();
        return;
      }
      if (congestion_ && at->id && !at->attempts &&
          state_.in_flight_packets >= state_.window_packets) {
        ++at;
        continue;
      }
      const auto data_charge = static_cast<std::uint64_t>(at->bytes.size()) * 1000;
      // Wait for the first eligible packet rather than letting small later packets consume its
      // refill indefinitely. Neither waiting nor socket backpressure consumes retry attempts.
      if (options_.data_bytes_per_second && data_charge > data_credit_milli_)
        break;
      ++sent;
      if (!socket_->SendTo(peer_, at->bytes))
        break;
      if (options_.data_bytes_per_second)
        data_credit_milli_ -= data_charge;
      if (at->id == 0) {
        at = outgoing_.erase(at);
      } else {
        if (congestion_) {
          if (!at->attempts)
            FirstSent(at->id);
          else
            TimedOut();
        }
        ++at->attempts;
        at->last_sent = now_;
        ++at;
      }
    }
    if (!socket_->IsOpen())
      Close();
  }
  void Close() override {
    if (open_ && socket_->IsReady()) {
      std::array<std::byte, kHeader> notice{};
      notice[0] = std::byte{'N'};
      notice[1] = std::byte{'X'};
      notice[2] = std::byte{'D'};
      notice[3] = std::byte{1};
      notice[4] = static_cast<std::byte>(Kind::Close);
      (void)socket_->SendTo(peer_, notice);
    }
    open_ = false;
    socket_->Close();
    outgoing_.clear();
    reordered_.clear();
    received_.clear();
    state_.in_flight_packets = 0;
    oldest_flight_ = 0;
  }
  bool IsOpen() const noexcept override { return open_ && socket_->IsOpen(); }
  DatagramCongestionState CongestionState() const noexcept override {
    auto state = state_;
    state.queued_packets = static_cast<std::uint32_t>(outgoing_.size());
    state.oldest_reliable_id = oldest_flight_;
    state.timer_rto_milliseconds = oldest_flight_ ? timer_rto_ : 0;
    return state;
  }

private:
  static void Count(std::uint64_t &value) noexcept {
    if (value != std::numeric_limits<std::uint64_t>::max())
      ++value;
  }
  void FirstSent(std::uint64_t id) noexcept {
    if (!state_.in_flight_packets) {
      oldest_flight_ = id;
      timer_start_ = now_;
      timer_rto_ = state_.rto_milliseconds;
    }
    ++state_.in_flight_packets;
    state_.peak_in_flight_packets =
        std::max(state_.peak_in_flight_packets, state_.in_flight_packets);
    highest_sent_ = std::max(highest_sent_, id);
  }
  void RestartOldestTimer() noexcept {
    oldest_flight_ = 0;
    timer_start_ = now_;
    timer_rto_ = state_.rto_milliseconds;
    for (const auto &entry : outgoing_)
      if (entry.id && entry.attempts) {
        oldest_flight_ = entry.id;
        break;
      }
  }
  void Acknowledged(std::uint64_t id, std::uint32_t attempts, std::uint64_t sent) noexcept {
    if (!congestion_)
      return;
    --state_.in_flight_packets;
    Count(state_.acknowledged_packets);
    if (attempts == 1) {
      const auto sample =
          std::clamp(now_ - sent, std::uint64_t{1}, congestion_->maximum_retransmit_milliseconds) *
          8;
      auto &mean = state_.srtt_eighth_milliseconds;
      auto &variance = state_.rttvar_eighth_milliseconds;
      if (!mean) {
        mean = sample;
        variance = sample / 2;
      } else {
        const auto error = mean > sample ? mean - sample : sample - mean;
        variance = (3 * variance + error) / 4;
        mean = (7 * mean + sample) / 8;
      }
      state_.rto_milliseconds =
          std::clamp((mean + std::max(std::uint64_t{8}, 4 * variance) + 7) / 8,
                     congestion_->minimum_retransmit_milliseconds,
                     congestion_->maximum_retransmit_milliseconds);
      Count(state_.rtt_samples);
    }
    // ACKs from the flight present at a timeout release ownership but cannot inflate recovery.
    if (id <= recovery_until_)
      return;
    if (state_.window_packets < state_.threshold_packets)
      ++state_.window_packets;
    else if (state_.window_packets < congestion_->maximum_window_packets) {
      if (++ack_credit_ >= state_.window_packets) {
        ack_credit_ -= state_.window_packets;
        ++state_.window_packets;
      }
    } else
      ack_credit_ = 0;
    state_.window_packets = std::min(state_.window_packets, congestion_->maximum_window_packets);
    state_.peak_window_packets = std::max(state_.peak_window_packets, state_.window_packets);
  }
  void TimedOut() noexcept {
    Count(state_.retransmitted_packets);
    Count(state_.timeout_events);
    state_.threshold_packets = std::max(std::uint32_t{2}, state_.in_flight_packets / 2);
    state_.window_packets = 1;
    ack_credit_ = 0;
    recovery_until_ = highest_sent_;
    timer_start_ = now_;
    state_.rto_milliseconds = std::min(congestion_->maximum_retransmit_milliseconds,
                                       std::max(state_.rto_milliseconds, timer_rto_) * 2);
    timer_rto_ = state_.rto_milliseconds;
  }
  void RefillData() noexcept {
    const auto rate = options_.data_bytes_per_second;
    if (!rate)
      return;
    const auto room = options_.burst_data_bytes * 1000 - data_credit_milli_;
    const auto elapsed = now_ - last_data_refill_;
    last_data_refill_ = now_;
    if (!room)
      return;
    // Credit units are1/1000 byte, so rate(bytes/s)*elapsed(ms) is exact even below1byte/ms.
    // Compare against a bounded ceiling before multiplying an arbitrarily large elapsed clock.
    if (elapsed >= (room + rate - 1) / rate)
      data_credit_milli_ += room;
    else
      data_credit_milli_ += elapsed * rate;
  }
  struct Outbound final {
    std::uint64_t id{};
    std::vector<std::byte> bytes;
    std::uint64_t last_sent{};
    std::uint32_t attempts{};
  };
  std::unique_ptr<IDatagramSocket> socket_;
  SocketEndpoint peer_;
  DatagramTransportOptions options_;
  std::optional<DatagramCongestionOptions> congestion_;
  DatagramCongestionState state_;
  std::uint32_t ack_credit_{};
  std::uint64_t oldest_flight_{}, highest_sent_{}, recovery_until_{}, timer_start_{}, timer_rto_{};
  std::deque<Outbound> outgoing_;
  std::deque<Packet> received_;
  std::map<std::uint64_t, Packet> reordered_;
  std::uint64_t next_send_{1}, next_receive_{1}, now_{};
  std::uint64_t last_received_{}, last_ping_{}, pending_ping_{}, next_ping_{1};
  std::uint64_t data_credit_milli_{}, last_data_refill_{};
  bool open_{true}, clock_started_{};
};
std::unique_ptr<IAdaptiveDatagramTransport>
MakeDatagramTransport(std::unique_ptr<IDatagramSocket> socket, SocketEndpoint peer,
                      DatagramTransportOptions options,
                      std::optional<DatagramCongestionOptions> congestion) {
  const auto normalized = detail::NormalizeEndpoint(peer);
  const bool unpaced = options.data_bytes_per_second == 0 && options.burst_data_bytes == 0;
  const bool paced = options.data_bytes_per_second >= 1 &&
                     options.data_bytes_per_second <= 16 * 1024 * 1024 &&
                     options.burst_data_bytes >= 1024 && options.burst_data_bytes <= 1024 * 1024;
  if (!socket || !socket->IsOpen() || !normalized || normalized->port == 0 ||
      normalized->host == "0.0.0.0" || normalized->host == "::" ||
      options.max_queued_packets == 0 || options.max_queued_packets > 4096 ||
      options.max_received_packets == 0 || options.max_received_packets > 4096 ||
      options.max_datagrams_per_advance == 0 || options.max_datagrams_per_advance > 4096 ||
      options.retransmit_milliseconds == 0 || options.max_send_attempts == 0 ||
      options.max_send_attempts > 10000 || options.heartbeat_milliseconds == 0 ||
      options.heartbeat_milliseconds > 60000 ||
      options.peer_timeout_milliseconds < options.heartbeat_milliseconds * 2 ||
      options.peer_timeout_milliseconds > 3600000 || (!unpaced && !paced))
    return {};
  if (congestion) {
    const auto &c = *congestion;
    if (c.maximum_window_packets < 2 || c.maximum_window_packets > 64 ||
        !c.initial_window_packets || c.initial_window_packets > c.maximum_window_packets ||
        c.slow_start_threshold_packets < 2 ||
        c.slow_start_threshold_packets > c.maximum_window_packets ||
        !c.minimum_retransmit_milliseconds ||
        c.minimum_retransmit_milliseconds > c.maximum_retransmit_milliseconds ||
        c.maximum_retransmit_milliseconds > 60000 ||
        options.retransmit_milliseconds < c.minimum_retransmit_milliseconds ||
        options.retransmit_milliseconds > c.maximum_retransmit_milliseconds)
      return {};
  }
  return std::make_unique<DatagramTransport>(std::move(socket), *normalized, options, congestion);
}
} // namespace
IAdaptiveDatagramTransport::~IAdaptiveDatagramTransport() = default;
std::unique_ptr<INetTransport> CreateDatagramTransport(std::unique_ptr<IDatagramSocket> socket,
                                                       SocketEndpoint peer,
                                                       DatagramTransportOptions options) {
  return MakeDatagramTransport(std::move(socket), std::move(peer), options, {});
}
std::unique_ptr<IAdaptiveDatagramTransport>
CreateAdaptiveDatagramTransport(std::unique_ptr<IDatagramSocket> socket, SocketEndpoint peer,
                                DatagramTransportOptions options,
                                DatagramCongestionOptions congestion) {
  return MakeDatagramTransport(std::move(socket), std::move(peer), options, congestion);
}
} // namespace nexora::network
