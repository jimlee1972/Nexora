#pragma once

#include "Nexora/Network/SocketProvider.h"

#include <array>

namespace nexora::network {

struct DatagramTransportOptions final {
  std::size_t max_queued_packets{64};
  std::size_t max_received_packets{64};
  std::size_t max_datagrams_per_advance{64};
  std::uint64_t retransmit_milliseconds{100};
  std::uint32_t max_send_attempts{20};
  std::uint64_t heartbeat_milliseconds{1000};
  std::uint64_t peer_timeout_milliseconds{10000};
  // Both0 disables data pacing. Otherwise1..16MiB/s and1024..1MiB burst. Charges accepted
  // NXD Data bytes (28-byte envelope included), including retransmissions. ACK/heartbeat/close
  // controls and DTLS handshake/record/IP overhead are separate from this data budget.
  std::uint64_t data_bytes_per_second{};
  std::uint64_t burst_data_bytes{};
};

// Owns a bound socket and one canonical numeric peer. Reliable packets have bounded ACK/retry
// and ordered delivery. Caller-thread-only; Advance drives socket handshakes and wire traffic.
[[nodiscard]] NEXORA_NETWORK_API std::unique_ptr<INetTransport>
CreateDatagramTransport(std::unique_ptr<IDatagramSocket> socket, SocketEndpoint peer,
                        DatagramTransportOptions options = {});
inline constexpr std::size_t MaximumDatagramPacketPayload = 996;

struct DtlsPskOptions final {
  bool server{};
  std::string identity;
  // One externally provisioned high-entropy 256-bit key per peer; never logged or persisted.
  std::array<std::byte, 32> key{};
  std::uint64_t handshake_timeout_milliseconds{10000};
};

[[nodiscard]] NEXORA_NETWORK_API bool DtlsBackendAvailable() noexcept;
// Mutual PSK authentication, DTLS 1.2 / AES-128-GCM. No fallback to plaintext.
// Owns a bound socket and pins one peer. Bind on the returned wrapper is unsupported.
[[nodiscard]] NEXORA_NETWORK_API std::unique_ptr<IDatagramSocket>
CreateDtlsDatagramSocket(std::unique_ptr<IDatagramSocket> socket, SocketEndpoint peer,
                         const DtlsPskOptions &options);

} // namespace nexora::network
