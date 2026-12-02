#include "Nexora/AI/AI.h"
#include "Nexora/Core/RemoteDiagnostics.h"
#include "Nexora/Foundation/BuildInfo.h"
#include "Nexora/Network/DatagramTransport.h"
#include "Nexora/Network/EntityMapping.h"

#include <array>
#include <charconv>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <time.h>
#include <unistd.h>
using namespace nexora;
namespace {
void Require(bool ok, const char *message) {
  if (!ok)
    throw std::runtime_error(message);
}
std::uint64_t Now() {
  return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                        std::chrono::steady_clock::now().time_since_epoch())
                                        .count());
}
std::uint64_t Number(const std::string &text) {
  std::uint64_t result{};
  const auto read = std::from_chars(text.data(), text.data() + text.size(), result);
  Require(read.ec == std::errc{} && read.ptr == text.data() + text.size(), "invalid numeric input");
  return result;
}
std::uint64_t StartTicks() {
  std::ifstream input("/proc/self/stat");
  std::string line;
  std::getline(input, line);
  const auto end = line.rfind(')');
  Require(end != std::string::npos, "process start unavailable");
  std::istringstream fields(line.substr(end + 1));
  std::string word;
  for (unsigned i = 0; i < 20; ++i)
    Require(static_cast<bool>(fields >> word), "process stat truncated");
  return Number(word);
}
std::size_t Count(const char *directory) {
  std::size_t count = 0;
  for (const auto &entry : std::filesystem::directory_iterator(directory)) {
    (void)entry;
    ++count;
  }
  return count;
}
struct Host final {
  std::uint64_t rss{}, cpu{};
  std::size_t fds{}, threads{};
};
Host Sample() {
  Host result;
  std::uint64_t pages{}, resident{};
  std::ifstream memory("/proc/self/statm");
  const auto size = sysconf(_SC_PAGESIZE);
  Require(size > 0 && static_cast<bool>(memory >> pages >> resident) && resident > 0 &&
              resident <= UINT64_MAX / static_cast<std::uint64_t>(size),
          "actual RSS unavailable");
  result.rss = resident * static_cast<std::uint64_t>(size);
  timespec cpu{};
  Require(clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &cpu) == 0 && cpu.tv_sec >= 0 && cpu.tv_nsec >= 0,
          "actual CPU unavailable");
  result.cpu = static_cast<std::uint64_t>(cpu.tv_sec) * 1000000000ULL +
               static_cast<std::uint64_t>(cpu.tv_nsec);
  result.fds = Count("/proc/self/fd");
  result.threads = Count("/proc/self/task");
  return result;
}
std::unique_ptr<network::IDatagramSocket> Bound() {
  const auto provider = network::CreateNativeSocketProvider();
  Require(provider != nullptr, "native provider unavailable");
  auto socket = provider->CreateDatagramSocket();
  Require(socket && socket->Bind({"127.0.0.1", 0}), "ephemeral socket unavailable");
  return socket;
}
struct Peers final {
  std::unique_ptr<network::INetTransport> left, right;
  std::unique_ptr<network::Connection> client, server;
  Peers() {
    auto a = Bound(), b = Bound();
    const auto a_endpoint = *a->LocalEndpoint(), b_endpoint = *b->LocalEndpoint();
    network::DtlsPskOptions key;
    key.identity = "headless-soak";
    std::random_device entropy;
    for (auto &byte : key.key)
      byte = static_cast<std::byte>(entropy() & 255U);
    auto secure_a = network::CreateDtlsDatagramSocket(std::move(a), b_endpoint, key);
    key.server = true;
    auto secure_b = network::CreateDtlsDatagramSocket(std::move(b), a_endpoint, key);
    Require(secure_a && secure_b, "actual DTLS initialization rejected");
    left = network::CreateDatagramTransport(std::move(secure_a), b_endpoint);
    right = network::CreateDatagramTransport(std::move(secure_b), a_endpoint);
    Require(left && right, "bounded native transport rejected");
    client = std::make_unique<network::Connection>(
        *left, network::ProtocolIdentity{1, "headless-soak-v1"}, false);
    server = std::make_unique<network::Connection>(
        *right, network::ProtocolIdentity{1, "headless-soak-v1"}, true);
    Require(client->Connect(), "native connection rejected");
    const auto deadline = Now() + 10000000000ULL;
    while (client->State() != network::ConnectionState::Connected ||
           server->State() != network::ConnectionState::Connected) {
      Require(Now() < deadline, "DTLS admission deadline");
      Tick();
      std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }
  }
  ~Peers() {
    left->Close();
    right->Close();
  }
  void Tick() {
    const auto ms = Now() / 1000000;
    client->Tick(ms);
    server->Tick(ms);
  }
};
void Region(ai::HierarchicalNavigationWorld &world, ai::NavRegionId region) {
  Require(world.AddRegion({region, {region == 1 ? 2U : 1U}}), "resident region add");
  const ai::NavNodeId first = region == 1 ? 1 : 65, last = region == 1 ? 64 : 128;
  for (auto id = first; id <= last; ++id) {
    std::vector<ai::NavNodeId> neighbours;
    if (id > 1)
      neighbours.push_back(id - 1);
    if (id < 128)
      neighbours.push_back(id + 1);
    Require(world.AddNode({id, region, {static_cast<double>(id), 0, 0}, std::move(neighbours)}),
            "resident node add");
  }
}
struct Harness final {
  core::JobSystem jobs{4};
  ai::HierarchicalNavigationWorld world;
  ai::NavigationQueryScheduler queries{8};
  network::ServerEntityMap authoritative;
  network::ClientEntityMap replica;
  std::unique_ptr<Peers> peers;
  core::diagnostics::TraceAggregator traces;
  std::uint64_t cycles{}, echoes{}, completed{}, cancelled{}, stale{}, reconnects{};
  Harness() {
    Region(world, 1);
    Region(world, 2);
    jobs.Start();
    peers = std::make_unique<Peers>();
  }
  void Cycle() {
    if (cycles && cycles % 32 == 0) {
      peers.reset();
      peers = std::make_unique<Peers>();
      ++reconnects;
    }
    const auto cycle = cycles + 1, begin = Now();
    std::array<ai::NavigationRequestId, 8> requests{};
    for (std::size_t i = 0; i < requests.size(); ++i)
      requests[i] = queries.Submit(i + 1, 1, 128, 0, cycle, world.Generation());
    Require(queries.Cancel(requests[7]) && queries.Dispatch(jobs, world, cycle) == 7 &&
                queries.Cancel(requests[6]),
            "query cancellation/admission changed");
    const bool changed = cycle % 16 == 0;
    if (changed) {
      Require(world.RemoveRegion(2), "region unload");
      Region(world, 2);
    }
    const auto deadline = Now() + 5000000000ULL;
    while (queries.PendingCount()) {
      (void)queries.Collect(world.Generation());
      peers->Tick();
      Require(Now() < deadline, "navigation completion deadline");
      std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }
    // PendingCount excludes cancelled jobs; retain/collect until all eight terminal results arrive.
    std::vector<ai::NavigationResult> results;
    while (results.size() < 8) {
      (void)queries.Collect(world.Generation());
      auto batch = queries.DrainResults();
      for (auto &result : batch)
        results.push_back(std::move(result));
      peers->Tick();
      Require(Now() < deadline, "cancelled job retirement deadline");
      if (results.size() < 8)
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }
    unsigned good = 0, suppressed = 0, invalidated = 0;
    for (const auto &result : results) {
      if (result.status == ai::NavigationResultStatus::Cancelled) {
        Require(!result.path, "cancelled path published");
        ++suppressed;
      } else if (changed) {
        Require(result.status == ai::NavigationResultStatus::Stale && !result.path,
                "stale snapshot published");
        ++invalidated;
      } else {
        Require(result.status == ai::NavigationResultStatus::Completed && result.path &&
                    result.path->nodes.size() == 128 &&
                    result.path->generation == world.Generation(),
                "owned path invalid");
        ++good;
      }
    }
    Require(results.size() == 8 && suppressed == 2 && (changed ? invalidated == 6 : good == 6),
            "query result counts changed");
    completed += good;
    cancelled += suppressed;
    stale += invalidated;
    const auto navigation_end = Now();
    std::array<network::NetworkEntityID, 32> ids{};
    for (std::size_t i = 0; i < ids.size(); ++i) {
      const auto id = authoritative.Spawn(cycle * 32 + i + 1);
      Require(id && replica.Spawn(*id, cycle * 32 + i + 1), "mapping allocation");
      ids[i] = *id;
    }
    std::vector<std::byte> payload;
    for (const auto value : {cycle, std::uint64_t{ids[0].index}, std::uint64_t{ids[0].generation}})
      for (unsigned byte = 0; byte < 8; ++byte)
        payload.push_back(static_cast<std::byte>((value >> (8U * byte)) & 255U));
    Require(peers->client->Send(1, network::ChannelSemantics::ReliableOrdered, payload),
            "native reliable send");
    bool echoed = false;
    const auto network_deadline = Now() + 5000000000ULL;
    while (!echoed) {
      peers->Tick();
      network::Packet packet;
      while (peers->server->Poll(packet)) {
        Require(packet.channel == 1 && packet.payload == payload && authoritative.Contains(ids[0]),
                "foreign/stale native payload");
        Require(peers->server->Send(1, network::ChannelSemantics::ReliableOrdered, packet.payload),
                "native echo backpressure");
      }
      while (peers->client->Poll(packet)) {
        Require(!echoed && packet.payload == payload && replica.Resolve(ids[0]).has_value(),
                "native echo/order mismatch");
        echoed = true;
      }
      Require(Now() < network_deadline, "native echo deadline");
      if (!echoed)
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }
    ++echoes;
    if (cycle % 32 == 0) {
      authoritative.ResetSession();
      replica.ResetSession();
    } else
      for (const auto id : ids)
        Require(authoritative.Despawn(id) && replica.Despawn(id), "mapping despawn");
    Require(authoritative.Size() == 0 && replica.Size() == 0, "mapping lifetime leak");
    for (const auto id : ids)
      Require(!authoritative.Contains(id), "old server generation resurrected");
    if (traces.TraceCount() == 16)
      traces = {};
    const core::diagnostics::TraceId trace{1, cycle};
    Require(traces.Ingest({trace, 1, 0, core::diagnostics::TraceCategory::Cpu, begin,
                           navigation_end, 0, "soak", "navigation"}) &&
                traces.Ingest({trace, 2, 1, core::diagnostics::TraceCategory::Network,
                               navigation_end, Now(), payload.size() * 2, "soak", "echo"}),
            "actual trace ingestion");
    ++cycles;
  }
};
void Record(Harness &h, const char *kind, std::uint64_t sequence, std::uint64_t start) {
  const auto sample = Sample();
  const auto now = Now();
  const core::diagnostics::MetricSample metric{{1, h.cycles},   now,   sample.rss, 0, 0, 0,
                                               "linux-process", "soak"};
  Require(h.traces.Ingest(metric), "actual metric ingest");
  const auto wire = core::diagnostics::EncodeMetricSample(metric);
  const auto decoded = core::diagnostics::DecodeMetricSample(wire);
  const auto correlation = h.traces.Correlate({1, h.cycles});
  Require(decoded && decoded->resident_memory_bytes == sample.rss &&
              correlation.events.size() == 2 &&
              correlation.plugin_costs.at("soak").resident_memory_bytes >= sample.rss,
          "actual metric wire/cost correlation");
  std::cout << "{\"type\":\"" << kind << "\",\"seq\":" << sequence << ",\"monotonic_ns\":" << now
            << ",\"elapsed_ns\":" << now - start << ",\"cycles\":" << h.cycles
            << ",\"echoes\":" << h.echoes << ",\"nav_completed\":" << h.completed
            << ",\"nav_cancelled\":" << h.cancelled << ",\"nav_stale\":" << h.stale
            << ",\"reconnects\":" << h.reconnects << ",\"rss_bytes\":" << sample.rss
            << ",\"cpu_ns\":" << sample.cpu << ",\"fds\":" << sample.fds
            << ",\"threads\":" << sample.threads
            << ",\"live_mappings\":" << h.authoritative.Size() + h.replica.Size()
            << ",\"traces_retained\":" << h.traces.TraceCount() << "}" << std::endl;
}
} // namespace
int main(int argc, char **argv) {
  try {
    Require(argc == 3, "expected duration seconds and sample interval milliseconds");
    const auto seconds = Number(argv[1]), interval = Number(argv[2]);
    Require(seconds >= 3 && seconds <= 90000 && interval >= 100 && interval <= 5000,
            "unsupported soak profile");
    if (!network::DtlsBackendAvailable())
      return 77;
    std::ifstream boot_file("/proc/sys/kernel/random/boot_id");
    std::string boot;
    boot_file >> boot;
    Require(boot.size() == 36, "boot identity unavailable");
    const auto start = Now();
    std::cout << "{\"type\":\"start\",\"schema\":1,\"pid\":" << getpid()
              << ",\"start_ticks\":" << StartTicks() << ",\"boot_id\":\"" << boot
              << "\",\"build_id\":\"" << foundation::GetBuildId() << "\",\"monotonic_ns\":" << start
              << "}" << std::endl;
    Harness harness;
    std::uint64_t sequence = 0, last = start;
    do {
      const auto cycle_start = Now();
      harness.Cycle();
      if (Now() - last >= interval * 1000000) {
        Record(harness, "sample", ++sequence, start);
        last = Now();
      }
      std::this_thread::sleep_until(
          std::chrono::steady_clock::time_point{std::chrono::nanoseconds{cycle_start + 50000000}});
    } while (Now() - start < (seconds + 2) * 1000000000);
    harness.jobs.Stop();
    harness.peers.reset();
    Record(harness, "end", ++sequence, start);
    return 0;
  } catch (const std::exception &error) {
    std::cerr << "headless soak failure: " << error.what() << '\n';
    return 1;
  }
}
