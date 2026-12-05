#pragma once
#include "SnapshotStreamNativeHost.h"
namespace pacing_native {
using namespace stream_test;
inline constexpr std::uint64_t Rate = 131072, Burst = 2048;
struct Witness final {
  struct Event final {
    std::uint64_t time{};
    std::size_t bytes{};
  };
  std::array<Event, 2048> events{};
  std::size_t count{}, total{};
  std::uint64_t now{};
  void Check() const {
    Require(count > 32 && total > 4 * Burst, "actual native paced large duplex data witness");
    for (std::size_t first = 0; first < count; ++first) {
      std::size_t bytes = 0;
      for (std::size_t last = first; last < count; ++last) {
        Require(events[last].time >= events[first].time, "actual native send clock monotonic");
        bytes += events[last].bytes;
        const auto elapsed = events[last].time - events[first].time;
        Require(elapsed < 60000 && bytes <= Burst + elapsed * Rate / 1000,
                "every actual plaintext Data interval obeys burst+elapsed rate");
      }
    }
  }
};
class Socket final : public IDatagramSocket {
public:
  Socket(std::unique_ptr<IDatagramSocket> socket, Witness &w)
      : socket_(std::move(socket)), witness(w) {}
  bool Bind(const SocketEndpoint &p) override { return socket_->Bind(p); }
  bool SendTo(const SocketEndpoint &p, std::span<const std::byte> b) override {
    const bool accepted = socket_->SendTo(p, b);
    const bool data = b.size() >= 28 && b[0] == std::byte{'N'} && b[1] == std::byte{'X'} &&
                      b[2] == std::byte{'D'} && b[3] == std::byte{1} && b[4] == std::byte{1};
    if (accepted && data) {
      Require(witness.count < witness.events.size() && b.size() <= 1024,
              "bounded actual plaintext Data witness");
      witness.events[witness.count++] = {witness.now, b.size()};
      witness.total += b.size();
    }
    return accepted;
  }
  bool Poll(SocketDatagram &d) override { return socket_->Poll(d); }
  void Advance(std::uint64_t now) override {
    witness.now = now;
    socket_->Advance(now);
  }
  bool IsReady() const noexcept override { return socket_->IsReady(); }
  void Close() override { socket_->Close(); }
  bool IsOpen() const noexcept override { return socket_->IsOpen(); }
  std::optional<SocketEndpoint> LocalEndpoint() const override { return socket_->LocalEndpoint(); }

private:
  std::unique_ptr<IDatagramSocket> socket_;
  Witness &witness;
};
} // namespace pacing_native
