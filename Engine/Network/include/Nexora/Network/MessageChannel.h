#pragma once
#include "Nexora/Network/DatagramTransport.h"
namespace nexora::network {
struct MessageChannelOptions final {
  std::uint8_t channel{3};
  std::size_t maximum_message_bytes{65536};
  std::size_t maximum_queued_bytes{131072};
  std::size_t maximum_queued_messages{8};
  std::size_t maximum_fragments_per_pump{32};
  std::uint64_t assembly_timeout_milliseconds{5000};
};
struct ReliableMessage final {
  std::uint64_t epoch{}, id{};
  std::vector<std::byte> bytes;
};
enum class MessageConsumeResult : std::uint8_t {
  Accepted,
  Complete,
  Ignored,
  Backpressure,
  Malformed,
  OutOfOrder,
  StaleEpoch,
  OtherChannel,
  ClockUnavailable,
  Disconnected
};
// Explicit application framing over one exclusively routed ReliableOrdered channel.
// Borrowed Connection outlives this noncopyable caller-thread owner. Host drives Connection,
// advances the channel clock and routes packets explicitly; no hidden socket polling or waits.
class NEXORA_NETWORK_API ReliableMessageChannel final {
public:
  static constexpr std::size_t HeaderBytes = 28;
  static constexpr std::size_t FragmentBytes =
      MaximumDatagramPacketPayload - ConnectionWireHeaderSize - HeaderBytes;
  explicit ReliableMessageChannel(Connection &, std::uint64_t epoch = 1,
                                  MessageChannelOptions options = {});
  ~ReliableMessageChannel();
  ReliableMessageChannel(const ReliableMessageChannel &) = delete;
  ReliableMessageChannel &operator=(const ReliableMessageChannel &) = delete;
  // Owning copy. Refusal/exception preserves queue/IDs; empty messages still consume a slot.
  bool Queue(std::span<const std::byte>);
  // Bounded admissions to Connection only. Admitted final fragments release the full TX charge.
  // Queue completion does not acknowledge remote reassembly or application consumption.
  std::size_t PumpSends();
  // Nondecreasing nonwrapping caller clock. Fixed first-fragment timeout discards one partial
  // message and advances its expected ID; duplicates do not renew this deadline.
  bool Advance(std::uint64_t now_milliseconds) noexcept;
  // Does not advance time or consume the caller's packet. Backpressure requires retaining and
  // retrying that packet before later packets on this ordered application channel.
  MessageConsumeResult Consume(const Packet &);
  [[nodiscard]] std::optional<ReliableMessage> TakeReady();
  // Strictly newer coordinated application epoch, required on reconnect. Clears all queues,
  // partial publication, IDs and channel clock; does not drive/reset the borrowed Connection.
  bool Reset(std::uint64_t epoch) noexcept;
  [[nodiscard]] std::uint64_t Epoch() const noexcept;
  [[nodiscard]] std::size_t MaximumMessageBytes() const noexcept;
  [[nodiscard]] std::size_t QueuedBytes() const noexcept;
  // Ready bytes plus the full declared size reserved by one partial message.
  [[nodiscard]] std::size_t BufferedBytes() const noexcept;
  [[nodiscard]] std::size_t QueuedMessages() const noexcept;
  [[nodiscard]] std::size_t ReadyMessages() const noexcept;
  [[nodiscard]] bool HasAssembly() const noexcept;
  [[nodiscard]] std::uint64_t ExpiredMessages() const noexcept;

private:
  struct Implementation;
  std::unique_ptr<Implementation> implementation_;
};
} // namespace nexora::network
