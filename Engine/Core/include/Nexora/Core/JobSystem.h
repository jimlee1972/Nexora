#pragma once

#include "Nexora/Core/Api.h"
#include "Nexora/Core/Cancellation.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>

namespace nexora::core {

enum class JobPriority : std::uint8_t { Low, Normal, High };
enum class JobStatus : std::uint8_t { Queued, Running, Completed, Cancelled, Failed };

class NEXORA_CORE_API JobHandle final {
public:
  JobHandle() = default;
  [[nodiscard]] bool IsValid() const noexcept;
  [[nodiscard]] JobStatus Status() const noexcept;

private:
  struct State;
  explicit JobHandle(std::shared_ptr<State> state) : state_(std::move(state)) {}
  std::shared_ptr<State> state_;
  friend class JobSystem;
};

struct JobDescriptor final {
  // The function and its captures are owned until the job reaches a terminal
  // status. It runs once on a worker thread, unless cancellation is observed
  // before execution. Exceptions are captured as Failed and rethrown by Wait.
  std::function<void(const CancellationToken &)> function;
  JobPriority priority{JobPriority::Normal};
  CancellationToken cancellation;
  std::string debug_name;
};

class NEXORA_CORE_API JobSystem final {
public:
  explicit JobSystem(std::size_t worker_count = 0);
  ~JobSystem();
  JobSystem(const JobSystem &) = delete;
  JobSystem &operator=(const JobSystem &) = delete;

  void Start();
  // Drains accepted work. Calling Stop from this pool's worker throws logic_error.
  void Stop();
  [[nodiscard]] JobHandle Submit(JobDescriptor descriptor,
                                 std::span<const JobHandle> dependencies = {});
  // A worker can execute prerequisites on its own pool while waiting. Do not hold locks
  // required by those callbacks. Self-waits and dependency cycles throw logic_error.
  void Wait(const JobHandle &handle);
  [[nodiscard]] std::size_t WorkerCount() const noexcept;
  // True only on a worker of this pool; no lock or lifecycle-dependent metadata read.
  [[nodiscard]] bool IsWorkerThread() const noexcept;

private:
  struct Implementation;
  std::unique_ptr<Implementation> implementation_;
};

} // namespace nexora::core
