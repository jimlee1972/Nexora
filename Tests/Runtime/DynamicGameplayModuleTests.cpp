#include "Nexora/Runtime/GameplayModuleHost.h"

#include <atomic>
#include <cassert>
#include <condition_variable>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>

namespace {

struct Barrier final {
  std::mutex mutex;
  std::condition_variable changed;
  bool job_running{};
  std::uint64_t waited_generation{};
};

void WaitForJobs(void *opaque, std::uint64_t generation) {
  auto &barrier = *static_cast<Barrier *>(opaque);
  std::unique_lock lock(barrier.mutex);
  barrier.waited_generation = generation;
  barrier.changed.notify_all();
  barrier.changed.wait(lock, [&barrier] { return !barrier.job_running; });
}

NexoraGameplayHostV3 MakeHost() {
  NexoraGameplayHostV3 host{};
  host.struct_size = sizeof(host);
  host.abi_version = NEXORA_GAMEPLAY_ABI_VERSION;
  return host;
}

} // namespace

int main(int argc, char **argv) {
  assert(argc == 4);
  const std::filesystem::path first = argv[1];
  const std::filesystem::path second = argv[2];
  const std::filesystem::path failing = argv[3];

  const auto discovered = nexora::runtime::GameplayModuleHost::Discover(
      first.parent_path(), first.stem().string().starts_with("lib")
                               ? first.stem().string().substr(3)
                               : first.stem().string());
  assert(!discovered.empty() && std::filesystem::equivalent(discovered, first));
  assert(nexora::runtime::GameplayModuleHost::Discover(first.parent_path(), "missing").empty());

  {
    using Host = nexora::runtime::GameplayModuleHost;
    struct Guard {
      bool active{}, valid{};
      unsigned completed{};
    } guard;
    Host::ReloadTransaction capture{};
    capture.context = &guard;
    capture.capture_begin = [](void *context) noexcept {
      auto &g = *static_cast<Guard *>(context);
      return !std::exchange(g.active, true);
    };
    capture.capture_valid = [](void *context) noexcept {
      auto &g = *static_cast<Guard *>(context);
      return g.active && g.valid;
    };
    capture.capture_end = [](void *context) noexcept {
      auto &g = *static_cast<Guard *>(context);
      g.active = false;
      ++g.completed;
    };
    std::vector<std::byte> handoff, current;
    Host active(MakeHost());
    assert(active.Load(first) && active.Update(.016));
    assert(!active.ReloadForCheckpoint(second, capture, handoff));
    assert(active.GetReloadFailure() == Host::ReloadFailure::Isolation);
    assert(!guard.active && guard.completed == 1 && handoff.empty() && active.Generation() == 1);
    guard.valid = true;
    assert(!active.ReloadForCheckpoint(failing, capture, handoff));
    assert(guard.completed == 2 && handoff.empty() && active.Generation() == 1);
    const auto before = active.ProbeState();
    assert(active.ReloadForCheckpoint(second, capture, handoff));
    assert(guard.completed == 3 && active.Generation() == 2 &&
           handoff.size() == sizeof(std::uint32_t));
    assert(active.Update(.016));
    const auto after = active.CaptureCheckpoint(&current);
    assert(current != handoff && after.status == Host::StateProbe::Status::Captured);
    auto next = handoff;
    assert(active.ReloadForCheckpoint(first, capture, next) && next == current);
    assert(active.Generation() == 3);
    Host third(MakeHost());
    assert(!third.LoadReplacement(first, next, 1) && !third.LoadReplacement(first, next, 34));
    assert(third.LoadReplacement(first, next, 3));
    assert(third.Generation() == 3 && third.GetReloadStats().successful_reloads == 2);
    assert(!third.AcquireWork(2) && third.AcquireWork(3));
    third.Unload();
    active.Unload();
    Host fresh(MakeHost());
    assert(!fresh.LoadReplacement(second, {}));
    assert(!fresh.LoadReplacement(second, {std::byte{1}}));
    assert(!fresh.LoadReplacement(failing, handoff) && !fresh.IsLoaded() &&
           fresh.Generation() == 0);
    assert(fresh.LoadReplacement(second, handoff) && fresh.Generation() == 2);
    assert(fresh.GetReloadStats().successful_reloads == 1 &&
           fresh.GetReloadStats().migrated_bytes == handoff.size());
    assert(fresh.ProbeState().fingerprint == before.fingerprint);
    assert(fresh.RestoreCheckpoint(current) && fresh.ProbeState().fingerprint == after.fingerprint);
    assert(!fresh.AcquireWork(1) && fresh.AcquireWork(2));
    fresh.Unload();
    assert(!fresh.LoadReplacement(second, handoff));
  }

  Barrier barrier;
  nexora::runtime::GameplayModuleHost host(MakeHost(), {&barrier, &WaitForJobs});
  assert(host.Load(first));
  assert(host.Generation() == 1);
  assert(host.Update(0.016));
  assert(!host.Reload(first, {std::chrono::milliseconds{0}, 2, 1}));

  assert(!host.Reload(first.parent_path() / "missing-module"));
  assert(host.Generation() == 1);
  assert(host.Update(0.016));
  assert(!host.Reload(failing));
  assert(host.Generation() == 1);
  assert(host.Update(0.016));

  {
    std::scoped_lock lock(barrier.mutex);
    barrier.job_running = true;
    barrier.waited_generation = 0;
  }
  std::atomic_bool reload_finished{};
  std::thread reload([&] {
    assert(host.Reload(second, {std::chrono::milliseconds{1}, 2, 4}));
    reload_finished = true;
  });
  {
    std::unique_lock lock(barrier.mutex);
    barrier.changed.wait(lock, [&barrier] { return barrier.waited_generation == 1; });
    assert(!reload_finished);
    barrier.job_running = false;
  }
  barrier.changed.notify_all();
  reload.join();
  assert(host.Generation() == 2);

  for (int index = 0; index < 16; ++index) {
    assert(host.Reload(index % 2 == 0 ? first : second));
    assert(host.Update(0.016));
  }
  assert(host.Generation() == 18);

  {
    std::scoped_lock lock(barrier.mutex);
    barrier.job_running = true;
    barrier.waited_generation = 0;
  }
  std::atomic_bool shutdown_finished{};
  std::thread shutdown([&] {
    host.Unload();
    shutdown_finished = true;
  });
  {
    std::unique_lock lock(barrier.mutex);
    barrier.changed.wait(lock, [&barrier] { return barrier.waited_generation == 18; });
    assert(!shutdown_finished);
    barrier.job_running = false;
  }
  barrier.changed.notify_all();
  shutdown.join();
  assert(!host.IsLoaded());
}
