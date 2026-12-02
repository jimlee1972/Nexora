#include "Nexora/AI/AI.h"

#include <chrono>
#include <future>
#include <stdexcept>
#include <utility>
#include <vector>

using namespace nexora::ai;
using namespace std::chrono_literals;

namespace {
void Require(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}

HierarchicalNavigationWorld World() {
  HierarchicalNavigationWorld world;
  Require(world.AddRegion({1, {}}), "region");
  Require(world.AddNode({1, 1, {0, 0, 0}, {2}}), "start");
  Require(world.AddNode({2, 1, {1, 0, 0}, {1}}), "goal");
  return world;
}

// Blocks a single-worker pool without sleeps; release also occurs during stack unwinding.
struct WorkerGate {
  nexora::core::JobSystem &jobs;
  std::promise<void> entered;
  std::promise<void> release;
  std::shared_future<void> released{release.get_future().share()};
  nexora::core::JobHandle job;
  explicit WorkerGate(nexora::core::JobSystem &pool) : jobs(pool) {
    nexora::core::JobDescriptor descriptor;
    descriptor.function = [this](const auto &) {
      entered.set_value();
      if (released.wait_for(10s) != std::future_status::ready)
        throw std::runtime_error("worker gate timed out");
    };
    job = jobs.Submit(std::move(descriptor));
    Require(entered.get_future().wait_for(5s) == std::future_status::ready, "worker entered");
  }
  ~WorkerGate() {
    release.set_value();
    jobs.Wait(job);
  }
};

struct ThrowingCost final : INavigationCostProvider {
  double Cost(Vec3) const override { throw std::runtime_error("cost failure"); }
};

struct BlockingCost final : INavigationCostProvider {
  mutable std::promise<void> entered;
  std::shared_future<void> released;
  mutable bool first{true};
  explicit BlockingCost(std::shared_future<void> future) : released(std::move(future)) {}
  double Cost(Vec3) const override {
    if (first) {
      first = false;
      entered.set_value();
      if (released.wait_for(10s) != std::future_status::ready)
        throw std::runtime_error("cost gate timed out");
    }
    return 0;
  }
};

void BudgetAndQueuedCancellation() {
  auto world = World();
  NavigationQueryScheduler scheduler{2};
  nexora::core::JobSystem jobs{1};
  jobs.Start();
  const auto low = scheduler.Submit(1, 1, 2, 0, 1, world.Generation());
  const auto high = scheduler.Submit(2, 1, 2, 10, 1, world.Generation());
  const auto next = scheduler.Submit(3, 1, 2, 5, 1, world.Generation());
  {
    WorkerGate gate{jobs};
    Require(scheduler.Dispatch(jobs, world, 1) == 2, "dispatch budget");
    Require(scheduler.Collect(world.Generation()) == 0, "collect is nonblocking");
    bool rejected_sync = false;
    try {
      scheduler.Process(world, 1);
    } catch (const std::logic_error &) {
      rejected_sync = true;
    }
    Require(rejected_sync, "synchronous processing rejects active jobs");
    Require(scheduler.Dispatch(jobs, world, 2) == 0, "outstanding budget");
    Require(scheduler.Cancel(high), "cancel queued job");
    Require(!scheduler.Cancel(high), "cancel once");
    Require(scheduler.PendingCount() == 2, "pending includes active jobs");
  }
  jobs.Stop();
  Require(scheduler.Collect(world.Generation()) == 2, "collect finished batch");
  const auto results = scheduler.DrainResults();
  Require(results.size() == 2 && results[0].id == high && results[1].id == next,
          "priority selects jobs before lower-priority request");
  Require(results[0].status == NavigationResultStatus::Cancelled && !results[0].path,
          "queued cancellation has no path");
  Require(results[1].status == NavigationResultStatus::Completed, "successful result");
  jobs.Start();
  Require(scheduler.Dispatch(jobs, world, 2) == 1, "next tick remaining budget");
  jobs.Stop();
  Require(scheduler.Collect(world.Generation()) == 1, "remaining query completes");
  Require(scheduler.DrainResults().front().id == low, "deferred identity");
  Require(scheduler.Submit(4, 1, 2, 0, 2, world.Generation()) != 0, "submit same tick");
  jobs.Start();
  Require(scheduler.Dispatch(jobs, world, 2) == 1, "same tick final slot");
  jobs.Stop();
  scheduler.Collect(world.Generation());
  Require(scheduler.Submit(5, 1, 2, 0, 2, world.Generation()) != 0, "submit over budget");
  jobs.Start();
  Require(scheduler.Dispatch(jobs, world, 2) == 0, "same tick cannot reset budget");
  Require(scheduler.Dispatch(jobs, world, 3) == 1, "new tick resets budget");
  jobs.Stop();
  scheduler.Collect(world.Generation());
  Require(scheduler.Stats().max_processed_per_tick == 2, "stats respect budget");
  bool rejected_tick = false;
  try {
    scheduler.Dispatch(jobs, world, 2);
  } catch (const std::invalid_argument &) {
    rejected_tick = true;
  }
  Require(rejected_tick, "dispatch rejects time reversal");
  NavigationQueryScheduler paused{0};
  const auto paused_id = paused.Submit(1, 1, 2, 0, 1, world.Generation());
  Require(paused.Dispatch(jobs, world, 1) == 0 && paused.PendingCount() == 1,
          "zero budget starts no jobs, even on stopped pool");
  Require(paused.Cancel(paused_id), "cancel paused request");
  Require(paused.Dispatch(jobs, world, 1) == 0 && paused.PendingCount() == 0,
          "zero budget retires cancelled requests");
  Require(paused.DrainResults().front().status == NavigationResultStatus::Cancelled,
          "paused cancellation published");
}

void RunningCancellationAndSnapshot() {
  auto world = World();
  NavigationQueryScheduler scheduler{1};
  nexora::core::JobSystem jobs{1};
  jobs.Start();
  std::promise<void> release;
  auto cost = std::make_shared<BlockingCost>(release.get_future().share());
  const auto first = scheduler.Submit(7, 1, 2, 0, 1, world.Generation());
  Require(scheduler.Dispatch(jobs, world, 1, cost) == 1, "dispatch running job");
  const bool entered = cost->entered.get_future().wait_for(5s) == std::future_status::ready;
  const auto replacement = scheduler.Submit(7, 2, 1, 0, 2, world.Generation());
  world.RemoveRegion(1); // Must never mutate the worker's owned snapshot.
  release.set_value();
  jobs.Stop();
  Require(entered, "query executed on worker");
  Require(scheduler.Collect(world.Generation()) == 1, "running result collected");
  const auto result = scheduler.DrainResults().front();
  Require(result.id == first && result.status == NavigationResultStatus::Cancelled && !result.path,
          "coalescing suppresses running result before stale handling");
  jobs.Start();
  Require(scheduler.Dispatch(jobs, world, 2) == 0, "stale queued work needs no worker");
  jobs.Stop();
  const auto stale = scheduler.DrainResults().front();
  Require(stale.id == replacement && stale.status == NavigationResultStatus::Stale,
          "replacement stays tracked until stale publication");
  Require(scheduler.PendingCount() == 0, "all work retired");
}

void LargeBatch() {
  const auto world = World();
  NavigationQueryScheduler scheduler{32};
  nexora::core::JobSystem jobs{4};
  for (std::uint64_t agent = 1; agent <= 5000; ++agent)
    Require(scheduler.Submit(agent, 1, 2, 0, 0, world.Generation()) != 0, "stress submit");
  std::size_t completed = 0;
  for (std::uint64_t tick = 0; scheduler.PendingCount() != 0; ++tick) {
    jobs.Start();
    Require(scheduler.Dispatch(jobs, world, tick) <= 32, "stress dispatch budget");
    jobs.Stop();
    scheduler.Collect(world.Generation());
    for (const auto &result : scheduler.DrainResults()) {
      Require(result.status == NavigationResultStatus::Completed && result.path &&
                  result.path->nodes == std::vector<NavNodeId>{1, 2},
              "stress path");
      ++completed;
    }
  }
  Require(completed == 5000 && scheduler.Stats().completed == 5000, "no lost results");
}

void StaleFailureAndLifetime() {
  auto world = World();
  NavigationQueryScheduler first{1}, second{1};
  nexora::core::JobSystem jobs{2};
  Require(first.Submit(1, 1, 2, 0, 1, world.Generation()) != 0, "submit before pool start");
  bool rejected = false;
  try {
    first.Dispatch(jobs, world, 1);
  } catch (const std::logic_error &) {
    rejected = true;
  }
  Require(rejected && first.PendingCount() == 1, "submission failure preserves request");
  jobs.Start();
  Require(first.Dispatch(jobs, world, 1) == 1, "retry preserved request");
  Require(second.Submit(1, 1, 2, 0, 1, world.Generation()) != 0, "independent world request");
  Require(second.Dispatch(jobs, world, 1, std::make_shared<ThrowingCost>()) == 1, "failing query");
  world.RemoveRegion(1);
  jobs.Stop();
  first.Collect(world.Generation());
  second.Collect(World().Generation());
  Require(first.DrainResults().front().status == NavigationResultStatus::Stale,
          "completed old generation discarded");
  Require(second.DrainResults().front().status == NavigationResultStatus::Failed &&
              second.Stats().failed == 1,
          "worker failure isolated");
  nexora::core::JobSystem lifetime_jobs{1};
  lifetime_jobs.Start();
  {
    WorkerGate gate{lifetime_jobs};
    auto snapshot = World();
    NavigationQueryScheduler temporary{1};
    Require(temporary.Submit(9, 1, 2, 0, 1, snapshot.Generation()) != 0, "temporary submit");
    Require(temporary.Dispatch(lifetime_jobs, snapshot, 1) == 1, "temporary dispatch");
  } // Scheduler and source world can die before the worker runs.
  lifetime_jobs.Stop();
}
} // namespace

int main() {
  BudgetAndQueuedCancellation();
  RunningCancellationAndSnapshot();
  StaleFailureAndLifetime();
  LargeBatch();
}
