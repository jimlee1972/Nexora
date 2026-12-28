#include "Nexora/Core/JobSystem.h"
#include "Nexora/Core/Diagnostics.h"
#include "Nexora/Core/Platform.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <exception>
#include <list>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <unordered_set>
#include <utility>
#include <vector>

namespace nexora::core {
namespace {
bool Terminal(JobStatus status) noexcept {
  return status == JobStatus::Completed || status == JobStatus::Cancelled ||
         status == JobStatus::Failed;
}
// A wait can cross pools. Serialize adding dynamic edges with cycle detection, never with
// user code, queue operations, or a blocking wait.
std::mutex wait_graph;
} // namespace

struct JobHandle::State final {
  std::mutex mutex;
  std::condition_variable completed;
  std::atomic<JobStatus> status{JobStatus::Queued};
  std::exception_ptr failure;
  std::vector<JobHandle> dependencies;
  std::shared_ptr<State> waiting; // guarded by wait_graph
};

bool JobHandle::IsValid() const noexcept { return state_ != nullptr; }
JobStatus JobHandle::Status() const noexcept {
  return state_ ? state_->status.load(std::memory_order_acquire) : JobStatus::Failed;
}

struct JobSystem::Implementation final {
  using State = JobHandle::State;
  using Closure = std::unordered_set<std::shared_ptr<State>>;
  struct Work final {
    JobDescriptor descriptor;
    std::shared_ptr<State> state;
  };
  static constexpr std::size_t priorities = static_cast<std::size_t>(JobPriority::High) + 1;
  struct Lane final {
    std::mutex mutex;
    std::array<std::list<Work>, priorities> queues;
    std::array<std::atomic_bool, priorities> populated{};
  };
  struct WorkerContext final {
    Implementation *pool;
    std::size_t index;
    State *active{};
  };
  static inline thread_local WorkerContext *current{};

  explicit Implementation(std::size_t count)
      : requested_workers(count == 0 ? platform::HardwareConcurrency() : count) {}

  std::size_t requested_workers;
  std::unique_ptr<Lane[]> lanes;
  std::array<std::atomic_size_t, priorities> queued{};
  std::vector<std::thread> workers;
  std::atomic_size_t worker_count{};
  std::mutex mutex;
  std::condition_variable available;
  std::size_t next_lane{};
  std::atomic_size_t revision{};
  bool running{}, stopping{};

  bool Pending() const {
    return std::ranges::any_of(queued, [](const auto &n) { return n.load() != 0; });
  }

  // Only the worker removing a job may clear its dependencies, after dropping the lane lock.
  static bool Ready(const Work &work) {
    return std::ranges::all_of(work.state->dependencies,
                               [](const JobHandle &h) { return Terminal(h.Status()); });
  }

  bool Take(Work &out, const Closure *needed = nullptr) {
    const auto home = current->index;
    for (auto priority = priorities; priority-- > 0;) {
      if (!queued[priority].load())
        continue;
      for (std::size_t offset = 0; offset < requested_workers; ++offset) {
        auto &lane = lanes[(home + offset) % requested_workers];
        if (!lane.populated[priority].load())
          continue;
        std::lock_guard lock{lane.mutex};
        auto &queue = lane.queues[priority];
        const auto eligible = [needed](const Work &item) {
          return (!needed || needed->contains(item.state)) && Ready(item);
        };
        // Local children are pushed to the front. Thieves take from the opposite end.
        auto it = offset == 0 ? std::find_if(queue.begin(), queue.end(), eligible)
                              : std::find_if(queue.rbegin(), queue.rend(), eligible).base();
        if (offset != 0) {
          if (it == queue.begin())
            continue;
          --it;
        } else if (it == queue.end())
          continue;
        out = std::move(*it);
        queue.erase(it);
        if (queue.empty())
          lane.populated[priority].store(false);
        --queued[priority];
        return true;
      }
    }
    return false;
  }

  void Complete(State &state, JobStatus status, std::exception_ptr failure = {}) {
    {
      std::lock_guard lock{state.mutex};
      state.failure = std::move(failure);
      state.status.store(status, std::memory_order_release);
    }
    state.completed.notify_all();
    {
      std::lock_guard lock{mutex};
      ++revision;
    }
    if (Pending())
      available.notify_all();
  }

  void Run(Work work) {
    auto &state = *work.state;
    const bool cancelled = work.descriptor.cancellation.IsCancellationRequested();
    {
      std::vector<JobHandle> released;
      std::lock_guard lock{state.mutex};
      released.swap(state.dependencies);
      if (!cancelled)
        state.status.store(JobStatus::Running, std::memory_order_release);
    }
    if (cancelled) {
      Complete(state, JobStatus::Cancelled);
      return;
    }
    auto *previous = std::exchange(current->active, &state);
    DiagnosticScope diagnostic_scope("JobSystem.job");
    try {
      work.descriptor.function(work.descriptor.cancellation);
      Complete(state, work.descriptor.cancellation.IsCancellationRequested()
                          ? JobStatus::Cancelled
                          : JobStatus::Completed);
    } catch (const std::exception &error) {
      WriteDiagnostic(LogLevel::Error, "JobSystem.job", error.what());
      Complete(state, JobStatus::Failed, std::current_exception());
    } catch (...) {
      WriteDiagnostic(LogLevel::Error, "JobSystem.job", "non-standard job exception");
      Complete(state, JobStatus::Failed, std::current_exception());
    }
    current->active = previous;
  }

  void Worker(std::size_t index) {
    WorkerContext context{this, index};
    current = &context;
    platform::SetCurrentThreadName("Nexora.Worker" + std::to_string(index));
    while (true) {
      const auto observed = revision.load();
      Work work;
      if (Take(work)) {
        Run(std::move(work));
        continue;
      }
      // A foreign prerequisite can finish without signalling this pool.
      std::unique_lock lock{mutex};
      if (!Pending()) {
        available.wait(lock, [this] { return stopping || Pending(); });
        if (stopping && !Pending())
          break;
        continue;
      }
      available.wait_for(lock, std::chrono::milliseconds{1},
                         [this, observed] { return revision != observed || !Pending(); });
    }
    current = nullptr;
  }

  // Traverse only dependency and Wait edges. Running unrelated work here could re-enter
  // a lock held by the caller or invert the very dependency we are trying to resolve.
  static Closure Needed(const std::shared_ptr<State> &target, State &caller) {
    Closure needed;
    std::vector<std::shared_ptr<State>> stack{target};
    std::lock_guard graph_lock{wait_graph};
    while (!stack.empty()) {
      auto node = std::move(stack.back());
      stack.pop_back();
      if (node.get() == &caller)
        throw std::logic_error("cyclic job wait");
      if (Terminal(node->status.load()) || !needed.insert(node).second)
        continue;
      if (node->waiting)
        stack.push_back(node->waiting);
      std::lock_guard lock{node->mutex};
      for (const auto &dep : node->dependencies)
        stack.push_back(dep.state_);
    }
    caller.waiting = target;
    return needed;
  }

  static void Help(const std::shared_ptr<State> &target) {
    auto &caller = *current->active;
    struct ClearEdge final {
      State &state;
      ~ClearEdge() {
        std::lock_guard lock{wait_graph};
        state.waiting.reset();
      }
    } clear{caller};
    while (!Terminal(target->status.load())) {
      const auto needed = Needed(target, caller);
      Work work;
      if (current->pool->Take(work, &needed)) {
        current->pool->Run(std::move(work));
        continue;
      }
      // Refresh transitive edges if another running callback begins a nested Wait.
      std::unique_lock lock{target->mutex};
      target->completed.wait_for(lock, std::chrono::milliseconds{1},
                                 [&] { return Terminal(target->status.load()); });
    }
  }
};

JobSystem::JobSystem(std::size_t worker_count)
    : implementation_(std::make_unique<Implementation>(worker_count)) {}
JobSystem::~JobSystem() { Stop(); }

void JobSystem::Start() {
  auto *const implementation = implementation_.get();
  std::unique_lock lock{implementation->mutex};
  if (implementation->running)
    return;
  implementation->lanes =
      std::make_unique<Implementation::Lane[]>(implementation->requested_workers);
  implementation->next_lane = 0;
  implementation->running = true;
  try {
    for (std::size_t index = 0; index < implementation->requested_workers; ++index)
      implementation->workers.emplace_back(
          [implementation, index] { implementation->Worker(index); });
    implementation->worker_count.store(implementation->workers.size());
  } catch (...) {
    lock.unlock();
    Stop();
    throw;
  }
}

void JobSystem::Stop() {
  if (IsWorkerThread())
    throw std::logic_error("cannot join own worker pool");
  {
    std::unique_lock lock{implementation_->mutex};
    if (!implementation_->running)
      return;
    if (implementation_->stopping) {
      implementation_->available.wait(lock, [this] { return !implementation_->stopping; });
      return;
    }
    implementation_->stopping = true;
  }
  implementation_->available.notify_all();
  for (auto &worker : implementation_->workers)
    if (worker.joinable())
      worker.join();
  {
    std::lock_guard lock{implementation_->mutex};
    std::vector<std::thread>{}.swap(implementation_->workers);
    implementation_->lanes.reset();
    implementation_->worker_count.store(0);
    implementation_->running = false;
    implementation_->stopping = false;
  }
  implementation_->available.notify_all();
}

JobHandle JobSystem::Submit(JobDescriptor descriptor, std::span<const JobHandle> dependencies) {
  const auto priority = static_cast<std::size_t>(descriptor.priority);
  if (!descriptor.function || priority >= Implementation::priorities)
    throw std::invalid_argument("invalid job descriptor");
  for (const auto &dependency : dependencies)
    if (!dependency.IsValid())
      throw std::invalid_argument("job dependency is invalid");
  auto state = std::make_shared<JobHandle::State>();
  state->dependencies.assign(dependencies.begin(), dependencies.end());
  Implementation::Work work{std::move(descriptor), state};
  {
    auto &pool = *implementation_;
    std::lock_guard lock{pool.mutex};
    if (!pool.running || pool.stopping)
      throw std::logic_error("job system is not running");
    const bool local = IsWorkerThread();
    const auto index =
        local ? Implementation::current->index : pool.next_lane++ % pool.requested_workers;
    auto &lane = pool.lanes[index];
    std::lock_guard lane_lock{lane.mutex};
    auto &queue = lane.queues[priority];
    if (local)
      queue.push_front(std::move(work));
    else
      queue.push_back(std::move(work));
    lane.populated[priority].store(true);
    ++pool.queued[priority];
    ++pool.revision;
  }
  implementation_->available.notify_one();
  return JobHandle{std::move(state)};
}

void JobSystem::Wait(const JobHandle &handle) {
  auto target = handle.state_;
  if (!target)
    throw std::invalid_argument("job handle is invalid");
  if (Implementation::current && Implementation::current->active)
    Implementation::Help(target);
  std::unique_lock lock{target->mutex};
  target->completed.wait(lock, [&] { return Terminal(target->status.load()); });
  if (target->failure)
    std::rethrow_exception(target->failure);
}

std::size_t JobSystem::WorkerCount() const noexcept { return implementation_->worker_count.load(); }

bool JobSystem::IsWorkerThread() const noexcept {
  return Implementation::current && Implementation::current->pool == implementation_.get();
}

} // namespace nexora::core
