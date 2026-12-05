#include "DatagramPacingTestData.h"
#include <iostream>
#include <limits>
#include <string>
#include <string_view>
using namespace pacing_test;
namespace {
void Events(const FakeState &s, std::initializer_list<std::uint64_t> times,
            std::initializer_list<std::size_t> sizes) {
  const auto data = s.DataWrites();
  Require(data.size() == times.size() && data.size() == sizes.size(),
          "exact actual paced data count");
  auto t = times.begin();
  auto n = sizes.begin();
  for (const auto &write : data) {
    Require(write.time == *t++ && write.bytes.size() == *n++,
            "independent exact paced time and complete NXD byte charge");
  }
}
void Model() {
  Rig rig(Options(1024, 2048));
  for (unsigned n = 1; n <= 4; ++n)
    rig.Send(996, n);
  rig.Tick(0);
  Events(*rig.state, {0, 0}, {1024, 1024});
  rig.Tick(0);
  rig.Tick(999);
  Events(*rig.state, {0, 0}, {1024, 1024});
  rig.Tick(1000);
  rig.Tick(2000);
  Events(*rig.state, {0, 0, 1000, 2000}, {1024, 1024, 1024, 1024});
  const auto writes = rig.state->DataWrites();
  for (unsigned n = 0; n < 4; ++n)
    Require(writes[n].bytes == Wire(1, Data(996, n + 1)),
            "existing independent canonical NXD wire bytes unchanged");
  Rig legacy(Options(0, 0));
  for (unsigned n = 1; n <= 4; ++n)
    legacy.Send(996, n);
  legacy.Tick(0);
  Events(*legacy.state, {0, 0, 0, 0}, {1024, 1024, 1024, 1024});
  for (unsigned n = 0; n < 4; ++n)
    Require(legacy.state->DataWrites()[n].bytes == writes[n].bytes,
            "disabled profile keeps legacy bytes/admissions");
  Rig fifo;
  fifo.Send(996, 1);
  fifo.Tick(0);
  fifo.Send(996, 2);
  fifo.Send(0, 3);
  fifo.Tick(28);
  Events(*fifo.state, {0}, {1024});
  fifo.Tick(1000);
  Events(*fifo.state, {0, 1000}, {1024, 1024});
  fifo.Tick(1027);
  fifo.Tick(1028);
  Events(*fifo.state, {0, 1000, 1028}, {1024, 1024, 28});
  Rig fractional(Options(3, 1024));
  fractional.Send(996, 1);
  fractional.Tick(0);
  for (unsigned n = 2; n <= 4; ++n)
    fractional.Send(0, n);
  for (auto time : {9333ULL, 9334ULL, 18666ULL, 18667ULL, 27999ULL, 28000ULL})
    fractional.Tick(time);
  Events(*fractional.state, {0, 9334, 18667, 28000}, {1024, 28, 28, 28});
  Rig control(Options(1, 1024));
  control.Send(996, 1);
  control.Tick(0);
  control.Send(996, 2);
  control.state->Inject(1, 1, Data(0, 77, true));
  control.state->Inject(4, 19);
  control.Tick(1);
  Packet received;
  Require(control.transport->Poll(received) && received == Data(0, 77, true),
          "paced data budget cannot block actual inbound reliable retention");
  Require(std::ranges::any_of(control.state->writes,
                              [](const auto &w) { return w.bytes == Wire(2, {}, 1); }) &&
              std::ranges::any_of(control.state->writes,
                                  [](const auto &w) { return w.bytes == Wire(5, {}, 19); }),
          "ACK and pong bypass depleted data credits with unchanged exact bytes");
  control.Tick(60000);
  Require(std::ranges::any_of(control.state->writes,
                              [](const auto &w) { return w.bytes == Wire(4, {}, 1); }),
          "heartbeat bypasses depleted data credits");
  control.transport->Close();
  Require(!control.transport->IsOpen() && control.state->writes.back().bytes == Wire(3),
          "best-effort close bypasses depleted data credits");
  Events(*control.state, {0}, {1024});
  auto retry_options = Options();
  retry_options.retransmit_milliseconds = 10;
  retry_options.max_send_attempts = 2;
  Rig retry(retry_options);
  retry.Send(996, 1, true);
  retry.Tick(0);
  for (auto time : {10ULL, 100ULL, 999ULL}) {
    retry.Tick(time);
    Require(retry.transport->IsOpen(), "pacing waits do not consume actual retry attempts");
  }
  retry.Tick(1000);
  Events(*retry.state, {0, 1000}, {1024, 1024});
  Require(retry.state->DataWrites()[0].bytes == retry.state->DataWrites()[1].bytes,
          "retransmission shares complete data budget without changing packet identity");
  retry.state->Inject(2, 1);
  retry.Tick(1001);
  retry.Send(0, 2);
  retry.Tick(1027);
  retry.Tick(1028);
  Events(*retry.state, {0, 1000, 1028}, {1024, 1024, 28});
  auto blocked_options = Options();
  blocked_options.max_send_attempts = 1;
  blocked_options.retransmit_milliseconds = 1;
  Rig blocked(blocked_options);
  blocked.Send(996, 1, true);
  blocked.state->block_data = true;
  for (auto time : {0ULL, 1ULL, 1000ULL}) {
    blocked.Tick(time);
    Require(blocked.transport->IsOpen(), "blocked socket does not consume retry attempts");
  }
  Require(blocked.state->blocked == 3 && blocked.state->DataWrites().empty(),
          "all failed socket attempts remain uncharged");
  blocked.state->block_data = false;
  blocked.Tick(1000);
  blocked.state->Inject(2, 1);
  blocked.Tick(1001);
  Events(*blocked.state, {1000}, {1024});
  Require(blocked.transport->IsOpen(), "retry survives write backpressure and actual ACK");
  std::cout << "NETWORK_DATAGRAM_PACING_MODEL actual_transport=1 golden=1 disabled=1 burst=1 "
               "fifo=1 fractional=1 retransmit=1 blocked=1 attempts=1 ack=1 heartbeat=1 close=1\n";
}
void Limits() {
  for (const auto &[rate, burst] : std::array<std::pair<std::uint64_t, std::uint64_t>, 10>{
           {{0, 1024},
            {1, 0},
            {1, 1023},
            {1, 1048577},
            {16777217, 1024},
            {std::numeric_limits<std::uint64_t>::max(), 1024},
            {1, std::numeric_limits<std::uint64_t>::max()},
            {0, 1},
            {0, 1048576},
            {16777216, 0}}}) {
    auto state = std::make_shared<FakeState>();
    auto transport =
        CreateDatagramTransport(std::make_unique<FakeSocket>(state), Peer, Options(rate, burst));
    Require(!transport && !state->open,
            "invalid/half-enabled pacing bounds consume socket without a live transport");
  }
  Rig minimum(Options(1, 1024));
  minimum.Send(996, 1);
  minimum.Tick(0);
  minimum.Send(996, 2, true);
  for (auto time : {1ULL, 10000ULL, 60000ULL, 1023999ULL}) {
    minimum.Tick(time);
    Require(minimum.transport->IsOpen(),
            "unattempted pending packet cannot exhaust retries while waiting for credit");
  }
  minimum.Tick(1024000);
  minimum.state->Inject(2, 1);
  minimum.Tick(1024001);
  Events(*minimum.state, {0, 1024000}, {1024, 1024});
  Rig backwards;
  backwards.Send(996, 1);
  backwards.Tick(100);
  backwards.Send(996, 2);
  backwards.Tick(1099);
  backwards.Tick(2);
  backwards.Tick(100);
  Events(*backwards.state, {100}, {1024});
  backwards.Tick(1100);
  Events(*backwards.state, {100, 1100}, {1024, 1024});
  Rig readiness;
  readiness.state->ready = false;
  readiness.Send(996, 1);
  readiness.Send(996, 2);
  readiness.Tick(0);
  readiness.Tick(1000);
  Require(readiness.state->writes.empty(), "not-ready backend does not emit or start a data epoch");
  readiness.state->ready = true;
  readiness.Tick(1000);
  readiness.Tick(1999);
  readiness.Tick(2000);
  Events(*readiness.state, {1000, 2000}, {1024, 1024});
  Rig idle;
  idle.Send(996, 1);
  idle.Tick(0);
  idle.Tick(1000000);
  for (unsigned n = 2; n <= 4; ++n)
    idle.Send(996, n);
  idle.Tick(1000000);
  idle.Tick(1000000);
  Events(*idle.state, {0, 1000000}, {1024, 1024});
  idle.Tick(1001000);
  idle.Tick(1002000);
  Events(*idle.state, {0, 1000000, 1001000, 1002000}, {1024, 1024, 1024, 1024});
  auto maximum_options = Options(16777216, 1048576);
  maximum_options.max_queued_packets = 4096;
  maximum_options.max_datagrams_per_advance = 4096;
  Rig maximum(maximum_options);
  for (unsigned n = 1; n <= 1025; ++n)
    maximum.Send(996, n);
  maximum.Tick(0);
  Require(maximum.state->DataWrites().size() == 1024,
          "exact1MiB burst bound despite larger packet work/queue cap");
  maximum.Tick(0);
  Require(maximum.state->DataWrites().size() == 1024, "same clock cannot refill burst");
  maximum.Tick(1);
  Require(maximum.state->DataWrites().size() == 1025,
          "exact16MiB/s upper rate refills within one caller millisecond");
  Rig terminal;
  terminal.Send(996, 1);
  terminal.Tick(0);
  terminal.Send(996, 2);
  terminal.state->Inject(4, 9);
  terminal.Tick(std::numeric_limits<std::uint64_t>::max());
  terminal.Send(996, 3);
  terminal.Tick(std::numeric_limits<std::uint64_t>::max());
  terminal.Tick(1);
  Events(*terminal.state, {0, std::numeric_limits<std::uint64_t>::max()}, {1024, 1024});
  Require(
      terminal.transport->IsOpen(),
      "huge elapsed refill saturates without overflowing elapsed*rate or publishing extra data");
  auto work_options = Options(1024, 2048);
  work_options.max_datagrams_per_advance = 2;
  Rig work(work_options);
  for (unsigned n = 1; n <= 3; ++n)
    work.Send(0, n);
  work.Tick(0);
  Require(work.state->DataWrites().size() == 2,
          "existing per-advance packet work bound remains independent");
  work.Tick(0);
  Require(work.state->DataWrites().size() == 3,
          "remaining burst can be used by the next bounded advance");
  std::cout << "NETWORK_DATAGRAM_PACING_LIMITS bounds=1 socket_ownership=1 rate16m=1 burst1m=1 "
               "minimum=1 clock=1 readiness=1 idle_cap=1 uint64_max=1 work_budget=1\n";
}
void Schedule(std::string_view mode) {
  const bool fraction = mode == "fractional", burst = mode == "burst";
  Rig rig(Options(fraction ? 3 : 1024, burst ? 2048 : 1024));
  if (fraction) {
    rig.Send(996, 1);
    rig.Tick(0);
    for (unsigned n = 2; n <= 4; ++n)
      rig.Send(0, n);
    for (auto t : {9333ULL, 9334ULL, 18666ULL, 18667ULL, 27999ULL, 28000ULL})
      rig.Tick(t);
  } else if (burst) {
    for (unsigned n = 1; n <= 4; ++n)
      rig.Send(996, n);
    for (auto t : {0ULL, 0ULL, 1ULL, 999ULL, 1000ULL, 2000ULL})
      rig.Tick(t);
  } else if (mode == "blocked") {
    rig.Send(996, 1);
    rig.Send(996, 2);
    rig.state->block_data = true;
    rig.Tick(0);
    rig.Tick(1);
    rig.state->block_data = false;
    for (auto t : {1ULL, 1000ULL, 1001ULL})
      rig.Tick(t);
  } else if (mode == "idle") {
    rig.Send(996, 1);
    rig.Tick(0);
    rig.Tick(1000000);
    for (unsigned n = 2; n <= 4; ++n)
      rig.Send(996, n);
    for (auto t : {1000000ULL, 1000000ULL, 1001000ULL, 1002000ULL})
      rig.Tick(t);
  } else if (mode == "maximum") {
    rig.Send(996, 1);
    rig.Tick(0);
    rig.Send(996, 2);
    rig.state->Inject(4, 9);
    rig.Tick(std::numeric_limits<std::uint64_t>::max());
    rig.Send(996, 3);
    rig.Tick(std::numeric_limits<std::uint64_t>::max());
    rig.Tick(1);
  } else
    Require(false, "unknown schedule mode");
  std::cout << "{\"rate\":" << (fraction ? 3 : 1024) << ",\"burst\":" << (burst ? 2048 : 1024)
            << ",\"events\":[";
  bool first = true;
  for (const auto &w : rig.state->DataWrites()) {
    if (!first)
      std::cout << ',';
    first = false;
    std::uint64_t sequence = 0;
    for (unsigned n = 0; n < 8; ++n)
      sequence |= std::to_integer<std::uint64_t>(w.bytes[16 + n]) << (8 * n);
    std::cout << '[' << w.time << ',' << w.bytes.size() << ',' << sequence << ']';
  }
  std::cout << "]}\n";
}
} // namespace
int main(int argc, char **argv) {
  try {
    const std::string_view mode = argc > 1 ? argv[1] : "model";
    if (mode == "model")
      Model();
    else if (mode == "limits")
      Limits();
    else if (mode == "--emit-schedule") {
      Require(argc == 3, "schedule name required");
      Schedule(argv[2]);
    } else if (mode == "--accept-options") {
      Require(argc == 4, "pacing option values required");
      auto state = std::make_shared<FakeState>();
      const auto result =
          CreateDatagramTransport(std::make_unique<FakeSocket>(state), Peer,
                                  Options(std::stoull(argv[2]), std::stoull(argv[3])));
      std::cout << (result ? "VALID\n" : "REFUSED\n");
    } else
      Require(false, "unknown pacing mode");
    return 0;
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
