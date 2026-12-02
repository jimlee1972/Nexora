#include "Nexora/AI/NavMeshStreaming.h"
#include "Nexora/Network/RemoteDiagnostics.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <stdexcept>
#include <thread>

namespace {
using namespace nexora;
namespace diagnostics = network::diagnostics;
void Require(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}
std::uint64_t Now() {
  return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                        std::chrono::steady_clock::now().time_since_epoch())
                                        .count());
}
struct Directory final {
  std::filesystem::path root;
  Directory() {
    std::random_device random;
    for (unsigned attempt = 0; attempt < 16; ++attempt) {
      root = std::filesystem::temp_directory_path() /
             ("nexora-cloud-link-" + std::to_string(random()));
      std::error_code error;
      if (std::filesystem::create_directory(root, error))
        return;
    }
    throw std::runtime_error("temporary mesh directory unavailable");
  }
  ~Directory() {
    std::error_code error;
    std::filesystem::remove_all(root, error);
  }
  void Write(ai::NavMeshTileId id, std::uint64_t revision) const {
    const double x = static_cast<double>(id - 1);
    const ai::NavMeshTile tile{{id, revision},
                               {{x, 0, 0}, {x + 1, 0, 0}, {x + 1, 0, 1}, {x, 0, 1}},
                               {{{0, 1, 2}}, {{0, 2, 3}}}};
    const auto bytes = ai::EncodeNavMeshTile(tile);
    Require(!bytes.empty(), "actual cooked mesh encoding");
    std::ofstream output(root / (std::to_string(id) + "_" + std::to_string(revision) + ".nxnav"),
                         std::ios::binary);
    output.write(reinterpret_cast<const char *>(bytes.data()),
                 static_cast<std::streamsize>(bytes.size()));
    Require(static_cast<bool>(output), "cooked tile write");
  }
};
std::unique_ptr<network::IDatagramSocket> Bound() {
  auto provider = network::CreateNativeSocketProvider();
  Require(provider != nullptr, "native provider");
  auto socket = provider->CreateDatagramSocket();
  Require(socket && socket->Bind({"127.0.0.1", 0}), "native ephemeral bind");
  return socket;
}
struct Link final {
  std::unique_ptr<diagnostics::RemoteSession> producer, collector;
  Link() {
    auto a = Bound(), b = Bound();
    const auto left = *a->LocalEndpoint(), right = *b->LocalEndpoint();
    diagnostics::SessionOptions client;
    client.local_device_id = client.authentication.identity = "nav-producer";
    client.expected_device_id = "nav-collector";
    std::random_device entropy;
    for (auto &byte : client.authentication.key)
      byte = static_cast<std::byte>(entropy() & 255U);
    auto server = client;
    server.server = server.authentication.server = true;
    server.local_device_id = "nav-collector";
    server.expected_device_id = "nav-producer";
    producer = diagnostics::CreateRemoteSession(std::move(a), right, client);
    collector = diagnostics::CreateRemoteSession(std::move(b), left, server);
    Require(producer && collector, "actual authenticated diagnostics channel");
    Until([&] {
      return producer->State() == diagnostics::SessionState::Ready &&
             collector->State() == diagnostics::SessionState::Ready;
    });
  }
  template <class Predicate> void Until(Predicate done) {
    const auto deadline = Now() + 8000000000ULL;
    while (!done()) {
      Require(Now() < deadline, "cross-feature transport deadline");
      producer->Tick(Now() / 1000000);
      collector->Tick(Now() / 1000000);
      Require(producer->State() != diagnostics::SessionState::Closed &&
                  collector->State() != diagnostics::SessionState::Closed,
              "unexpected channel close");
      std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }
  }
};
void Run() {
  Directory directory;
  directory.Write(1, 1);
  directory.Write(2, 1);
  directory.Write(2, 2);
  ai::NavMeshStreamer stream(ai::CreateDirectoryNavMeshSource(directory.root));
  Require(stream.Request({1, 1}) != 0 && stream.Request({2, 1}) != 0, "actual source requests");
  core::JobSystem jobs(2);
  jobs.Start();
  Require(stream.Dispatch(jobs, 1) == 2, "actual source jobs");
  jobs.Stop();
  Require(stream.Collect() == 2 && stream.Mesh().ResidentCount() == 2,
          "transactional tile publication");
  for (const auto result : stream.DrainResults())
    Require(result.status == ai::NavMeshLoadStatus::Loaded, "tile source status");
  const ai::Vec3 start{0.2, 0, 0.3}, goal{1.8, 0, 0.7};
  const auto from = stream.Mesh().Locate(start), to = stream.Mesh().Locate(goal);
  Require(from && to, "resident surface endpoints");
  ai::NavigationQueryScheduler scheduler(1);
  const auto stale_begin = Now();
  Require(scheduler.Submit(1, *from, *to, 0, 1, stream.Mesh().World().Generation()) != 0,
          "stale candidate submitted");
  jobs.Start();
  Require(scheduler.Dispatch(jobs, stream.Mesh().World(), 1) == 1, "owned mesh query snapshot");
  Require(stream.Unload(2), "owner unload during query lifetime");
  jobs.Stop();
  Require(scheduler.Collect(stream.Mesh().World().Generation()) == 1, "stale query collected");
  const auto stale = scheduler.DrainResults();
  Require(stale.size() == 1 && stale[0].status == ai::NavigationResultStatus::Stale &&
              !stale[0].path,
          "old geometry never published");
  const auto stale_end = Now();
  Require(stream.Request({2, 2}) != 0, "next revision queued");
  jobs.Start();
  Require(stream.Dispatch(jobs, 2) == 1, "next revision actual file read");
  jobs.Stop();
  Require(stream.Collect() == 1 && stream.Mesh().Resident(2)->revision == 2,
          "new mesh revision committed");
  const auto loaded = stream.DrainResults();
  Require(loaded.size() == 1 && loaded[0].status == ai::NavMeshLoadStatus::Loaded,
          "new revision result");
  const auto current_begin = Now();
  Require(scheduler.Submit(1, *from, *to, 0, 2, stream.Mesh().World().Generation()) != 0,
          "fresh geometry request");
  jobs.Start();
  Require(scheduler.Dispatch(jobs, stream.Mesh().World(), 2) == 1, "fresh query dispatch");
  jobs.Stop();
  Require(scheduler.Collect(stream.Mesh().World().Generation()) == 1, "fresh query collected");
  const auto current = scheduler.DrainResults();
  Require(current.size() == 1 && current[0].status == ai::NavigationResultStatus::Completed &&
              current[0].path,
          "new query result");
  const auto surface = stream.Mesh().Resolve(*current[0].path, start, goal);
  Require(surface && surface->generation == stream.Mesh().World().Generation(),
          "current surface corridor");
  const auto current_end = Now();
  Link link;
  const core::diagnostics::TraceId trace{1, 1};
  const core::diagnostics::TraceEvent old_event{trace,
                                                1,
                                                0,
                                                core::diagnostics::TraceCategory::Cpu,
                                                stale_begin,
                                                stale_end,
                                                0,
                                                "ai.navigation",
                                                "navmesh-stale-query"};
  const std::uint64_t bytes = surface->waypoints.size() * sizeof(ai::Vec3);
  const core::diagnostics::TraceEvent new_event{trace,
                                                2,
                                                1,
                                                core::diagnostics::TraceCategory::Cpu,
                                                current_begin,
                                                current_end,
                                                bytes,
                                                "ai.navigation",
                                                "navmesh-current-corridor"};
  const auto host = diagnostics::SampleLinuxProcess();
  Require(host && host->memory_available && host->cpu_available && host->resident_bytes > 0,
          "actual Linux observation");
  const core::diagnostics::MetricSample metric{
      trace, host->timestamp_ns, host->resident_bytes, 0, 0, 0, "nav-producer", "ai.navigation"};
  Require(link.producer->Publish(old_event) && link.producer->Publish(new_event) &&
              link.producer->Publish(metric) && link.producer->Publish(*host),
          "real query records queued over DTLS");
  link.Until([&] {
    const auto result = link.collector->Collector().Correlate(trace);
    return result.events.size() == 2 && result.metrics.size() == 1 &&
           link.collector->LatestHost().has_value();
  });
  const auto result = link.collector->Collector().Correlate(trace);
  const auto &cost = result.plugin_costs.at("ai.navigation");
  Require(result.events[0].resource == old_event.resource &&
              result.events[1].resource == new_event.resource &&
              cost.span_time_ns == stale_end - stale_begin + current_end - current_begin &&
              cost.bytes == bytes && cost.resident_memory_bytes == host->resident_bytes &&
              link.collector->LatestHost()->process_cpu_ns == host->process_cpu_ns &&
              link.collector->DroppedRecords() == 0,
          "remote attribution matches actual source data");
  diagnostics::DeviceDirectory devices;
  const auto clock = Now() / 1000000;
  Require(devices.Observe(*link.collector, clock) &&
              devices.Find("nav-producer", clock).has_value(),
          "authenticated source discovery");
  link.producer->Close();
  link.collector->Close();
}
} // namespace
int main() {
  if (!nexora::network::DtlsBackendAvailable())
    return 77;
  try {
    Run();
    return 0;
  } catch (const std::exception &error) {
    std::cerr << "NavMesh diagnostics integration failure: " << error.what() << '\n';
    return 1;
  }
}
