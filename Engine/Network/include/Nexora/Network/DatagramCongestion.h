#pragma once
#include "Nexora/Network/DatagramTransport.h"
namespace nexora::network {
struct DatagramCongestionOptions final {
  std::uint32_t initial_window_packets{2};
  std::uint32_t maximum_window_packets{64};
  std::uint32_t slow_start_threshold_packets{16};
  std::uint64_t minimum_retransmit_milliseconds{10};
  std::uint64_t maximum_retransmit_milliseconds{60000};
};
struct DatagramCongestionState final {
  bool enabled{};
  std::uint32_t window_packets{}, threshold_packets{}, in_flight_packets{};
  std::uint32_t peak_in_flight_packets{}, peak_window_packets{}, queued_packets{};
  std::uint64_t rto_milliseconds{}, srtt_eighth_milliseconds{}, rttvar_eighth_milliseconds{};
  std::uint64_t oldest_reliable_id{}, timer_rto_milliseconds{};
  std::uint64_t rtt_samples{}, acknowledged_packets{}, retransmitted_packets{}, timeout_events{};
  friend bool operator==(const DatagramCongestionState &,
                         const DatagramCongestionState &) = default;
};
// Explicit reliable-packet control. Like INetTransport, all calls and destruction are externally
// serialized. State is an owning value, without a callback or borrowed observer lifetime.
class NEXORA_NETWORK_API IAdaptiveDatagramTransport : public INetTransport {
public:
  ~IAdaptiveDatagramTransport() override;
  [[nodiscard]] virtual DatagramCongestionState CongestionState() const noexcept = 0;
};
// Takes ownership even on refusal. The old factory/options/base interface remain unchanged.
// Initial transport RTO must lie inside the adaptive1..60000ms bounds. Window max2..64,
// initial1..max, threshold2..max. Applies only to reliable first sends; controls/retries recover
// independently of a shrunken window. Optional Data pacing continues to charge accepted writes.
[[nodiscard]] NEXORA_NETWORK_API std::unique_ptr<IAdaptiveDatagramTransport>
CreateAdaptiveDatagramTransport(std::unique_ptr<IDatagramSocket>, SocketEndpoint,
                                DatagramTransportOptions options = {},
                                DatagramCongestionOptions congestion = {});
} // namespace nexora::network
