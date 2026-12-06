#pragma once
#include "DatagramPacingTestData.h"
#include "Nexora/Network/DatagramCongestion.h"
namespace congestion_test {
using namespace pacing_test;
inline DatagramCongestionOptions Controls(std::uint32_t initial = 2, std::uint32_t maximum = 8,
                                          std::uint32_t threshold = 4,
                                          std::uint64_t minimum_rto = 10,
                                          std::uint64_t maximum_rto = 1000) {
  return {initial, maximum, threshold, minimum_rto, maximum_rto};
}
inline DatagramTransportOptions Base(std::uint64_t rto = 100) {
  auto options = Options(0, 0);
  options.retransmit_milliseconds = rto;
  return options;
}
struct AdaptiveRig final {
  std::shared_ptr<FakeState> state = std::make_shared<FakeState>();
  std::unique_ptr<IAdaptiveDatagramTransport> transport;
  explicit AdaptiveRig(DatagramTransportOptions options = Base(),
                       DatagramCongestionOptions control = Controls()) {
    transport = CreateAdaptiveDatagramTransport(std::make_unique<FakeSocket>(state), Peer, options,
                                                control);
    Require(bool(transport), "actual explicit adaptive datagram factory");
  }
  void Send(std::uint64_t sequence, std::size_t bytes = 0, bool reliable = true) {
    Require(transport->Send(Data(bytes, sequence, reliable)), "actual bounded adaptive admission");
  }
  void Tick(std::uint64_t time) { transport->Advance(time); }
  void Ack(std::uint64_t id, std::uint64_t time) {
    state->Inject(2, id);
    Tick(time);
  }
  DatagramCongestionState State() const { return transport->CongestionState(); }
};
inline std::uint64_t WireID(std::span<const std::byte> bytes) {
  std::uint64_t id = 0;
  for (unsigned n = 0; n < 8; ++n)
    id |= std::to_integer<std::uint64_t>(bytes[8 + n]) << (8 * n);
  return id;
}
inline void Events(const FakeState &state, std::initializer_list<std::uint64_t> times,
                   std::initializer_list<std::uint64_t> ids) {
  const auto records = state.DataWrites();
  Require(records.size() == times.size() && records.size() == ids.size(),
          "exact actual adaptive wire event count");
  auto t = times.begin();
  auto id = ids.begin();
  for (const auto &record : records)
    Require(record.time == *t++ && WireID(record.bytes) == *id++,
            "independent exact oldest/window/retry wire schedule");
}
} // namespace congestion_test
