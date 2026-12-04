#include "Nexora/Network/DatagramRouter.h"
#include "NetworkInternal.h"

#include <algorithm>
#include <deque>
#include <limits>
#include <type_traits>
#include <utility>

namespace nexora::network {
namespace {
std::optional<SocketEndpoint> Numeric(const SocketEndpoint &endpoint) {
  if (!endpoint.port || endpoint.host.empty() || endpoint.host.size() > 45)
    return {};
  return detail::NormalizeEndpoint(endpoint);
}
bool V6(const SocketEndpoint &endpoint) { return endpoint.host.find(':') != std::string::npos; }
void Increment(std::uint64_t &value) noexcept {
  if (value != (std::numeric_limits<std::uint64_t>::max)())
    ++value;
}
static_assert(std::is_nothrow_move_assignable_v<SocketDatagram>);
} // namespace

struct DatagramRouter::Implementation final {
  struct Peer final {
    SocketEndpoint endpoint;
    std::deque<SocketDatagram> received;
    bool active{true};
  };
  class Socket final : public IDatagramSocket {
  public:
    Socket(std::weak_ptr<Implementation> owner, std::shared_ptr<Peer> peer)
        : owner_(std::move(owner)), peer_(std::move(peer)) {}
    ~Socket() override { Close(); }
    bool Bind(const SocketEndpoint &) override { return false; }
    bool SendTo(const SocketEndpoint &endpoint, std::span<const std::byte> bytes) override {
      auto owner = owner_.lock();
      if (!owner || !peer_->active || !owner->IsOpen())
        return false;
      const auto canonical = Numeric(endpoint);
      if (!canonical || *canonical != peer_->endpoint ||
          bytes.size() > owner->options.max_datagram_bytes || !owner->socket->IsReady() ||
          !owner->socket->SendTo(peer_->endpoint, bytes)) {
        Increment(owner->statistics.send_refusals);
        return false;
      }
      Increment(owner->statistics.sent);
      return true;
    }
    bool Poll(SocketDatagram &datagram) override {
      auto owner = owner_.lock();
      if (!owner || !peer_->active || !owner->IsOpen() || peer_->received.empty())
        return false;
      const auto bytes = peer_->received.front().bytes.size();
      datagram = std::move(peer_->received.front());
      peer_->received.pop_front();
      --owner->statistics.queued_packets;
      owner->statistics.queued_bytes -= bytes;
      return true;
    }
    void Close() override {
      if (auto owner = owner_.lock())
        owner->Remove(peer_);
      else {
        peer_->active = false;
        peer_->received.clear();
      }
    }
    bool IsOpen() const noexcept override {
      const auto owner = owner_.lock();
      return peer_->active && owner && owner->IsOpen();
    }
    bool IsReady() const noexcept override {
      const auto owner = owner_.lock();
      return peer_->active && owner && owner->IsOpen() && owner->socket->IsReady();
    }
    std::optional<SocketEndpoint> LocalEndpoint() const override {
      const auto owner = owner_.lock();
      return peer_->active && owner && owner->IsOpen() ? std::optional{owner->local} : std::nullopt;
    }
    // Child Advance intentionally does not pump shared physical input.

  private:
    std::weak_ptr<Implementation> owner_;
    std::shared_ptr<Peer> peer_;
  };

  bool IsOpen() const noexcept { return active && socket->IsOpen(); }
  void Remove(const std::shared_ptr<Peer> &peer) noexcept {
    if (!peer->active)
      return;
    peer->active = false;
    for (const auto &datagram : peer->received) {
      --statistics.queued_packets;
      statistics.queued_bytes -= datagram.bytes.size();
    }
    peer->received.clear();
    // Pointer identity keeps an old closed child from removing a re-admitted endpoint.
    const auto at = std::ranges::find(peers, peer);
    if (at != peers.end())
      peers.erase(at);
  }
  void Stop() {
    if (!active)
      return;
    active = false;
    for (const auto &peer : peers) {
      peer->active = false;
      peer->received.clear();
    }
    peers.clear();
    statistics.queued_packets = statistics.queued_bytes = 0;
    socket->Close();
  }

  std::unique_ptr<IDatagramSocket> socket;
  SocketEndpoint local;
  DatagramRouterOptions options;
  DatagramRouterStatistics statistics;
  std::vector<std::shared_ptr<Peer>> peers;
  std::uint64_t time{};
  bool active{true};
};

std::unique_ptr<DatagramRouter> CreateDatagramRouter(std::unique_ptr<IDatagramSocket> socket,
                                                     DatagramRouterOptions options) {
  if (!socket || !socket->IsOpen() || !socket->IsReady() || !options.max_peers ||
      options.max_peers > 256 || !options.max_packets_per_peer ||
      options.max_packets_per_peer > 4096 || !options.max_queued_packets ||
      options.max_queued_packets > 16384 || !options.max_queued_bytes ||
      options.max_queued_bytes > 16 * 1024 * 1024 || !options.max_datagram_bytes ||
      options.max_datagram_bytes > 65507 || !options.max_datagrams_per_pump ||
      options.max_datagrams_per_pump > 4096)
    return {};
  const auto endpoint = socket->LocalEndpoint();
  const auto local = endpoint ? Numeric(*endpoint) : std::nullopt;
  if (!local)
    return {};
  auto state = std::make_shared<DatagramRouter::Implementation>();
  state->socket = std::move(socket);
  state->local = *local;
  state->options = options;
  state->peers.reserve(options.max_peers);
  return std::unique_ptr<DatagramRouter>(new DatagramRouter(std::move(state)));
}

DatagramRouter::DatagramRouter(std::shared_ptr<Implementation> state)
    : implementation_(std::move(state)) {}
DatagramRouter::~DatagramRouter() { Close(); }
bool DatagramRouter::IsOpen() const noexcept { return implementation_->IsOpen(); }
void DatagramRouter::Close() { implementation_->Stop(); }
std::optional<SocketEndpoint> DatagramRouter::LocalEndpoint() const {
  return IsOpen() ? std::optional{implementation_->local} : std::nullopt;
}
DatagramRouterStatistics DatagramRouter::Statistics() const noexcept {
  auto result = implementation_->statistics;
  result.peers = implementation_->peers.size();
  return result;
}
std::unique_ptr<IDatagramSocket> DatagramRouter::OpenPeer(const SocketEndpoint &endpoint) {
  auto &state = *implementation_;
  const auto peer = Numeric(endpoint);
  if (!state.IsOpen() || !peer || peer->host == "0.0.0.0" || peer->host == "::" ||
      V6(*peer) != V6(state.local) || state.peers.size() >= state.options.max_peers ||
      std::ranges::any_of(state.peers, [&](const auto &p) { return p->endpoint == *peer; }))
    return {};
  auto entry = std::make_shared<Implementation::Peer>();
  entry->endpoint = *peer;
  auto child = std::make_unique<Implementation::Socket>(implementation_, entry);
  state.peers.push_back(entry); // Capacity was reserved; publication cannot allocate.
  return child;
}
bool DatagramRouter::RemovePeer(const SocketEndpoint &endpoint) {
  const auto canonical = Numeric(endpoint);
  if (!canonical)
    return false;
  auto &state = *implementation_;
  const auto at =
      std::ranges::find_if(state.peers, [&](const auto &p) { return p->endpoint == *canonical; });
  if (at == state.peers.end())
    return false;
  auto peer = *at;
  state.Remove(peer);
  return true;
}
std::size_t DatagramRouter::Pump(std::uint64_t time) {
  auto &state = *implementation_;
  if (!state.IsOpen()) {
    state.Stop();
    return 0;
  }
  state.time = (std::max)(state.time, time);
  state.socket->Advance(state.time);
  if (!state.IsOpen()) {
    state.Stop();
    return 0;
  }
  if (!state.socket->IsReady())
    return 0;
  std::size_t consumed = 0;
  for (; consumed < state.options.max_datagrams_per_pump; ++consumed) {
    SocketDatagram datagram;
    if (!state.socket->Poll(datagram))
      break;
    Increment(state.statistics.received);
    const auto peer = Numeric(datagram.peer);
    if (!peer || V6(*peer) != V6(state.local)) {
      Increment(state.statistics.invalid_peer_drops);
      continue;
    }
    const auto at =
        std::ranges::find_if(state.peers, [&](const auto &p) { return p->endpoint == *peer; });
    if (at == state.peers.end()) {
      Increment(state.statistics.unknown_peer_drops);
      continue;
    }
    if (datagram.bytes.size() > state.options.max_datagram_bytes) {
      Increment(state.statistics.oversized_drops);
      continue;
    }
    const auto &entry = *at;
    if (entry->received.size() >= state.options.max_packets_per_peer ||
        state.statistics.queued_packets >= state.options.max_queued_packets ||
        datagram.bytes.size() > state.options.max_queued_bytes - state.statistics.queued_bytes) {
      Increment(state.statistics.full_queue_drops);
      continue;
    }
    const auto bytes = datagram.bytes.size();
    // Do not retain a provider's spare vector/string capacity in a bounded receive queue.
    SocketDatagram owned{*peer, {datagram.bytes.begin(), datagram.bytes.end()}};
    entry->received.push_back(std::move(owned));
    ++state.statistics.queued_packets;
    state.statistics.queued_bytes += bytes;
    Increment(state.statistics.routed);
  }
  if (!state.IsOpen())
    state.Stop();
  return consumed;
}

} // namespace nexora::network
