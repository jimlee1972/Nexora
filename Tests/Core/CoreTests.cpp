#include "Nexora/Core/Engine.h"
#include "Nexora/Core/Handle.h"
#include "Nexora/Core/Platform.h"
#include "Nexora/Core/Services.h"
#include "Nexora/Core/TaskGraph.h"
#include "Nexora/Core/Timer.h"

#include <array>
#include <atomic>
#include <barrier>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <latch>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

#if defined(__linux__)
#include <pthread.h>
#endif

namespace {
void Require(bool condition, const char *message) {
  if (!condition)
    throw std::runtime_error(message);
}
struct TestHandleTag;
struct TestEvent final {
  int value;
};
void TestWorkerScheduling() {
  using namespace nexora::core;
  JobSystem serial{1};
  serial.Start();
  std::atomic_int steps{};
  std::latch published{1};
  JobHandle parent;
  parent = serial.Submit(
      {[&](const CancellationToken &) {
         published.wait();
         bool rejected = false;
         try {
           serial.Wait(parent);
         } catch (const std::logic_error &) {
           rejected = true;
         }
         Require(rejected, "self wait must fail");
         const std::array parentDependency{parent};
         const auto dependent = serial.Submit(
             {[](const auto &) {}, JobPriority::High, {}, "after parent"}, parentDependency);
         rejected = false;
         try {
           serial.Wait(dependent);
         } catch (const std::logic_error &) {
           rejected = true;
         }
         Require(rejected, "declared dependency cycle must fail");
         rejected = false;
         try {
           serial.Stop();
         } catch (const std::logic_error &) {
           rejected = true;
         }
         Require(rejected, "worker Stop must not partially close admission");
         const auto child =
             serial.Submit({[&](const auto &) { ++steps; }, JobPriority::Low, {}, "child"});
         const std::array deps{child};
         const auto target = serial.Submit({[&](const auto &) {
                                              Require(steps == 1, "prerequisite ordering");
                                              ++steps;
                                            },
                                            JobPriority::Normal,
                                            {},
                                            "target"},
                                           deps);
         (void)serial.Submit(
             {[&](const auto &) { steps += 10; }, JobPriority::High, {}, "unrelated"});
         serial.Wait(target);
         Require(steps == 2, "helper ran unrelated work");
         CancellationSource source;
         source.Cancel();
         const auto cancelled = serial.Submit(
             {[&](const auto &) { ++steps; }, JobPriority::High, source.Token(), "cancel"});
         serial.Wait(cancelled);
         Require(cancelled.Status() == JobStatus::Cancelled, "assisted cancellation");
         const auto failure = serial.Submit({[](const auto &) { throw std::range_error("child"); },
                                             JobPriority::Normal,
                                             {},
                                             "failure"});
         bool propagated = false;
         try {
           serial.Wait(failure);
         } catch (const std::range_error &) {
           propagated = true;
         }
         Require(propagated && failure.Status() == JobStatus::Failed,
                 "assisted failure propagation");
       },
       JobPriority::Normal,
       {},
       "parent"});
  published.count_down();
  serial.Wait(parent);
  serial.Stop();
  Require(steps == 12, "drain after worker help");

  JobSystem pair{2};
  pair.Start();
  // A child submitted by a worker is local. Only the other worker can run it here.
  std::promise<std::thread::id> stolen;
  auto witness = stolen.get_future();
  auto producer = pair.Submit(
      {[&](const auto &) {
         (void)pair.Submit({[&](const auto &) { stolen.set_value(std::this_thread::get_id()); },
                            JobPriority::Normal,
                            {},
                            "stolen"});
         Require(witness.wait_for(std::chrono::seconds(5)) == std::future_status::ready &&
                     witness.get() != std::this_thread::get_id(),
                 "idle worker did not steal");
       },
       JobPriority::Normal,
       {},
       "producer"});
  pair.Wait(producer);

  std::barrier rendezvous{2};
  std::array<JobHandle, 2> parents;
  steps = 0;
  for (auto &job : parents)
    job = pair.Submit({[&](const auto &) {
                         rendezvous.arrive_and_wait();
                         const auto child = pair.Submit(
                             {[&](const auto &) { ++steps; }, JobPriority::Normal, {}, "nested"});
                         rendezvous.arrive_and_wait();
                         pair.Wait(child);
                       },
                       JobPriority::Normal,
                       {},
                       "saturated"});
  for (const auto &job : parents)
    pair.Wait(job);
  Require(steps == 2, "all workers waiting on children");

  std::latch linked{1};
  std::atomic_int cycles{};
  for (std::size_t i = 0; i < parents.size(); ++i)
    parents[i] = pair.Submit({[&, i](const auto &) {
                                linked.wait();
                                rendezvous.arrive_and_wait();
                                try {
                                  pair.Wait(parents[1 - i]);
                                } catch (const std::logic_error &) {
                                  ++cycles;
                                }
                              },
                              JobPriority::Normal,
                              {},
                              "mutual wait"});
  linked.count_down();
  for (const auto &job : parents)
    pair.Wait(job);
  Require(cycles == 1, "exactly one closing wait edge must be rejected");
  pair.Stop();

  // A blocked worker in one pool can advance a foreign target by running its local input.
  JobSystem foreign{1};
  serial.Start();
  foreign.Start();
  const auto bridge = serial.Submit(
      {[&](const auto &) {
         const auto input =
             serial.Submit({[&](const auto &) {
                              Require(serial.IsWorkerThread(), "foreign pool ran a local input");
                              ++steps;
                            },
                            JobPriority::Normal,
                            {},
                            "local input"});
         const std::array inputs{input};
         const auto output = foreign.Submit({[&](const auto &) {
                                               Require(foreign.IsWorkerThread() && steps == 3,
                                                       "foreign target ran out of order");
                                             },
                                             JobPriority::Normal,
                                             {},
                                             "foreign output"},
                                            inputs);
         foreign.Wait(output);
       },
       JobPriority::Normal,
       {},
       "bridge"});
  serial.Wait(bridge);
  foreign.Stop();
  serial.Stop();
}

} // namespace

int RunTests() {
  using namespace nexora::core;

  TestWorkerScheduling();
  HandlePool<TestHandleTag> pool;
  const auto old_handle = pool.Create();
  Require(pool.Destroy(old_handle), "live handle must be destroyed");
  Require(!pool.Contains(old_handle), "stale handle must be rejected");
  const auto new_handle = pool.Create();
  Require(new_handle.index == old_handle.index && new_handle.generation != old_handle.generation,
          "reused handle must advance generation");

  static_assert(noexcept(pool.Destroy(new_handle)));
  const auto second_handle = pool.Create();
  const auto third_handle = pool.Create();
  Require(pool.Destroy(second_handle) && pool.Destroy(new_handle) && !pool.Destroy(second_handle) &&
              !pool.Contains({second_handle.index, second_handle.generation + 1}),
          "invalid free-list membership");
  auto copied = pool;
  auto moved = std::move(copied);
  const auto reused = moved.Create();
  Require(reused.index == new_handle.index && moved.Create().index == second_handle.index &&
              moved.Contains(third_handle) && !pool.Contains(reused),
          "free-list copy or reuse order");
  const auto fresh = copied.Create();
  Require(copied.Contains(fresh) && copied.Create().index != fresh.index,
          "moved-from pool reused a live index");

  TrackingAllocator allocator;
  constexpr MemoryTag kTag = 7;
  auto *memory = allocator.Allocate(64, alignof(std::max_align_t), kTag);
  Require(allocator.BytesForTag(kTag) == 64, "tag accounting must record allocations");
  auto snapshot = allocator.Snapshot();
  Require(snapshot.outstanding.size() == 1 &&
              snapshot.outstanding.front().file == "CoreTests.cpp" &&
              snapshot.outstanding.front().tag == kTag &&
              allocator.Snapshot(snapshot.checkpoint).outstanding.empty(),
          "live allocation checkpoint");
  allocator.Deallocate(memory);
  Require(allocator.Snapshot().outstanding.empty(), "released allocation retained");
  {
    std::pmr::vector<int> scratch(ThreadScratch());
    scratch.resize(64);
    Require(!TrimThreadScratch() && ThreadScratchStatistics().live_bytes >= 64 * sizeof(int),
            "live scratch pool trim");
    bool separate{};
    std::thread worker([&] { separate = ThreadScratchStatistics().live_bytes == 0; });
    worker.join();
    Require(separate, "shared worker pool");
  }
  Require(TrimThreadScratch() && !ThreadScratchStatistics().live_bytes, "thread pool release");
  FrameArena aligned{1024};
  (void)aligned.Allocate(1, 1);
  Require(reinterpret_cast<std::uintptr_t>(aligned.Allocate(32, 256)) % 256 == 0,
          "overaligned arena allocation");
  Require(allocator.Statistics().live_bytes == 0, "allocation must be released");

  FrameArena arena{128};
  (void)arena.Allocate(16, 8);
  const auto generation = arena.Generation();
  arena.Reset();
  Require(arena.Used() == 0 && arena.Generation() != generation,
          "frame reset must invalidate generation");

  JobSystem jobs{2};
  JobSystem unrelated{1};
  Require(!jobs.IsWorkerThread(), "coordinator identified as a stopped pool worker");
  jobs.Start();
  Require(!jobs.IsWorkerThread(), "coordinator identified as a started pool worker");
  std::atomic_int sequence{0};
  const auto first = jobs.Submit({[&](const CancellationToken &) {
                                    Require(jobs.IsWorkerThread() && !unrelated.IsWorkerThread(),
                                            "worker identity is not pool-local");
                                    sequence.store(1);
                                  },
                                  JobPriority::Normal,
                                  {},
                                  "first"});
  const std::array dependencies{first};
  const auto second = jobs.Submit({[&sequence](const CancellationToken &) {
                                     if (sequence.load() == 1)
                                       sequence.store(2);
                                   },
                                   JobPriority::High,
                                   {},
                                   "second"},
                                  dependencies);
  jobs.Wait(second);
  jobs.Wait(first);
  Require(sequence.load() == 2, "job dependency must complete first");
  CancellationSource cancellation;
  cancellation.Cancel();
  const auto cancelled = jobs.Submit(
      {[](const CancellationToken &) {}, JobPriority::Normal, cancellation.Token(), "cancelled"});
  jobs.Wait(cancelled);
  Require(cancelled.Status() == JobStatus::Cancelled, "cancelled job must not execute");

  // Regression for the lifecycle leak first exposed by renderer.contracts under ASan. Exercise
  // both a drain and a restart, then prove that worker-owned callback captures are released before
  // the scheduler itself is destroyed.
  auto worker_capture = std::make_shared<int>(42);
  const std::weak_ptr<int> released_capture = worker_capture;
  const auto draining = jobs.Submit(
      {[capture = std::move(worker_capture)](const CancellationToken &) { (void)*capture; },
       JobPriority::Normal,
       {},
       "lifecycle drain"});
  jobs.Stop();
  Require(draining.Status() == JobStatus::Completed,
          "Stop must drain accepted jobs before joining workers");
  Require(released_capture.expired(),
          "Stop must release callback captures after draining terminal jobs");
  Require(!jobs.IsWorkerThread(), "Stop left worker identity on the coordinator");
  jobs.Start();
  const auto restarted =
      jobs.Submit({[&](const CancellationToken &) {
                     Require(jobs.IsWorkerThread(), "restart lost current worker identity");
                   },
                   JobPriority::Normal,
                   {},
                   "lifecycle restart"});
  jobs.Wait(restarted);

  Require(platform::HardwareConcurrency() >= 1, "hardware concurrency must never report zero");
  platform::SetCurrentThreadName("Nexora.CoreTests");
#if defined(__linux__)
  {
    char observed_name[16] = {};
    Require(pthread_getname_np(pthread_self(), observed_name, sizeof(observed_name)) == 0 &&
                std::string_view{observed_name} == "Nexora.CoreTest",
            "thread name must round-trip on Linux");
  }
#endif

  TaskGraph graph;
  std::atomic_int graph_value{0};
  (void)graph.Add(
      {"writer", {}, {1}, [&graph_value](const CancellationToken &) { graph_value.store(9); }});
  const auto reader_index =
      graph.Add({"reader", {1}, {}, [&graph_value](const CancellationToken &) {
                   if (graph_value.load() == 9)
                     graph_value.store(10);
                 }});
  graph.Compile();
  Require(graph.Dependencies(reader_index).size() == 1, "resource conflict must create an edge");
  const auto graph_jobs = graph.Execute(jobs);
  jobs.Wait(graph_jobs.back());
  Require(graph_value.load() == 10, "compiled task graph must preserve resource ordering");

  const auto *edges = graph.Dependencies(reader_index).data();
  graph.Compile();
  Require(edges == graph.Dependencies(reader_index).data(), "unchanged topology storage replaced");
  graph_value = 0;
  const auto repeated = graph.Execute(jobs);
  jobs.Wait(repeated.back());
  Require(graph_value == 10, "cached graph did not submit fresh work");
  const auto extra = graph.Add({"new writer", {}, {1}, [](const auto &) {}});
  bool stale = false;
  try {
    (void)graph.Execute(jobs);
  } catch (const std::logic_error &) {
    stale = true;
  }
  Require(stale, "stale graph was executable");
  graph.Compile();
  Require(graph.Dependencies(extra).size() == 2, "extended graph lost resource conflicts");

  const auto temporary = std::filesystem::temp_directory_path() / "nexora-core-tests";
  std::filesystem::create_directories(temporary);
  {
    std::ofstream file{temporary / "sample.bin", std::ios::binary};
    file << "nexora";
  }
  VirtualFileSystem vfs{jobs};
  Require(vfs.Mount("test", temporary), "mount must succeed");
  Require(vfs.Read("test://sample.bin").status == ReadResult::Status::Completed,
          "URI syntax must be supported");
  const auto read = vfs.Read("test/sample.bin");
  Require(read.status == ReadResult::Status::Completed && read.bytes.size() == 6,
          "read must succeed");
  Require(vfs.Read("test/../escape").status == ReadResult::Status::InvalidPath,
          "path traversal must be rejected");
  const auto [metadata_status, metadata] = vfs.Metadata("test://sample.bin");
  Require(metadata_status == ReadResult::Status::Completed && metadata.size == 6,
          "metadata must expose file size");
  const std::array replacement{std::byte{'a'}, std::byte{'p'}, std::byte{'i'}};
  Require(vfs.WriteAtomic("test://written.bin", replacement) == ReadResult::Status::Completed &&
              vfs.Read("test://written.bin").bytes.size() == replacement.size(),
          "atomic writes must become readable");
  const auto [enumerate_status, entries] = vfs.Enumerate("test://.");
  Require(enumerate_status == ReadResult::Status::Completed && entries.size() == 2,
          "directory enumeration must return sorted entries");
  CancellationSource read_cancel;
  read_cancel.Cancel();
  const auto async = vfs.ReadAsync("test/sample.bin", read_cancel.Token());
  for (int attempt = 0; attempt < 100 && async.Get().status == ReadResult::Status::Pending;
       ++attempt) {
    std::this_thread::sleep_for(std::chrono::milliseconds{1});
  }
  Require(async.Get().status == ReadResult::Status::Cancelled,
          "async cancellation must be observed");
  jobs.Stop();
  std::filesystem::remove_all(temporary);

  EventBus events;
  int event_value = 0;
  const auto subscription = events.Subscribe<TestEvent>(
      [&event_value](const TestEvent &event) { event_value = event.value; });
  events.Enqueue(TestEvent{42});
  events.DispatchDeferred();
  Require(event_value == 42, "deferred event must dispatch");
  Require(events.Unsubscribe(subscription), "subscription must be removable");
  events.Publish(TestEvent{7});
  Require(event_value == 42, "removed subscription must not run");

  FixedTickClock clock{0.01, 2, 0.1};
  const auto tick = clock.Advance(0.05);
  Require(tick.fixed_ticks == 2 && clock.State().fixed_tick == 2, "catch-up must be bounded");
  RandomStream random_a{17}, random_b{17};
  Require(random_a.NextU32() == random_b.NextU32(), "seeded random streams must replay");
  Configuration configuration;
  Require(configuration.Set("render.quality", "high") &&
              configuration.Get("render.quality") == "high",
          "configuration values must round-trip");

  TimerScheduler timers;
  int timer_runs = 0;
  const auto timer = timers.Schedule(0.01, [&timer_runs] { ++timer_runs; }, 0.01);
  timers.Advance(0.035);
  Require(timer_runs == 1, "repeating timer must coalesce missed intervals");
  Require(timers.Cancel(timer), "live timer must be cancellable");

  AsyncLogService log{8};
  log.Start();
  std::thread writer{[&log] { log.Write(LogLevel::Info, "test", "worker"); }};
  writer.join();
  log.Flush();
  Require(log.CrashRingSnapshot().size() == 1, "cross-thread log must reach crash ring");
  log.Stop();

  for (int iteration = 0; iteration < 3; ++iteration) {
    Engine engine;
    engine.Initialize({2, 16, 1024, "."});
    Require(engine.IsInitialized() && engine.Services().jobs->WorkerCount() == 2,
            "engine services must start");
    // temp:// is one of the master plan's canonical VFS roots (see Vfs.h);
    // confirm Initialize actually mounted a real, writable temp directory,
    // not just that startup didn't throw.
    auto *engine_vfs = engine.Services().vfs;
    const std::vector<std::byte> marker{std::byte{'o'}, std::byte{'k'}};
    Require(engine_vfs->WriteAtomic("temp://nexora-core-test-marker", marker) ==
                ReadResult::Status::Completed,
            "Initialize must mount a real, writable temp:// root");
    Require(engine_vfs->Read("temp://nexora-core-test-marker").bytes == marker,
            "temp:// must round-trip what was written to it");
    engine.BeginFrame();
    engine.Shutdown();
    Require(!engine.IsInitialized(), "engine must shut down cleanly");
  }
  std::filesystem::remove(std::filesystem::temp_directory_path() / "nexora-core-test-marker");
  return 0;
}

int main() {
  try {
    return RunTests();
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
