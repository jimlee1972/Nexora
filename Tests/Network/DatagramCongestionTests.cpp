#include "DatagramCongestionTestData.h"
#include <iostream>
#include <limits>
#include <string>
#include <string_view>
using namespace congestion_test;
namespace {
void Model() {
  AdaptiveRig rtt;
  for (unsigned n = 1; n <= 3; ++n)
    rtt.Send(n);
  rtt.Tick(0);
  Events(*rtt.state, {0, 0}, {1, 2});
  auto s = rtt.State();
  Require(s.enabled && s.window_packets == 2 && s.in_flight_packets == 2 && s.queued_packets == 3 &&
              !s.rtt_samples,
          "window bounds actual reliable first sends before any ACK");
  rtt.Ack(1, 40);
  Events(*rtt.state, {0, 0, 40}, {1, 2, 3});
  s = rtt.State();
  Require(s.window_packets == 3 && s.in_flight_packets == 2 && s.rto_milliseconds == 120 &&
              s.srtt_eighth_milliseconds == 320 && s.rttvar_eighth_milliseconds == 160 &&
              s.rtt_samples == 1,
          "first actual ACK initializes independent RTT/variance and slow start");
  const auto unchanged = s;
  rtt.state->Inject(2, 1);
  rtt.state->Inject(2, 99);
  rtt.Tick(40);
  Require(rtt.State() == unchanged, "duplicate/future ACKs cannot create credit or samples");
  rtt.Ack(2, 80);
  s = rtt.State();
  Require(s.window_packets == 4 && s.rto_milliseconds == 145 && s.srtt_eighth_milliseconds == 360 &&
              s.rttvar_eighth_milliseconds == 200,
          "variance updates against prior SRTT with specified eighth-ms rounding");
  rtt.Ack(3, 120);
  s = rtt.State();
  Require(s.window_packets == 4 && s.rto_milliseconds == 160 && s.srtt_eighth_milliseconds == 395 &&
              s.rttvar_eighth_milliseconds == 220 && !s.in_flight_packets,
          "additive phase requires a complete window of ACK credit");
  for (unsigned n = 4; n <= 7; ++n)
    rtt.Send(n);
  rtt.Tick(120);
  for (unsigned n = 4; n <= 7; ++n)
    rtt.state->Inject(2, n);
  rtt.Tick(130);
  s = rtt.State();
  Require(s.window_packets == 5 && s.threshold_packets == 4 && s.rto_milliseconds == 152 &&
              s.srtt_eighth_milliseconds == 263 && s.rttvar_eighth_milliseconds == 238 &&
              s.rtt_samples == 7 && s.acknowledged_packets == 7 && s.peak_in_flight_packets == 4 &&
              !s.queued_packets,
          "independent7-ACK fixed-point and additive-increase reference");
  AdaptiveRig karn(Base(), Controls(4, 8, 8));
  for (unsigned n = 1; n <= 4; ++n)
    karn.Send(n);
  karn.Tick(0);
  karn.Ack(2, 40);
  karn.Tick(99);
  Events(*karn.state, {0, 0, 0, 0}, {1, 2, 3, 4});
  karn.Tick(100);
  karn.Tick(100);
  Events(*karn.state, {0, 0, 0, 0, 100}, {1, 2, 3, 4, 1});
  s = karn.State();
  Require(s.window_packets == 1 && s.threshold_packets == 2 && s.in_flight_packets == 3 &&
              s.rto_milliseconds == 240 && s.timeout_events == 1 && s.retransmitted_packets == 1,
          "only oldest outstanding expiry reduces window/backoffs once");
  karn.Ack(1, 110);
  s = karn.State();
  Require(s.rtt_samples == 1 && s.rto_milliseconds == 240 && s.window_packets == 1 &&
              s.in_flight_packets == 2,
          "retransmitted ACK releases flight but Karn skips RTT and old-flight growth");
  karn.Send(5);
  karn.Tick(110);
  karn.Tick(349);
  Events(*karn.state, {0, 0, 0, 0, 100}, {1, 2, 3, 4, 1});
  karn.Tick(350);
  Events(*karn.state, {0, 0, 0, 0, 100, 350}, {1, 2, 3, 4, 1, 3});
  karn.state->Inject(2, 3);
  karn.state->Inject(2, 4);
  karn.Tick(360);
  Events(*karn.state, {0, 0, 0, 0, 100, 350, 360}, {1, 2, 3, 4, 1, 3, 5});
  s = karn.State();
  Require(s.window_packets == 1 && s.rtt_samples == 2 && s.acknowledged_packets == 4 &&
              s.rto_milliseconds == 460 && s.srtt_eighth_milliseconds == 640 &&
              s.rttvar_eighth_milliseconds == 760 && s.in_flight_packets == 1,
          "oldest ACK restarts one timer, old flight drains and unsent data resumes");
  karn.Ack(5, 370);
  s = karn.State();
  Require(s.window_packets == 2 && s.rtt_samples == 3 && s.rto_milliseconds == 427 &&
              s.srtt_eighth_milliseconds == 570 && s.rttvar_eighth_milliseconds == 710 &&
              !s.in_flight_packets,
          "fresh post-recovery ACK grows from slow start again");
  AdaptiveRig backoff(Base(10), Controls(1, 2, 2, 1, 80));
  backoff.Send(1);
  backoff.Tick(0);
  for (auto time : {9ULL, 10ULL, 10ULL, 29ULL, 30ULL, 69ULL, 70ULL, 149ULL, 150ULL, 229ULL, 230ULL})
    backoff.Tick(time);
  Events(*backoff.state, {0, 10, 30, 70, 150, 230}, {1, 1, 1, 1, 1, 1});
  backoff.Ack(1, 231);
  s = backoff.State();
  Require(s.rto_milliseconds == 80 && s.retransmitted_packets == 5 && s.timeout_events == 5 &&
              !s.rtt_samples && s.acknowledged_packets == 1 && s.window_packets == 1,
          "exponential backoff saturates and retransmitted samples never initialize RTT");
  AdaptiveRig unreliable(Base(), Controls(1, 2, 2));
  unreliable.Send(1);
  unreliable.Send(2, 10, false);
  unreliable.Send(3);
  unreliable.Tick(0);
  Events(*unreliable.state, {0, 0}, {1, 0});
  Require(unreliable.State().in_flight_packets == 1 && unreliable.State().queued_packets == 2,
          "reliable window does not prevent separate unreliable Data");
  Rig legacy(Base());
  for (unsigned n = 1; n <= 3; ++n)
    legacy.Send(0, n, true);
  legacy.Tick(0);
  legacy.state->Inject(2, 2);
  legacy.Tick(40);
  legacy.Tick(100);
  const auto old = legacy.state->DataWrites();
  Require(old.size() == 5 && old[0].bytes == Wire(1, Data(0, 1, true), 1) && old[3].time == 100 &&
              WireID(old[3].bytes) == 1 && WireID(old[4].bytes) == 3,
          "old factory keeps its fixed per-packet timer/window-free golden behavior");
  std::cout << "NETWORK_DATAGRAM_CONGESTION_MODEL actual_transport=1 window=1 rtt=1 fixed_point=1 "
               "additive=1 karn=1 oldest=1 selective_ack=1 backoff=1 recovery=1 unreliable=1 "
               "legacy=1 golden=1\n";
}
void Limits() {
  for (unsigned kind = 0; kind < 12; ++kind) {
    auto c = Controls();
    auto base = Base();
    if (kind == 0)
      c.initial_window_packets = 0;
    if (kind == 1)
      c.initial_window_packets = 9;
    if (kind == 2)
      c.maximum_window_packets = 1;
    if (kind == 3)
      c.maximum_window_packets = 65;
    if (kind == 4)
      c.slow_start_threshold_packets = 1;
    if (kind == 5)
      c.slow_start_threshold_packets = 9;
    if (kind == 6)
      c.minimum_retransmit_milliseconds = 0;
    if (kind == 7)
      c.minimum_retransmit_milliseconds = 1001;
    if (kind == 8)
      c.maximum_retransmit_milliseconds = 60001;
    if (kind == 9)
      c.maximum_retransmit_milliseconds = 9;
    if (kind == 10)
      base.retransmit_milliseconds = 9;
    if (kind == 11)
      base.retransmit_milliseconds = 1001;
    auto state = std::make_shared<FakeState>();
    auto transport =
        CreateAdaptiveDatagramTransport(std::make_unique<FakeSocket>(state), Peer, base, c);
    Require(!transport && !state->open,
            "invalid adaptive bounds consume socket without publication");
  }
  auto base = Base();
  base.max_queued_packets = 128;
  AdaptiveRig maximum(base, Controls(64, 64, 64));
  for (unsigned n = 1; n <= 65; ++n)
    maximum.Send(n);
  maximum.Tick(0);
  maximum.Tick(0);
  Require(maximum.state->DataWrites().size() == 64 && maximum.State().in_flight_packets == 64,
          "exact64 reliable in-flight cap with larger queue");
  maximum.Ack(64, 1);
  Require(maximum.state->DataWrites().size() == 65 && maximum.State().in_flight_packets == 64 &&
              maximum.State().peak_in_flight_packets == 64,
          "only actual ACK reopens a bounded first-send slot");
  maximum.Tick(99);
  maximum.Tick(100);
  auto s = maximum.State();
  Require(s.window_packets == 1 && s.threshold_packets == 32 && s.in_flight_packets == 64 &&
              s.timeout_events == 1,
          "large existing flight drains across a shrunken window");
  maximum.Send(66);
  for (unsigned n = 1; n <= 63; ++n)
    maximum.state->Inject(2, n);
  maximum.state->Inject(2, 65);
  maximum.Tick(101);
  s = maximum.State();
  Require(s.in_flight_packets == 1 && s.queued_packets == 1 && s.window_packets == 1 &&
              s.acknowledged_packets == 65 && s.rtt_samples == 64 &&
              WireID(maximum.state->DataWrites().back().bytes) == 66,
          "bounded old-flight prefix retirement admits a fresh packet without old ACK inflation");
  AdaptiveRig blocked(Base(10), Controls(1, 2, 2, 1, 80));
  blocked.Send(1);
  blocked.state->block_data = true;
  for (auto time : {0ULL, 10ULL, 100ULL})
    blocked.Tick(time);
  s = blocked.State();
  Require(!s.in_flight_packets && !s.timeout_events && !s.rtt_samples && s.rto_milliseconds == 10,
          "blocked first sends do not start the timer or flight");
  blocked.state->Inject(2, 1);
  blocked.Tick(101);
  Require(blocked.State() == s, "unsent ACK cannot release or sample blocked data");
  blocked.state->block_data = false;
  blocked.Tick(101);
  blocked.Tick(110);
  blocked.state->block_data = true;
  blocked.Tick(111);
  blocked.Tick(1000);
  Require(blocked.State().in_flight_packets == 1 && !blocked.State().timeout_events &&
              blocked.State().rto_milliseconds == 10,
          "socket-refused retry does not backoff or reset oldest timer");
  blocked.state->block_data = false;
  blocked.Tick(1000);
  blocked.Ack(1, 1001);
  Events(*blocked.state, {101, 1000}, {1, 1});
  Require(!blocked.State().rtt_samples && blocked.State().timeout_events == 1,
          "accepted retry commits one timeout and Karn exclusion");
  AdaptiveRig malformed(Base(100), Controls(1, 2, 2));
  malformed.Send(1);
  malformed.Send(2);
  malformed.Tick(0);
  const auto original = malformed.State();
  malformed.state->Inject(2, 0);
  malformed.state->Inject(2, 99);
  malformed.state->Inject(2, 2);
  malformed.state->incoming.push_back({{"127.0.0.1", 5002}, Wire(2, {}, 1)});
  auto bad = Wire(2, {}, 1);
  bad.push_back(std::byte{});
  malformed.state->incoming.push_back({Peer, std::move(bad)});
  malformed.Tick(1);
  Require(malformed.State() == original,
          "zero/future/unsent/wrong-peer/trailing ACKs cannot mint control state");
  auto rate = Base(100);
  rate.data_bytes_per_second = 1024;
  rate.burst_data_bytes = 1024;
  AdaptiveRig paced(rate, Controls(2, 4, 4));
  paced.Send(1, 996);
  paced.Send(2, 996);
  paced.Tick(0);
  paced.Tick(100);
  Require(!paced.State().timeout_events && paced.State().in_flight_packets == 1 &&
              paced.State().rto_milliseconds == 100,
          "token waiting cannot backoff an expired timer until retry socket admission");
  paced.Ack(1, 500);
  paced.Tick(999);
  paced.Tick(1000);
  paced.Tick(2000);
  paced.Ack(2, 2001);
  Events(*paced.state, {0, 1000, 2000}, {1, 2, 2});
  s = paced.State();
  Require(s.rtt_samples == 1 && s.timeout_events == 1 && s.rto_milliseconds == 1000 &&
              s.window_packets == 1,
          "byte pacing and reliable control share admission without early timer starts");
  AdaptiveRig zero(Base(10), Controls(1, 2, 2, 1, 60000));
  for (unsigned n = 1; n <= 8; ++n) {
    zero.Send(n);
    zero.Tick(0);
    zero.Ack(n, 0);
  }
  s = zero.State();
  Require(s.rtt_samples == 8 && s.srtt_eighth_milliseconds == 8 && !s.rttvar_eighth_milliseconds &&
              s.rto_milliseconds == 2,
          "same-clock RTT has a1ms sample/clock-granularity floor");
  AdaptiveRig terminal(Base(100), Controls(1, 2, 2, 1, 60000));
  terminal.Send(1);
  terminal.Tick(0);
  terminal.Ack(1, std::numeric_limits<std::uint64_t>::max());
  terminal.Send(2);
  terminal.Tick(std::numeric_limits<std::uint64_t>::max());
  terminal.Tick(1);
  terminal.Ack(2, std::numeric_limits<std::uint64_t>::max());
  s = terminal.State();
  Require(s.rtt_samples == 2 && s.srtt_eighth_milliseconds == 420001 &&
              s.rttvar_eighth_milliseconds == 299998 && s.rto_milliseconds == 60000 &&
              !s.timeout_events,
          "huge/backward/terminal clocks clamp before fixed-point multiplication");
  terminal.transport->Close();
  Require(!terminal.State().in_flight_packets && !terminal.State().queued_packets &&
              terminal.State().rtt_samples == 2,
          "close releases flight/queue but preserves owning diagnostic values");
  std::cout << "NETWORK_DATAGRAM_CONGESTION_LIMITS bounds=1 ownership=1 window64=1 drain=1 "
               "blocked=1 unsent_ack=1 malformed=1 pacing=1 granularity=1 uint64_max=1 close=1\n";
}
void Trace(std::string_view mode) {
  const auto controls = mode == "karn"      ? Controls(4, 8, 8)
                        : mode == "backoff" ? Controls(1, 2, 2, 1, 80)
                        : mode == "maximum" ? Controls(1, 2, 2, 1, 60000)
                                            : Controls();
  AdaptiveRig rig(Base(mode == "backoff" ? 10 : 100), controls);
  struct Snapshot final {
    std::uint64_t time;
    DatagramCongestionState state;
  };
  std::vector<Snapshot> snapshots;
  auto tick = [&](std::uint64_t time) {
    rig.Tick(time);
    snapshots.push_back({time, rig.State()});
  };
  auto ack = [&](std::uint64_t id, std::uint64_t time) {
    rig.state->Inject(2, id);
    tick(time);
  };
  if (mode == "rtt") {
    for (unsigned n = 1; n <= 3; ++n)
      rig.Send(n);
    tick(0);
    ack(1, 40);
    ack(2, 80);
    ack(3, 120);
    for (unsigned n = 4; n <= 7; ++n)
      rig.Send(n);
    tick(120);
    for (unsigned n = 4; n <= 7; ++n)
      rig.state->Inject(2, n);
    tick(130);
  } else if (mode == "karn") {
    for (unsigned n = 1; n <= 4; ++n)
      rig.Send(n);
    tick(0);
    ack(2, 40);
    tick(99);
    tick(100);
    ack(1, 110);
    rig.Send(5);
    tick(110);
    tick(349);
    tick(350);
    rig.state->Inject(2, 3);
    rig.state->Inject(2, 4);
    tick(360);
    ack(5, 370);
  } else if (mode == "backoff") {
    rig.Send(1);
    for (auto time :
         {0ULL, 9ULL, 10ULL, 10ULL, 29ULL, 30ULL, 69ULL, 70ULL, 149ULL, 150ULL, 229ULL, 230ULL})
      tick(time);
    ack(1, 231);
  } else if (mode == "maximum") {
    rig.Send(1);
    tick(0);
    ack(1, std::numeric_limits<std::uint64_t>::max());
    rig.Send(2);
    tick(std::numeric_limits<std::uint64_t>::max());
    ack(2, std::numeric_limits<std::uint64_t>::max());
  } else
    Require(false, "unknown adaptive trace mode");
  std::cout << "{\"states\":[";
  bool first = true;
  for (const auto &point : snapshots) {
    if (!first)
      std::cout << ',';
    first = false;
    const auto &s = point.state;
    std::cout << '[' << point.time << ',' << s.window_packets << ',' << s.threshold_packets << ','
              << s.in_flight_packets << ',' << s.queued_packets << ',' << s.rto_milliseconds << ','
              << s.srtt_eighth_milliseconds << ',' << s.rttvar_eighth_milliseconds << ','
              << s.rtt_samples << ',' << s.acknowledged_packets << ',' << s.retransmitted_packets
              << ',' << s.timeout_events << ',' << s.oldest_reliable_id << ','
              << s.timer_rto_milliseconds << ',' << s.peak_in_flight_packets << ','
              << s.peak_window_packets << ']';
  }
  std::cout << "],\"events\":[";
  first = true;
  for (const auto &event : rig.state->DataWrites()) {
    if (!first)
      std::cout << ',';
    first = false;
    std::cout << '[' << event.time << ',' << WireID(event.bytes) << ',' << event.bytes.size()
              << ']';
  }
  std::cout << "]}\n";
}
void AcceptControls(int argc, char **argv) {
  Require(argc == 8, "six adaptive controls required");
  const auto initial = std::stoull(argv[2]), maximum = std::stoull(argv[3]),
             threshold = std::stoull(argv[4]);
  if (initial > std::numeric_limits<std::uint32_t>::max() ||
      maximum > std::numeric_limits<std::uint32_t>::max() ||
      threshold > std::numeric_limits<std::uint32_t>::max()) {
    std::cout << "REFUSED\n";
    return;
  }
  const auto controls =
      Controls(static_cast<std::uint32_t>(initial), static_cast<std::uint32_t>(maximum),
               static_cast<std::uint32_t>(threshold), std::stoull(argv[5]), std::stoull(argv[6]));
  auto state = std::make_shared<FakeState>();
  const auto owner = CreateAdaptiveDatagramTransport(std::make_unique<FakeSocket>(state), Peer,
                                                     Base(std::stoull(argv[7])), controls);
  std::cout << (owner ? "VALID\n" : "REFUSED\n");
}
} // namespace
int main(int argc, char **argv) {
  try {
    const std::string_view mode = argc > 1 ? argv[1] : "model";
    if (mode == "model")
      Model();
    else if (mode == "limits")
      Limits();
    else if (mode == "--emit-trace") {
      Require(argc == 3, "trace name required");
      Trace(argv[2]);
    } else if (mode == "--accept-controls")
      AcceptControls(argc, argv);
    else
      Require(false, "unknown congestion mode");
    return 0;
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
