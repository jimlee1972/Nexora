#pragma once

#include "Nexora/Network/SocketProvider.h"

#include <cstddef>
#include <cstdint>

namespace nexora::network {

struct DatagramRouterOptions final {
  std::size_t max_peers{64};
  std::size_t max_packets_per_peer{64};
  std::size_t max_queued_packets{1024};
  std::size_t max_queued_bytes{1024 * 1024};
  std::size_t max_datagram_bytes{1200};
  std::size_t max_datagrams_per_pump{64};
};

struct DatagramRouterStatistics final {
  std::size_t peers{}, queued_packets{}, queued_bytes{};
  std::uint64_t received{}, routed{}, unknown_peer_drops{}, invalid_peer_drops{}, oversized_drops{},
      full_queue_drops{}, sent{}, send_refusals{};
};

// Owns one bound socket. Explicitly admitted numeric peers receive separate owning queues.
// Caller serialized; Pump alone advances/polls the physical socket. No automatic admission,
// authentication, worker threads, DNS or on-wire epochs are added. Code outlives every child.
class NEXORA_NETWORK_API DatagramRouter final {
public:
  ~DatagramRouter();
  DatagramRouter(const DatagramRouter &) = delete;
  DatagramRouter &operator=(const DatagramRouter &) = delete;
  [[nodiscard]] std::unique_ptr<IDatagramSocket> OpenPeer(const SocketEndpoint &peer);
  bool RemovePeer(const SocketEndpoint &peer);
  // Consumed datagrams, including drops, bounded by max_datagrams_per_pump. Clamps time.
  std::size_t Pump(std::uint64_t milliseconds);
  void Close();
  [[nodiscard]] bool IsOpen() const noexcept;
  [[nodiscard]] std::optional<SocketEndpoint> LocalEndpoint() const;
  [[nodiscard]] DatagramRouterStatistics Statistics() const noexcept;

private:
  struct Implementation;
  explicit DatagramRouter(std::shared_ptr<Implementation>);
  std::shared_ptr<Implementation> implementation_;
  friend NEXORA_NETWORK_API std::unique_ptr<DatagramRouter>
      CreateDatagramRouter(std::unique_ptr<IDatagramSocket>, DatagramRouterOptions);
};

// Ownership transfers even on rejection. Requires an open ready socket and a nonzero bound port.
// Returned peer sockets cannot Bind or target another peer. Closing one frees only its route;
// router Close/destruction invalidates all children and releases their queues and the OS port.
[[nodiscard]] NEXORA_NETWORK_API std::unique_ptr<DatagramRouter>
CreateDatagramRouter(std::unique_ptr<IDatagramSocket> socket, DatagramRouterOptions options = {});

} // namespace nexora::network
