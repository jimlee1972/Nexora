#pragma once

#include "Nexora/Foundation/GameplayABI.h"
#include "Nexora/Runtime/Api.h"

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string_view>
#include <utility>
#include <vector>

namespace nexora::runtime {

// Owns the callable lifetime of one gameplay module. Calls and replacement are
// serialized so a reload can never invalidate code while update is executing.
class NEXORA_RUNTIME_API GameplayModuleHost final {
  struct WorkState final {
    std::mutex mutex;
    std::condition_variable changed;
    std::uint64_t generation{};
    std::size_t pending{};
    bool open{};
  };

public:
  enum class CallbackFailure : std::uint8_t { None, FixedUpdate, Update };
  enum class ReloadFailure : std::uint8_t {
    None,
    NotLoaded,
    InvalidCandidate,
    RestartRequired,
    SaveState,
    RestoreState,
    Initialization,
    Isolation,
    Unavailable,
    ResourceExhausted
  };
  static constexpr std::uint32_t kMaximumCheckpointReloads = 32;
  static constexpr std::uint32_t kMaximumStateBytes = 1024 * 1024;

  // A submitted job/queued callback retains this lease until its final module call returns.
  // The host's reload/unload waits for every lease. No function pointer is owned by the lease.
  class NEXORA_RUNTIME_API WorkLease final {
  public:
    WorkLease() = default;
    ~WorkLease();
    WorkLease(WorkLease &&other) noexcept;
    WorkLease &operator=(WorkLease &&other) noexcept;
    WorkLease(const WorkLease &) = delete;
    WorkLease &operator=(const WorkLease &) = delete;
    [[nodiscard]] explicit operator bool() const noexcept { return state_ != nullptr; }
    [[nodiscard]] std::uint64_t Generation() const noexcept { return generation_; }

  private:
    friend class GameplayModuleHost;
    WorkLease(std::shared_ptr<WorkState> state, std::uint64_t generation) noexcept
        : state_(std::move(state)), generation_(generation) {}
    void Release() noexcept;
    std::shared_ptr<WorkState> state_;
    std::uint64_t generation_{};
  };

  // Strict World/resource transaction. begin stages an unpublished candidate host; rollback
  // tolerates partial begin and runs after candidate destroy. retire quarantines old callbacks
  // and library finalizers; commit publishes the candidate after all old code has retired.
  // All hooks are required, serialized, nonthrowing and embedding-owned through Unload.
  struct ReloadTransaction final {
    void *context{};
    bool (*begin)(void *, NexoraGameplayHostV3 &) noexcept {};
    void (*rollback)(void *) noexcept {};
    void (*retire)(void *) noexcept {};
    void (*commit)(void *) noexcept {};
    // Optional all-or-none capture group. After real work drains, protect the live host before
    // either save_state call. end runs even after partial begin, save failure or allocation
    // failure, before candidate begin/rollback/retire. valid rejects ignored host-side-effect
    // errors.
    bool (*capture_begin)(void *) noexcept {};
    bool (*capture_valid)(void *) noexcept {};
    void (*capture_end)(void *) noexcept {};
    // Optional final admission of staged services after candidate start, before old retirement.
    bool (*validate)(void *) noexcept {};
  };

  struct FailureState final {
    CallbackFailure callback{CallbackFailure::None};
    std::int32_t result{NEXORA_GAMEPLAY_OK};
    std::uint64_t generation{};
  };

  struct FileStabilization final {
    std::chrono::milliseconds poll_interval{25};
    std::uint32_t required_stable_samples{2};
    std::uint32_t maximum_samples{40};
  };

  struct QuiescenceBarrier final {
    void *context{};
    void (*wait)(void *context, std::uint64_t generation){};
  };

  // For deterministic replay diagnostics. No state bytes cross the host boundary.
  // Successful capture covers only the bytes the module chooses to serialize.
  struct StateProbe final {
    enum class Status : std::uint8_t { NotLoaded, Unsupported, Failed, Captured };
    Status status{Status::Failed};
    std::uint64_t fingerprint{};
    std::uint32_t bytes{};
  };
  // Serialized like reload. Call without holding any work lease for this generation.
  // save_state must be repeatable, with no externally visible effects.
  [[nodiscard]] StateProbe ProbeState();
  // Trusted host persistence only. Discard the fresh paused process on load failure.
  [[nodiscard]] StateProbe CaptureCheckpoint(std::vector<std::byte> *output);
  [[nodiscard]] bool RestoreCheckpoint(const std::vector<std::byte> &state);
  // Trusted, module-state-only Player. Export the exact handoff consumed
  // by a successful reload. Only the capture group may be supplied.
  [[nodiscard]] bool ReloadForCheckpoint(const std::filesystem::path &library,
                                         const ReloadTransaction &guard,
                                         std::vector<std::byte> &handoff);
  // Fresh host only. Restore the saved generation without loading the retired
  // library. Its handoff precedes on_start, the current checkpoint follows.
  [[nodiscard]] bool LoadReplacement(const std::filesystem::path &library,
                                     const std::vector<std::byte> &handoff);
  [[nodiscard]] bool LoadReplacement(const std::filesystem::path &library,
                                     const std::vector<std::byte> &handoff,
                                     std::uint64_t generation);

  struct ReloadStats final {
    std::uint64_t successful_reloads{};
    std::chrono::nanoseconds last_reload_duration{};
    std::uint32_t migrated_bytes{};
  };
  explicit GameplayModuleHost(NexoraGameplayHostV3 host);
  GameplayModuleHost(NexoraGameplayHostV3 host, QuiescenceBarrier quiescence);
  // World/resource embeddings use this strict overload. Missing isolation rejects reload with
  // RestartRequired. The older overloads retain the module-state-only embedding contract.
  GameplayModuleHost(NexoraGameplayHostV3 host, QuiescenceBarrier quiescence,
                     ReloadTransaction transaction);
  ~GameplayModuleHost();

  GameplayModuleHost(const GameplayModuleHost &) = delete;
  GameplayModuleHost &operator=(const GameplayModuleHost &) = delete;

  [[nodiscard]] bool Load(NexoraGameModuleLoadV3Fn load);
  [[nodiscard]] bool Reload(NexoraGameModuleLoadV3Fn load);
  [[nodiscard]] bool Load(const std::filesystem::path &library);
  // Opens a candidate and negotiates its V3 table without create/start/update/stop/destroy.
  // Synchronous, no host/world borrow. The loader and platform library initializers may execute;
  // this is admission of an authorized module, not a sandbox or gameplay acceptance test.
  [[nodiscard]] static bool Inspect(const std::filesystem::path &library);
  [[nodiscard]] bool Reload(const std::filesystem::path &library);
  [[nodiscard]] bool Reload(const std::filesystem::path &library, FileStabilization stabilization);
  [[nodiscard]] static std::filesystem::path Discover(const std::filesystem::path &directory,
                                                      std::string_view module_name);
  [[nodiscard]] bool FixedUpdate(double fixed_delta_seconds);
  [[nodiscard]] bool Update(double delta_seconds);
  void Unload() noexcept;
  [[nodiscard]] bool IsLoaded() const noexcept;
  // True only for a loaded module advertising a non-null optional fixed_update callback.
  [[nodiscard]] bool SupportsFixedUpdate() const noexcept;
  [[nodiscard]] std::uint64_t Generation() const noexcept;
  [[nodiscard]] ReloadStats GetReloadStats() const noexcept;
  [[nodiscard]] FailureState GetFailureState() const noexcept;
  [[nodiscard]] ReloadFailure GetReloadFailure() const noexcept;
  // Register before publishing work, including queued callbacks. Rejects closed/stale
  // generations, including while a reload barrier runs. May be called from a module callback;
  // it does not re-enter lifecycle serialization. Never call after host owner teardown begins.
  [[nodiscard]] WorkLease AcquireWork(std::uint64_t expected_generation) noexcept;

private:
  struct DynamicLibrary;
  [[nodiscard]] bool Create(NexoraGameModuleLoadV3Fn load, NexoraGameModuleV3 &module,
                            const NexoraGameplayHostV3 &host) const;
  [[nodiscard]] bool LoadLocked(NexoraGameModuleLoadV3Fn load, DynamicLibrary *library,
                                const std::vector<std::byte> *handoff = nullptr,
                                std::uint64_t generation = 1);
  [[nodiscard]] bool ReloadFile(const std::filesystem::path &library,
                                FileStabilization stabilization, const ReloadTransaction *guard,
                                std::vector<std::byte> *handoff);
  [[nodiscard]] bool ReloadLocked(NexoraGameModuleLoadV3Fn load, DynamicLibrary *candidate_library,
                                  const ReloadTransaction *guard = nullptr,
                                  std::vector<std::byte> *handoff = nullptr);
  [[nodiscard]] ReloadFailure CaptureLocked(std::vector<std::byte> &saved_state,
                                            const ReloadTransaction &guard);
  void QuiesceLocked() const noexcept;
  void ShutdownLocked() noexcept;
  void OpenWorkLocked() noexcept;

  NexoraGameplayHostV3 host_{};
  QuiescenceBarrier quiescence_{};
  ReloadTransaction transaction_{};
  bool strict_transaction_{};
  mutable std::mutex mutex_;
  const std::shared_ptr<WorkState> work_{std::make_shared<WorkState>()};
  NexoraGameModuleV3 module_{};
  std::unique_ptr<NexoraGameplayHostV3> module_host_;
  DynamicLibrary *library_{};
  std::uint64_t generation_{};
  bool loaded_{};
  ReloadStats reload_stats_{};
  FailureState failure_state_{};
  ReloadFailure reload_failure_{};
};

} // namespace nexora::runtime
