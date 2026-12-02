#pragma once

#include "Nexora/Network/Api.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace nexora::network {

enum class ChannelSemantics : std::uint8_t {
  Unreliable,
  UnreliableSequenced,
  ReliableOrdered,
};

struct Packet {
  std::uint8_t channel{};
  ChannelSemantics semantics{ChannelSemantics::Unreliable};
  std::uint64_t sequence{};
  std::vector<std::byte> payload;

  bool operator==(const Packet &) const = default;
};

class NEXORA_NETWORK_API INetTransport {
public:
  virtual ~INetTransport() = default;
  [[nodiscard]] virtual bool Send(Packet packet) = 0;
  [[nodiscard]] virtual bool Poll(Packet &packet) = 0;
  virtual void Advance(std::uint64_t now_milliseconds) = 0;
  virtual void Close() = 0;
  [[nodiscard]] virtual bool IsOpen() const noexcept = 0;
};

struct PacketSimulation {
  std::uint32_t loss_percent{};
  std::uint32_t latency_milliseconds{};
  std::uint32_t jitter_milliseconds{};
  std::uint64_t seed{1};
};

struct TransportPair {
  std::unique_ptr<INetTransport> client;
  std::unique_ptr<INetTransport> server;
};

[[nodiscard]] NEXORA_NETWORK_API TransportPair CreateLoopbackTransportPair();

[[nodiscard]] NEXORA_NETWORK_API TransportPair CreateSimulatedTransportPair(
    PacketSimulation client_to_server = {}, PacketSimulation server_to_client = {});

struct ProtocolIdentity {
  std::uint32_t protocol_version{};
  std::string build_id;
};

enum class ConnectionState : std::uint8_t {
  Disconnected,
  Connecting,
  Connected,
  Rejected,
};

enum class RejectReason : std::uint8_t {
  None,
  ProtocolMismatch,
  BuildMismatch,
  MalformedHandshake,
  WireVersionMismatch,
  SessionUnavailable,
  HandshakeTimeout,
};

inline constexpr std::uint8_t ConnectionWireVersion = 2;
inline constexpr std::size_t ConnectionWireHeaderSize = 34;
struct ConnectionOptions final {
  std::uint64_t handshake_retry_milliseconds{100};
  std::uint64_t handshake_timeout_milliseconds{10000};
  // Optional synchronous eight-byte public nonce salt source. Return false on unavailable entropy.
  // The library adds a library-wide non-wrapping counter; nonces are freshness tags, not
  // credentials.
  std::function<bool(std::span<std::byte>)> entropy_source;
};

class NEXORA_NETWORK_API Connection final {
public:
  Connection(INetTransport &transport, ProtocolIdentity identity, bool server,
             ConnectionOptions options = {});

  [[nodiscard]] bool Connect();
  void Disconnect();
  void Tick(std::uint64_t now_milliseconds);
  [[nodiscard]] bool Send(std::uint8_t channel, ChannelSemantics semantics,
                          std::span<const std::byte> payload);
  [[nodiscard]] bool Poll(Packet &packet);
  // Reports the next pending packet's payload size without dequeuing it, so a caller enforcing a
  // per-tick byte budget can decide whether to defer the packet to a later tick before Poll()'s
  // unconditional pop would otherwise discard that option.
  [[nodiscard]] bool PeekPendingPayloadSize(std::size_t &payload_size) const noexcept;

  [[nodiscard]] ConnectionState State() const noexcept { return state_; }
  [[nodiscard]] RejectReason Rejection() const noexcept { return rejection_; }

private:
  using Nonce = std::array<std::byte, 16>;
  struct Proposal final {
    Nonce client{}, server{};
    std::uint64_t started{};
  };
  [[nodiscard]] std::optional<Nonce> NewNonce() const;
  void ResetDelivery();
  INetTransport &transport_;
  ProtocolIdentity identity_;
  bool server_{};
  ConnectionOptions options_;
  ConnectionState state_{ConnectionState::Disconnected};
  RejectReason rejection_{RejectReason::None};
  std::uint64_t next_sequence_{};
  std::uint64_t last_sequenced_received_{};
  std::deque<Packet> received_;
  std::optional<Packet> control_packet_, hello_packet_;
  Nonce client_nonce_{}, server_nonce_{};
  std::optional<Proposal> proposal_;
  std::uint64_t now_{}, handshake_start_{}, last_hello_{};
  bool handshake_clock_started_{};
};

} // namespace nexora::network
