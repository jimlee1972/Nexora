#include "NativeQueueTestSupport.h"
#include "Nexora/GpuSkinning/PoseSampling.h"
#include "Nexora/RHI/Capabilities.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <limits>
#include <stdexcept>
using namespace nexora;
using namespace nexora::gpu_skinning;
namespace {
constexpr std::uint32_t Sentinel = 0xcdcdcdcdU, Guard = 16;
void Require(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}
template <class F> void Reject(F function) {
  bool refused = false;
  try {
    function();
  } catch (const std::exception &) {
    refused = true;
  }
  Require(refused, "invalid operation admitted");
}
bool RequireSoftware() {
#if defined(_WIN32)
  char *value = nullptr;
  std::size_t length = 0;
  Require(_dupenv_s(&value, &length, "NEXORA_REQUIRE_SOFTWARE_GPU") == 0, "software setting");
  const bool required = value && *value == '1';
  std::free(value);
  return required;
#else
  const auto *value = std::getenv("NEXORA_REQUIRE_SOFTWARE_GPU");
  return value && *value == '1';
#endif
}
animation::AnimationPoseStorage Storage(std::uint32_t joints) {
  std::vector<animation::JointPose> data(std::size_t(joints) * 4);
  const std::array<float, 4> angles{0, 0.0001F, 2.8F, -2.8F};
  for (unsigned frame = 0; frame < 4; ++frame)
    for (unsigned joint = 0; joint < joints; ++joint) {
      auto &p = data[std::size_t(frame) * joints + joint];
      p.translation = {float(joint) * .125F - float(frame) * .5F,
                       joint % 2 ? 3.F : float(frame) * .75F, -2};
      p.scale = {.25F + float(frame) * .25F, 1 + float(joint) * .125F, .0001F};
      const float angle = joint % 3 == 0 ? 0 : angles[frame];
      p.rotation = {0, std::sin(angle * .5F), 0, std::cos(angle * .5F)};
      if (joint % 7 == 6 && frame == 2)
        p.rotation = {1, 0, 0, 0};
      if (frame % 2)
        p.rotation = {-p.rotation.x, -p.rotation.y, -p.rotation.z, -p.rotation.w};
    }
  animation::AnimationPoseStorage result;
  Require(result.Build(joints, data), "build actual NPS1 storage");
  return result;
}
std::vector<std::uint32_t> Copy(const PackedPoseSampling &p) {
  return {p.Words().begin(), p.Words().end()};
}
void Portable() {
  auto storage = Storage(3);
  const auto bytes = storage.Bytes();
  auto packed = PackPose(77, storage, 1.25);
  Require(packed.has_value(), "own compressed sampling packet");
  const auto words = Copy(*packed);
  Require(words.size() == rhi::pose_sampling::InputWords && words[0] == NEXORA_POSE_INPUT_MAGIC &&
              words[1] == 1 && words[2] == 3 && words[3] == rhi::pose_sampling::InputWords &&
              words[4] == rhi::pose_sampling::OutputWords &&
              std::bit_cast<float>(words[5]) == .25F && !words[6] && !words[7],
          "fixed versioned header");
  for (unsigned j = 0; j < 3; ++j) {
    const auto base = 8 + j * 22;
    Require(std::memcmp(words.data() + base, bytes.data() + 16 + j * 48, 48) == 0,
            "unaltered NPS1 bounds bytes");
    for (unsigned side = 0; side < 2; ++side)
      Require(std::memcmp(words.data() + base + 12 + side * 5,
                          bytes.data() + 16 + 3 * 48 + ((1 + side) * 3 + j) * 20, 20) == 0,
              "unaltered selected compressed frame bytes; no CPU decode");
  }
  Require(std::all_of(words.begin() + 8 + 3 * 22, words.end(), [](auto v) { return v == 0; }),
          "inactive input zero");
  Require(packed->Skeleton() == 77 && packed->JointCount() == 3 && packed->Frame() == 1.25,
          "own identity");
  auto copied = *packed;
  auto moved = std::move(*packed);
  storage = {};
  packed.reset();
  Require(Copy(copied) == words && Copy(moved) == words, "copies own bytes after source release");
  storage = Storage(256);
  Require(PackPose(77, storage, 3).has_value(), "maximum joints and final endpoint");
  const auto end = Copy(*PackPose(77, storage, 3));
  Require(std::equal(end.begin() + 20, end.begin() + 25, end.begin() + 25),
          "last frame duplicates endpoints");
  Require(!PackPose(0, storage, 0) && !PackPose(77, {}, 0) && !PackPose(77, Storage(257), 0),
          "identity/count bounds");
  for (double frame : {-1.0, 3.00001, std::numeric_limits<double>::quiet_NaN(),
                       std::numeric_limits<double>::infinity()})
    Require(!PackPose(77, storage, frame), "invalid frame preserves earlier packet");
  animation::AnimationPoseStorage large;
  animation::JointPose p;
  p.translation.x = 1000001;
  Require(large.Build(1, std::span(&p, 1)) && !PackPose(77, large, 0), "native numerical range");
  rhi::PipelineDescriptor descriptor{1, 2, rhi::TextureFormat::Rgba8Unorm, "pose",
                                     rhi::PipelineType::Compute};
  descriptor.compute_shader = rhi::ComputeShaderVariant::CompressedPoseSampling;
  const auto requirements = rhi::EffectivePipelineRequirements(descriptor);
  Require(requirements.minimum_tiers[std::size_t(rhi::GraphicsFeature::Compute)] ==
                  rhi::FeatureVersion{1, 0} &&
              requirements.minimum_dxil_shader_model == rhi::FeatureVersion{},
          "baseline compute; old enum identities unchanged");
  auto validation = rhi::CreateValidationDevice();
  Reject([&] { PoseSamplingPass pass(*validation); });
  Reject([&] { (void)validation->CreatePipeline(descriptor); });
  Require(validation->Diagnostics().compute_dispatches == 0,
          "validation cannot emulate GPU pose sampling");
  std::cout << "GPU_POSE_PACKET compressed_bytes=1 owning=1 frame_bounds=1 cap256=1 baseline=1 "
               "validation_refuses=1\n";
}
std::array<float, 10> Channels(const animation::JointPose &p) {
  return {p.translation.x, p.translation.y, p.translation.z, p.rotation.x, p.rotation.y,
          p.rotation.z,    p.rotation.w,    p.scale.x,       p.scale.y,    p.scale.z};
}
void Check(rhi::Device &device, const SampledPose &pose,
           const animation::AnimationPoseStorage &storage, double frame) {
  if (device.Capabilities().owned_deferred_submission_enabled)
    device.WaitForSubmission(pose.Submission());
  const auto expected = storage.Sample(frame);
  Require(expected.has_value(), "independent existing CPU sampler");
  std::vector<std::uint32_t> data(rhi::pose_sampling::OutputWords + Guard);
  device.ReadBufferForTesting(pose.Buffer(), 0, std::as_writable_bytes(std::span(data)));
  Require(data[0] == NEXORA_POSE_OUTPUT_MAGIC && data[1] == expected->size() && data[2] == 1 &&
              data[3] == 0,
          "actual GPU pose header");
  for (std::size_t j = 0; j < expected->size(); ++j) {
    const auto reference = Channels((*expected)[j]);
    const auto at = 4 + j * 12;
    for (unsigned c = 0; c < 10; ++c) {
      const auto value = std::bit_cast<float>(data[at + c]);
      Require(std::isfinite(value) && std::abs(double(value) - reference[c]) <=
                                          2e-4 + std::abs(double(reference[c])) * 2e-5,
              "native compressed TRS differs from existing CPU sampler");
    }
    Require(data[at + 10] == 0 && data[at + 11] == 0, "valid joint flags/reserved");
  }
  Require(std::all_of(data.begin() + std::ptrdiff_t(4 + expected->size() * 12), data.end(),
                      [](auto v) { return v == Sentinel; }),
          "inactive joints and output canaries untouched");
}
struct Raw final {
  rhi::Device &device;
  std::array<rhi::BufferHandle, 4> buffers{};
  Raw(rhi::Device &d, const PackedPoseSampling &packet) : device(d) {
    buffers[0] = device.CreateBuffer({rhi::pose_sampling::InputBytes, "raw pose input"});
    buffers[1] =
        device.CreateBuffer({rhi::pose_sampling::OutputBytes + Guard * 4, "raw pose output"});
    for (unsigned n = 2; n < 4; ++n)
      buffers[n] = device.CreateBuffer({16, "raw pose unused"});
    device.WriteBuffer(buffers[0], 0, std::as_bytes(packet.Words()));
    const std::vector<std::uint32_t> initial(rhi::pose_sampling::OutputWords + Guard, Sentinel);
    device.WriteBuffer(buffers[1], 0, std::as_bytes(std::span(initial)));
  }
  ~Raw() {
    device.WaitIdle();
    for (auto b : buffers)
      if (b.generation)
        device.DestroyBuffer(b);
  }
  std::unique_ptr<rhi::CommandList> Bind(rhi::PipelineHandle pipeline) {
    auto commands = device.CreateCommandList(rhi::QueueType::Graphics);
    commands->BindPipeline(pipeline);
    for (unsigned n = 0; n < 4; ++n)
      commands->BindStorageBuffer(n, buffers[n]);
    return commands;
  }
  std::vector<std::uint32_t> Read() {
    std::vector<std::uint32_t> data(rhi::pose_sampling::OutputWords + Guard);
    device.ReadBufferForTesting(buffers[1], 0, std::as_writable_bytes(std::span(data)));
    return data;
  }
};
void Native(bool owned_mode = false, bool queues = false) {
#if defined(_WIN32)
  constexpr auto backend = rhi::Backend::Direct3D12;
#elif defined(__APPLE__)
  constexpr auto backend = rhi::Backend::Metal;
#else
  constexpr auto backend = rhi::Backend::Vulkan;
#endif
  rhi::DeviceCreationOptions options;
  options.enable_owned_deferred_submission = owned_mode;
  if constexpr (backend == rhi::Backend::Direct3D12)
    options.d3d12_adapter_policy = rhi::D3D12AdapterPolicy::Software;
  auto device = test::CreateQueueDevice(backend, options, queues, 2);
  if (!device)
    return;
  const auto caps = device->Capabilities();
  Require(caps.owned_deferred_submission_enabled == owned_mode, "explicit owned mode capability");
  Require(!caps.validation_only && (!RequireSoftware() || caps.software_device),
          "required actual software native compute");
  auto Submit = [&](std::unique_ptr<rhi::CommandList> &commands) {
    const auto value =
        owned_mode ? device->SubmitOwned(std::move(commands)) : device->Submit(*commands);
    // The raw guard fixture is the CPU consumer; SubmitOwned itself must not wait.
    if (owned_mode)
      device->WaitForSubmission(value);
    return value;
  };
  auto pass = std::make_unique<PoseSamplingPass>(*device);
  auto storage = Storage(1);
  auto packet = PackPose(77, storage, 0);
  auto moved = std::move(*packet);
  Require(!moved.Words().empty(), "moved packet owns upload");
  Reject([&] { (void)pass->Dispatch(*packet); });
  std::uint32_t cases = 0;
  std::unique_ptr<SampledPose> last;
  for (auto joints : {1U, 3U, 63U, 65U, 256U}) {
    storage = Storage(joints);
    for (double frame : {0., .125, .5, .999, 1., 1.5, 2.999, 3.}) {
      packet = PackPose(77, storage, frame);
      Require(packet.has_value(), "native packet");
      const auto before = device->Diagnostics();
      last = pass->Dispatch(*packet);
      test::CheckComputeDispatch(*device, before, queues);
      const auto after = device->Diagnostics();
      Require(after.compute_dispatches == before.compute_dispatches + 1 &&
                  after.readbacks == before.readbacks && last->Skeleton() == 77 &&
                  last->JointCount() == joints && last->Frame() == frame,
              "real compute without production readback");
      Check(*device, *last, storage, frame);
      ++cases;
    }
  }
  packet.reset();
  pass.reset();
  Check(*device, *last, storage, 3);
  Require(!last->RetainUntil(0) && last->RetainUntil(last->Submission()) && last->Ready(),
          "own result outlives packet/pass");
  rhi::PipelineDescriptor descriptor{33, 44, rhi::TextureFormat::Rgba8Unorm, "raw pose",
                                     rhi::PipelineType::Compute};
  descriptor.compute_shader = rhi::ComputeShaderVariant::CompressedPoseSampling;
  const auto pipeline = device->CreatePipeline(descriptor);
  storage = Storage(1);
  packet = PackPose(77, storage, .5);
  unsigned guards = 0;
  for (unsigned invalid = 0; invalid < 8; ++invalid) {
    Raw raw(*device, *packet);
    auto data = Copy(*packet);
    switch (invalid) {
    case 0:
      data[0] = 0;
      break;
    case 1:
      data[1] = 2;
      break;
    case 2:
      data[2] = 257;
      break;
    case 3:
      data[3]--;
      break;
    case 4:
      data[4]--;
      break;
    case 5:
      data[5] = 0x7fc00000U;
      break;
    case 6:
      data[5] = std::bit_cast<std::uint32_t>(1.01F);
      break;
    default:
      data[7] = 1;
      break;
    }
    device->WriteBuffer(raw.buffers[0], 0, std::as_bytes(std::span(data)));
    auto commands = raw.Bind(pipeline);
    commands->Dispatch(1);
    Submit(commands);
    const auto output = raw.Read();
    Require(output[0] == NEXORA_POSE_OUTPUT_MAGIC && output[1] == 0 && output[3] == 1 &&
                std::all_of(output.begin() + 4, output.end(), [](auto v) { return v == Sentinel; }),
            "raw header fails before indexing");
    ++guards;
  }
  for (unsigned invalid = 0; invalid < 4; ++invalid) {
    Raw raw(*device, *packet);
    auto data = Copy(*packet);
    if (invalid == 0)
      data[8] = 0x7fc00000U;
    if (invalid == 1)
      data[8 + 3] = std::bit_cast<std::uint32_t>(0.F);
    if (invalid == 2)
      data[8] = std::bit_cast<std::uint32_t>(1000001.F);
    if (invalid == 3) {
      data[8 + 13] &= 65535;
      data[8 + 14] = 0;
      data[8 + 15] &= 0xffff0000U;
    }
    device->WriteBuffer(raw.buffers[0], 0, std::as_bytes(std::span(data)));
    auto commands = raw.Bind(pipeline);
    commands->Dispatch(1);
    Submit(commands);
    const auto output = raw.Read();
    Require(
        output[3] == 0 && output[14] == 2 && output[15] == 0 &&
            std::all_of(output.begin() + 4, output.begin() + 14, [](auto v) { return v == 0; }) &&
            std::all_of(output.begin() + 16, output.end(), [](auto v) { return v == Sentinel; }),
        "raw joint malformed bounds/quaternion refuses");
    ++guards;
  }
  {
    Raw raw(*device, *packet);
    const auto tiny = device->CreateBuffer({16, "undersized"});
    for (unsigned slot = 0; slot < 2; ++slot) {
      auto c = raw.Bind(pipeline);
      c->BindStorageBuffer(slot, tiny);
      Reject([&] { c->Dispatch(1); });
    }
    device->DestroyBuffer(tiny);
    for (auto shape : std::array<std::array<std::uint32_t, 3>, 4>{
             {{0, 1, 1}, {257, 1, 1}, {1, 2, 1}, {1, 1, 2}}}) {
      auto c = raw.Bind(pipeline);
      Reject([&] { c->Dispatch(shape[0], shape[1], shape[2]); });
    }
    auto c = raw.Bind(pipeline);
    c->BindStorageBuffer(2, raw.buffers[0]);
    Reject([&] { c->Dispatch(1); });
  }
  {
    Raw raw(*device, *packet);
    auto c = device->CreateCommandList(rhi::QueueType::Graphics);
    c->BindPipeline(pipeline);
    for (unsigned n = 0; n < 3; ++n)
      c->BindStorageBuffer(n, raw.buffers[n]);
    Reject([&] { c->Dispatch(1); });
  }
  {
    Raw raw(*device, *packet);
    auto c = raw.Bind(pipeline);
    c->Dispatch(1);
    device->WriteBuffer(raw.buffers[0], 0, std::as_bytes(packet->Words()));
    Reject([&] { Submit(c); });
  }
  {
    Raw raw(*device, *packet);
    auto c = raw.Bind(pipeline);
    c->Dispatch(1);
    const auto old = raw.buffers[0];
    device->DestroyBuffer(old);
    raw.buffers[0] = device->CreateBuffer({rhi::pose_sampling::InputBytes, "recreated"});
    Require(old.index == raw.buffers[0].index && old.generation != raw.buffers[0].generation,
            "real handle generation");
    Reject([&] { Submit(c); });
  }
  device->DestroyPipeline(pipeline);
  const auto diagnostics = device->Diagnostics();
  last.reset();
  device->CollectCompletedSubmissions();
  if (owned_mode) {
    const auto owned_diagnostics = device->Diagnostics();
    Require(owned_diagnostics.owned_deferred_submissions == 52 &&
                owned_diagnostics.owned_deferred_retirements == 52 &&
                owned_diagnostics.owned_deferred_pending == 0 &&
                owned_diagnostics.synchronous_submission_waits == 0,
            "all actual oracle and guard commands use owned submission without Submit waits");
    std::cout
        << "GPU_POSE_OWNED submissions=52 retired=52 pending=0 no_submit_wait=1 oracle_guards=1\n";
  }
  std::cout << "GPU_POSE_NATIVE backend=" << unsigned(backend)
            << " software=" << caps.software_device << " oracle_cases=" << cases
            << " guard_cases=" << guards << " dispatches=" << diagnostics.compute_dispatches
            << "\n";
  if (queues)
    test::ReportQueueExecution(*device, 2);
}
} // namespace
int main(int argc, char **argv) {
  try {
    if (argc == 2 &&
        (std::string_view(argv[1]) == "--native" || std::string_view(argv[1]) == "--native-owned" ||
         std::string_view(argv[1]) == "--native-queues"))
      Native(std::string_view(argv[1]) != "--native",
             std::string_view(argv[1]) == "--native-queues");
    else
      Portable();
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
  return 0;
}
