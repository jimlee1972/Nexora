#include "Nexora/RHI/Device.h"
#include "OwnedCommandQueue.h"

#include <array>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string_view>

using namespace nexora::rhi;
namespace {
void Require(bool ok, const char *message) {
  if (!ok)
    throw std::runtime_error(message);
}
template <class F> void Reject(F &&f) {
  bool rejected = false;
  try {
    f();
  } catch (const std::exception &) {
    rejected = true;
  }
  Require(rejected, "invalid owned submission was accepted");
}
struct Trace final {
  std::size_t destroyed{};
};
struct Tracked final : CommandList {
  explicit Tracked(Trace &trace) : trace_(trace) {}
  ~Tracked() override { ++trace_.destroyed; }
  void Transition(const Barrier &) override {}
  void BeginRendering(const RenderingInfo &) override {}
  void BindPipeline(PipelineHandle) override {}
  void Draw(std::uint32_t, std::uint32_t) override {}
  void EndRendering() override {}
  Trace &trace_;
};
std::unique_ptr<CommandList> Make(Trace &trace) { return std::make_unique<Tracked>(trace); }
void Model() {
  Trace trace;
  detail::OwnedCommandQueue queue;
  Reject([&] { (void)queue.Reserve({}); });
  Reject([&] { (void)queue.Commands(0); });
  for (std::uint64_t value = 1; value <= Device::MaximumOwnedSubmissions; ++value) {
    auto commands = Make(trace);
    const auto index = queue.Reserve(std::move(commands));
    Require(!commands && queue.Size() == value && trace.destroyed == 0,
            "exclusive ownership before native acceptance");
    queue.Publish(index, value);
  }
  Reject([&] { (void)queue.Reserve(Make(trace)); });
  Require(queue.Size() == 64 && trace.destroyed == 1, "full queue destroys only refused input");
  std::uint64_t last = 0;
  auto Finalize = [&](CommandList &, std::uint64_t value) {
    Require(value > last, "retirement ordering remains monotonic after slot reuse");
    last = value;
  };
  Require(queue.Collect(0, Finalize) == 0 && trace.destroyed == 1,
          "no early completion retirement");
  Require(queue.Collect(32, Finalize) == 32 && queue.Size() == 32 && last == 32,
          "exact completed prefix retired");
  for (std::uint64_t value = 65; value <= 96; ++value) {
    auto index = queue.Reserve(Make(trace));
    queue.Publish(index, value);
  }
  Require(queue.Collect(96, Finalize) == 64 && last == 96 && queue.Size() == 0 &&
              trace.destroyed == 97,
          "reused low slots cannot reorder finalization or leak command ownership");
  auto index = queue.Reserve(Make(trace));
  queue.Reject(index, false);
  Require(queue.Size() == 0 && !queue.Poisoned() && trace.destroyed == 98,
          "pre-accept failure destroys safely and restores capacity");
  index = queue.Reserve(Make(trace));
  Reject([&] { queue.Publish(index, 0); });
  queue.Reject(index, true);
  Require(queue.Size() == 1 && queue.Poisoned() && trace.destroyed == 98,
          "accepted unknown failure retains its command allocation");
  Require(queue.Collect((std::numeric_limits<std::uint64_t>::max)(), Finalize) == 0 &&
              queue.Size() == 1,
          "guessed high completion cannot free uncertain accepted command");
  Reject([&] { (void)queue.Reserve(Make(trace)); });
  Require(trace.destroyed == 99 && queue.Size() == 1, "poisoned queue refuses further ownership");
  unsigned uncertain = 0;
  Require(queue.Drain([&](CommandList &, std::uint64_t value) {
    Require(!value, "uncertain command cannot become a successful cache/timing sample");
    ++uncertain;
  }) == 0 && uncertain == 1 &&
              queue.Size() == 0 && !queue.Poisoned() && trace.destroyed == 100,
          "explicit successful-idle drain releases uncertain command without success token");
  index = queue.Reserve(Make(trace));
  Reject([&] { queue.Publish(index, 96); });
  queue.Publish(index, 97);
  Reject([&] {
    queue.Collect(97, [](CommandList &, std::uint64_t) {
      throw std::runtime_error("deliberate finalization failure");
    });
  });
  Require(queue.Size() == 1 && trace.destroyed == 100,
          "failed finalization preserves owned command until retry");
  Require(queue.Collect(97, Finalize) == 1 && trace.destroyed == 101,
          "finalization retry releases exactly once");
  auto validation = CreateValidationDevice();
  Require(!validation->Capabilities().owned_deferred_submission_enabled,
          "validation never advertises native asynchronous execution");
  Reject([&] { (void)validation->SubmitOwned(Make(trace)); });
  Require(trace.destroyed == 102 && validation->CollectCompletedSubmissions() == 0,
          "unsupported base consumes refusal and has no native retirement work");
  std::cout << "RHI_OWNED_MODEL cap64=1 ownership=1 prefix=1 slot_order=1 no_early_free=1 "
               "preaccept=1 uncertain_pin=1 drain=1 retry=1 unsupported=1\n";
}
int Native() {
#if defined(_WIN32)
  constexpr auto backend = Backend::Direct3D12;
#elif defined(__APPLE__)
  constexpr auto backend = Backend::Metal;
#else
  constexpr auto backend = Backend::Vulkan;
#endif
  DeviceCreationOptions options;
  if constexpr (backend == Backend::Direct3D12)
    options.d3d12_adapter_policy = D3D12AdapterPolicy::Software;
  auto disabled = CreateDeviceWithOptions(backend, options);
  if (!disabled)
    return 77;
  Require(!disabled->Capabilities().owned_deferred_submission_enabled,
          "default mode remains explicitly disabled");
  Reject([&] { (void)disabled->SubmitOwned(disabled->CreateCommandList(QueueType::Graphics)); });
  Require(disabled->Diagnostics().submitted_command_lists == 0,
          "disabled admission performs no native submit");
  options.enable_owned_deferred_submission = true;
  options.enable_recording_resource_reuse = true;
  auto device = CreateDeviceWithOptions(backend, options);
  Require(device && device->Capabilities().owned_deferred_submission_enabled &&
              !device->Capabilities().validation_only,
          "actual explicitly admitted native device");
  if constexpr (backend != Backend::Metal)
    Require(device->Capabilities().software_device,
            "cloud reference uses actual Vulkan/DX12 software adapter");
  Reject([&] { (void)device->SubmitOwned({}); });
  auto foreign = disabled->CreateCommandList(QueueType::Graphics);
  Reject([&] { (void)device->SubmitOwned(std::move(foreign)); });
  std::uint64_t last = 0;
  for (unsigned batch = 0; batch < 4; ++batch) {
    for (unsigned list = 0; list < 24; ++list) {
      auto commands = device->CreateCommandList(QueueType::Graphics);
      const auto value = device->SubmitOwned(std::move(commands));
      Require(!commands && value > last,
              "actual ownership transfer and monotonic native completion");
      last = value;
    }
    const auto submitted = device->Diagnostics();
    Require(submitted.owned_deferred_submissions == (batch + 1) * 24 &&
                submitted.synchronous_submission_waits == 0 &&
                submitted.owned_deferred_pending <= 64,
            "owned native path never requests synchronous Submit wait");
    device->WaitForSubmission(last);
    device->CollectCompletedSubmissions();
    Require(device->CompletedSubmissionValue() >= last &&
                device->Diagnostics().owned_deferred_pending == 0 &&
                device->Diagnostics().owned_deferred_retirements == (batch + 1) * 24,
            "actual completed native command allocations retire exactly once");
  }
  Reject([&] { device->WaitForSubmission((std::numeric_limits<std::uint64_t>::max)()); });
  if (device->Capabilities().recording_resource_reuse_enabled) {
    auto reuse = device->CreateCommandList(QueueType::Graphics);
    Require(device->Diagnostics().command_pool_reuses > 0 &&
                device->Diagnostics().cached_command_pools <= 8,
            "completion-gated bounded native allocator cache");
  }
  auto legacy = device->CreateCommandList(QueueType::Graphics);
  const auto value = device->Submit(*legacy);
  Require(value > last && device->CompletedSubmissionValue() >= value &&
              device->Diagnostics().synchronous_submission_waits == 1,
          "legacy synchronous Submit retains completion behavior");
  legacy.reset();
  (void)device->SubmitOwned(device->CreateCommandList(QueueType::Graphics));
  device
      .reset(); // Native teardown must drain its last owned command before destroying device state.
  std::cout << "RHI_OWNED_NATIVE lists=96 cap64=1 actual_fences=1 ordered=1 retired=1 "
               "no_submit_wait=1 legacy=1 unknown_wait=1 cache_bound=1 teardown=1\n";
  return 0;
}
} // namespace
int main(int argc, char **argv) {
  try {
    if (argc == 2 && std::string_view(argv[1]) == "--native")
      return Native();
    Model();
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
  return 0;
}
