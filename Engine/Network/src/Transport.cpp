#include "Nexora/Network/Transport.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <limits>
#include <random>
#include <stdexcept>
#include <utility>

namespace nexora::network {
namespace {

constexpr std::uint8_t kHandshake = 1;
constexpr std::uint8_t kAccept = 2;
constexpr std::uint8_t kReject = 3;
constexpr std::uint8_t kDisconnect = 4;
constexpr std::uint8_t kUser = 5;
constexpr std::uint8_t kChallenge = 6;
constexpr std::uint8_t kConfirm = 7;
using SessionNonce = std::array<std::byte, 16>;
std::atomic<std::uint64_t> next_nonce{1};
bool Nonzero(const SessionNonce &nonce) {
  return std::ranges::any_of(nonce, [](std::byte value) { return value != std::byte{0}; });
}
Packet SessionPacket(std::uint8_t kind, const SessionNonce &client, const SessionNonce &server,
                     std::span<const std::byte> body = {}) {
  Packet packet{
      0, ChannelSemantics::ReliableOrdered, 0, {std::byte{kind}, std::byte{ConnectionWireVersion}}};
  packet.payload.reserve(ConnectionWireHeaderSize + body.size());
  packet.payload.insert(packet.payload.end(), client.begin(), client.end());
  packet.payload.insert(packet.payload.end(), server.begin(), server.end());
  packet.payload.insert(packet.payload.end(), body.begin(), body.end());
  return packet;
}

struct QueuedPacket {
  std::uint64_t delivery_time{};
  std::uint64_t order{};
  Packet packet;
};

struct SharedLink {
  std::array<std::deque<QueuedPacket>, 2> pending;
  std::array<bool, 2> open{true, true};
  std::array<std::uint64_t, 2> now{};
  std::array<std::uint64_t, 2> random_state{};
  std::uint64_t order{};
};

std::uint64_t NextRandom(std::uint64_t &state) {
  state ^= state << 13U;
  state ^= state >> 7U;
  state ^= state << 17U;
  return state;
}

class SimulatedTransport final : public INetTransport {
public:
  SimulatedTransport(std::shared_ptr<SharedLink> link, std::size_t side,
                     PacketSimulation simulation)
      : link_(std::move(link)), side_(side), simulation_(simulation) {
    link_->random_state[side_] = simulation_.seed == 0 ? 1 : simulation_.seed;
  }

  bool Send(Packet packet) override {
    const auto peer = 1U - side_;
    if (!IsOpen() || !link_->open[peer]) {
      return false;
    }
    auto &random = link_->random_state[side_];
    if ((NextRandom(random) % 100U) < std::min(simulation_.loss_percent, 100U)) {
      return true;
    }
    const auto jitter_range = static_cast<std::uint64_t>(simulation_.jitter_milliseconds) * 2U + 1U;
    const auto jitter_sample = static_cast<std::int64_t>(NextRandom(random) % jitter_range) -
                               static_cast<std::int64_t>(simulation_.jitter_milliseconds);
    const auto delay = std::max<std::int64_t>(
        0, static_cast<std::int64_t>(simulation_.latency_milliseconds) + jitter_sample);
    link_->pending[peer].push_back(
        {link_->now[side_] + static_cast<std::uint64_t>(delay), link_->order++, std::move(packet)});
    return true;
  }

  bool Poll(Packet &packet) override {
    auto &queue = link_->pending[side_];
    const auto selected =
        std::min_element(queue.begin(), queue.end(), [](const auto &lhs, const auto &rhs) {
          return std::pair{lhs.delivery_time, lhs.order} < std::pair{rhs.delivery_time, rhs.order};
        });
    if (selected == queue.end() || selected->delivery_time > link_->now[side_]) {
      return false;
    }
    packet = std::move(selected->packet);
    queue.erase(selected);
    return true;
  }

  void Advance(std::uint64_t now_milliseconds) override {
    link_->now[side_] = std::max(link_->now[side_], now_milliseconds);
  }
  void Close() override { link_->open[side_] = false; }
  bool IsOpen() const noexcept override { return link_->open[side_]; }

private:
  std::shared_ptr<SharedLink> link_;
  std::size_t side_{};
  PacketSimulation simulation_;
};

void AppendU32(std::vector<std::byte> &output, std::uint32_t value) {
  for (unsigned shift = 0; shift < 32; shift += 8) {
    output.push_back(static_cast<std::byte>((value >> shift) & 0xffU));
  }
}

std::uint32_t ReadU32(std::span<const std::byte> bytes) {
  std::uint32_t value{};
  for (unsigned index = 0; index < 4; ++index) {
    value |= std::to_integer<std::uint32_t>(bytes[index]) << (index * 8U);
  }
  return value;
}

} // namespace

TransportPair CreateSimulatedTransportPair(PacketSimulation client_to_server,
                                           PacketSimulation server_to_client) {
  auto link = std::make_shared<SharedLink>();
  return {std::make_unique<SimulatedTransport>(link, 0, client_to_server),
          std::make_unique<SimulatedTransport>(std::move(link), 1, server_to_client)};
}

TransportPair CreateLoopbackTransportPair() { return CreateSimulatedTransportPair(); }

Connection::Connection(INetTransport &transport, ProtocolIdentity identity, bool server,
                       ConnectionOptions options)
    : transport_(transport), identity_(std::move(identity)), server_(server),
      options_(std::move(options)) {
  if (options_.handshake_retry_milliseconds == 0 || options_.handshake_retry_milliseconds > 30000 ||
      options_.handshake_timeout_milliseconds < options_.handshake_retry_milliseconds * 2 ||
      options_.handshake_timeout_milliseconds > 60000)
    throw std::invalid_argument("invalid connection handshake deadlines");
}

std::optional<Connection::Nonce> Connection::NewNonce() const {
  Nonce result{};
  try {
    auto salt = std::span(result).first(8);
    if (options_.entropy_source) {
      if (!options_.entropy_source(salt))
        return {};
    } else {
      thread_local std::random_device entropy;
      for (std::size_t i = 0; i < salt.size(); i += 4) {
        const auto value = entropy();
        for (unsigned j = 0; j < 4; ++j)
          salt[i + j] = static_cast<std::byte>((value >> (j * 8U)) & 255U);
      }
    }
  } catch (...) {
    return {};
  }
  auto counter = next_nonce.load(std::memory_order_relaxed);
  do {
    if (counter == std::numeric_limits<std::uint64_t>::max())
      return {};
  } while (!next_nonce.compare_exchange_weak(counter, counter + 1, std::memory_order_relaxed));
  for (unsigned i = 0; i < 8; ++i)
    result[8 + i] = static_cast<std::byte>((counter >> (i * 8U)) & 255U);
  return result;
}
void Connection::ResetDelivery() {
  next_sequence_ = 0;
  last_sequenced_received_ = 0;
  received_.clear();
}
bool Connection::Connect() {
  if (server_ || state_ != ConnectionState::Disconnected || control_packet_ ||
      identity_.build_id.size() > 255)
    return false;
  const auto nonce = NewNonce();
  if (!nonce)
    return false;
  std::vector<std::byte> body;
  AppendU32(body, identity_.protocol_version);
  body.push_back(static_cast<std::byte>(identity_.build_id.size()));
  const auto *text = reinterpret_cast<const std::byte *>(identity_.build_id.data());
  body.insert(body.end(), text, text + identity_.build_id.size());
  auto hello = SessionPacket(kHandshake, *nonce, {}, body);
  if (!transport_.Send(hello))
    return false;
  client_nonce_ = *nonce;
  server_nonce_ = {};
  hello_packet_ = std::move(hello);
  rejection_ = RejectReason::None;
  ResetDelivery();
  proposal_.reset();
  handshake_clock_started_ = false;
  state_ = ConnectionState::Connecting;
  return true;
}
void Connection::Disconnect() {
  const auto client =
      state_ != ConnectionState::Connected && proposal_ ? proposal_->client : client_nonce_;
  const auto server =
      state_ != ConnectionState::Connected && proposal_ ? proposal_->server : server_nonce_;
  if (!transport_.IsOpen()) {
    control_packet_.reset();
  } else if (state_ != ConnectionState::Disconnected && Nonzero(client)) {
    auto notice = SessionPacket(kDisconnect, client, server);
    if (transport_.Send(notice))
      control_packet_.reset();
    else
      control_packet_ = std::move(notice);
  } else if (state_ != ConnectionState::Disconnected && control_packet_ &&
             (control_packet_->payload.empty() ||
              control_packet_->payload.front() != std::byte{kDisconnect})) {
    control_packet_.reset();
  }
  state_ = ConnectionState::Disconnected;
  rejection_ = RejectReason::None;
  ResetDelivery();
  client_nonce_ = server_nonce_ = {};
  proposal_.reset();
  hello_packet_.reset();
  handshake_clock_started_ = false;
}
void Connection::Tick(std::uint64_t now_milliseconds) {
  now_ = std::max(now_, now_milliseconds);
  transport_.Advance(now_);
  if (!transport_.IsOpen()) {
    Disconnect();
    return;
  }
  if (!server_ && state_ == ConnectionState::Connecting && !handshake_clock_started_) {
    handshake_start_ = last_hello_ = now_;
    handshake_clock_started_ = true;
  }
  const auto reject = [&](const Nonce &client, const Nonce &server, RejectReason reason) {
    const std::array body{static_cast<std::byte>(reason)};
    control_packet_ = SessionPacket(kReject, client, server, body);
    if (state_ != ConnectionState::Connected && (!proposal_ || proposal_->client == client)) {
      state_ = ConnectionState::Rejected;
      rejection_ = reason;
      proposal_.reset();
      ResetDelivery();
    }
  };
  // Expired challenges/attempts cannot be revived by a queued late Confirm or Accept.
  if (proposal_ && now_ - proposal_->started >= options_.handshake_timeout_milliseconds) {
    const auto expired = *proposal_;
    proposal_.reset();
    reject(expired.client, expired.server, RejectReason::HandshakeTimeout);
  }
  if (!server_ && state_ == ConnectionState::Connecting && handshake_clock_started_ &&
      now_ - handshake_start_ >= options_.handshake_timeout_milliseconds) {
    Disconnect();
    state_ = ConnectionState::Rejected;
    rejection_ = RejectReason::HandshakeTimeout;
  }
  Packet packet;
  while (transport_.Poll(packet)) {
    if (packet.payload.empty())
      continue;
    const auto kind = std::to_integer<std::uint8_t>(packet.payload[0]);
    const bool control = packet.channel == 0 &&
                         packet.semantics == ChannelSemantics::ReliableOrdered &&
                         packet.sequence == 0;
    if (packet.payload.size() < ConnectionWireHeaderSize) {
      if (server_ && kind == kHandshake && state_ != ConnectionState::Connected && !proposal_) {
        state_ = ConnectionState::Rejected;
        rejection_ = RejectReason::MalformedHandshake;
      }
      continue;
    }
    Nonce client{}, server{};
    std::copy_n(packet.payload.begin() + 2, client.size(), client.begin());
    std::copy_n(packet.payload.begin() + 18, server.size(), server.begin());
    const bool same_session =
        Nonzero(client) && Nonzero(server) && client == client_nonce_ && server == server_nonce_;
    const auto body = std::span(packet.payload).subspan(ConnectionWireHeaderSize);
    if (kind == kHandshake && server_) {
      if (!control || !Nonzero(client) || Nonzero(server))
        continue;
      if (packet.payload[1] != std::byte{ConnectionWireVersion}) {
        reject(client, {}, RejectReason::WireVersionMismatch);
        continue;
      }
      if (body.size() < 5 || body.size() != 5 + std::to_integer<std::size_t>(body[4])) {
        reject(client, {}, RejectReason::MalformedHandshake);
      } else if (ReadU32(body.first(4)) != identity_.protocol_version) {
        reject(client, {}, RejectReason::ProtocolMismatch);
      } else if (std::string(reinterpret_cast<const char *>(body.data() + 5), body.size() - 5) !=
                 identity_.build_id) {
        reject(client, {}, RejectReason::BuildMismatch);
      } else if (state_ == ConnectionState::Connected && client == client_nonce_) {
        control_packet_ = SessionPacket(kAccept, client_nonce_, server_nonce_);
      } else {
        if (!proposal_ || proposal_->client != client) {
          const auto nonce = NewNonce();
          if (!nonce) {
            reject(client, {}, RejectReason::SessionUnavailable);
            continue;
          }
          proposal_ = Proposal{client, *nonce, now_};
        }
        control_packet_ = SessionPacket(kChallenge, proposal_->client, proposal_->server);
        if (state_ != ConnectionState::Connected) {
          state_ = ConnectionState::Connecting;
          rejection_ = RejectReason::None;
        }
      }
      continue;
    }
    if (packet.payload[1] != std::byte{ConnectionWireVersion})
      continue;
    if (kind == kChallenge && !server_ && state_ == ConnectionState::Connecting && control &&
        body.empty() && client == client_nonce_ && Nonzero(client) && Nonzero(server)) {
      server_nonce_ = server;
      control_packet_ = SessionPacket(kConfirm, client, server);
    } else if (kind == kConfirm && server_ && control && body.empty() && Nonzero(client) &&
               Nonzero(server)) {
      if (state_ == ConnectionState::Connected && same_session) {
        control_packet_ = SessionPacket(kAccept, client_nonce_, server_nonce_);
      } else if (proposal_ && proposal_->client == client && proposal_->server == server) {
        client_nonce_ = client;
        server_nonce_ = server;
        proposal_.reset();
        ResetDelivery();
        state_ = ConnectionState::Connected;
        rejection_ = RejectReason::None;
        control_packet_ = SessionPacket(kAccept, client, server);
      }
    } else if (kind == kAccept && !server_ && state_ == ConnectionState::Connecting && control &&
               body.empty() && same_session) {
      state_ = ConnectionState::Connected;
      rejection_ = RejectReason::None;
      hello_packet_.reset();
      control_packet_.reset();
      handshake_clock_started_ = false;
    } else if (kind == kReject && !server_ && state_ == ConnectionState::Connecting && control &&
               body.size() == 1 && client == client_nonce_ && Nonzero(client) &&
               (!Nonzero(server) || server == server_nonce_)) {
      const auto reason = std::to_integer<unsigned>(body[0]);
      if (reason == 0 || reason > static_cast<unsigned>(RejectReason::HandshakeTimeout))
        continue;
      state_ = ConnectionState::Rejected;
      rejection_ = static_cast<RejectReason>(reason);
      hello_packet_.reset();
      control_packet_.reset();
      handshake_clock_started_ = false;
      client_nonce_ = server_nonce_ = {};
      ResetDelivery();
    } else if (kind == kDisconnect && control && body.empty()) {
      if (same_session) {
        state_ = ConnectionState::Disconnected;
        rejection_ = RejectReason::None;
        ResetDelivery();
        client_nonce_ = server_nonce_ = {};
        hello_packet_.reset();
        proposal_.reset();
        control_packet_.reset();
        handshake_clock_started_ = false;
      } else if (proposal_ && proposal_->client == client &&
                 (!Nonzero(server) || proposal_->server == server)) {
        proposal_.reset();
        control_packet_.reset();
        if (state_ != ConnectionState::Connected) {
          state_ = ConnectionState::Disconnected;
          rejection_ = RejectReason::None;
        }
      }
    } else if (kind == kUser && state_ == ConnectionState::Connected && same_session &&
               packet.sequence != 0 &&
               static_cast<unsigned>(packet.semantics) <=
                   static_cast<unsigned>(ChannelSemantics::ReliableOrdered)) {
      if (packet.semantics == ChannelSemantics::UnreliableSequenced &&
          packet.sequence <= last_sequenced_received_)
        continue;
      packet.payload.erase(packet.payload.begin(),
                           packet.payload.begin() + ConnectionWireHeaderSize);
      if (packet.semantics == ChannelSemantics::UnreliableSequenced)
        last_sequenced_received_ = packet.sequence;
      received_.push_back(std::move(packet));
    }
  }
  if (!transport_.IsOpen()) {
    Disconnect();
    return;
  }
  if (control_packet_ && transport_.Send(*control_packet_))
    control_packet_.reset();
  if (!server_ && state_ == ConnectionState::Connecting && !control_packet_ && hello_packet_ &&
      now_ - last_hello_ >= options_.handshake_retry_milliseconds &&
      transport_.Send(*hello_packet_))
    last_hello_ = now_;
}

bool Connection::Send(std::uint8_t channel, ChannelSemantics semantics,
                      std::span<const std::byte> payload) {
  if (state_ != ConnectionState::Connected || control_packet_ ||
      next_sequence_ == std::numeric_limits<std::uint64_t>::max() ||
      static_cast<unsigned>(semantics) > static_cast<unsigned>(ChannelSemantics::ReliableOrdered))
    return false;
  auto packet = SessionPacket(kUser, client_nonce_, server_nonce_, payload);
  packet.channel = channel;
  packet.semantics = semantics;
  packet.sequence = next_sequence_ + 1;
  if (!transport_.Send(std::move(packet)))
    return false;
  ++next_sequence_;
  return true;
}

bool Connection::Poll(Packet &packet) {
  if (received_.empty()) {
    return false;
  }
  packet = std::move(received_.front());
  received_.pop_front();
  return true;
}

bool Connection::PeekPendingPayloadSize(std::size_t &payload_size) const noexcept {
  if (received_.empty()) {
    return false;
  }
  payload_size = received_.front().payload.size();
  return true;
}

} // namespace nexora::network
