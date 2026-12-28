#include "Nexora/Renderer/GPUDrivenPipeline.h"
#include "Nexora/Renderer/RenderGraph.h"

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

using namespace nexora;
using namespace nexora::renderer;

namespace {
void Require(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << '\n';
    std::exit(1);
  }
}
GPUSceneReferenceObject Object(std::uint32_t slot, math::Vector3 center, float radius,
                               std::uint32_t mesh, std::uint32_t material,
                               std::uint32_t lod_count = 3) {
  GPUSceneReferenceObject result;
  result.object = {slot, 1};
  result.descriptor.world_bounds = {center, radius};
  result.descriptor.mesh_resource_index = mesh;
  result.descriptor.material_resource_index = material;
  result.descriptor.lod.lod_count = lod_count;
  return result;
}
void TestCullingLODCompactionAndClassification() {
  GPUSceneReferenceSnapshot scene;
  scene.objects = {Object(0, {0, 0, 0.2F}, 0.05F, 8, 2), Object(1, {0.2F, 0, 0.2F}, 0.05F, 8, 2),
                   Object(2, {0, 0, 0.8F}, 0.05F, 3, 1), Object(3, {2, 0, 0.2F}, 0.05F, 5, 0),
                   Object(4, {0, 0, 0.9F}, 0.05F, 6, 0)};
  scene.objects.back().descriptor.visibility_flags = 0;
  GPUDrivenView view;
  view.maximum_distance = 0.85F;
  view.lod_distances = {0.15F, 0.5F};
  const auto result = BuildGPUDrivenCommands(scene, view);
  Require(result.statistics.candidates == 5 && result.statistics.frustum_rejected == 1,
          "frustum and visibility stages reject expected candidates");
  Require(result.instances.size() == 3 && result.commands.size() == 2,
          "visible instances are compacted into bins");
  Require(result.commands[0].material_resource_index == 1 && result.commands[0].lod_index == 2 &&
              result.commands[0].instance_count == 1 &&
              result.commands[1].material_resource_index == 2 &&
              result.commands[1].lod_index == 1 && result.commands[1].instance_count == 2,
          "LOD selection and indirect arguments are deterministic");
  Require(result.commands[0].first_instance == 0 && result.commands[1].first_instance == 1,
          "indirect offsets address compacted storage");
}
void TestHiZAndInvalidation() {
  const float depth[] = {0.25F, 0.25F, 0.25F, 0.25F};
  const auto pyramid = HiZPyramid::Build(2, 2, depth);
  Require(pyramid.mips.size() == 2 && pyramid.mips[1][0] == 0.25F,
          "Hi-Z builds a max-depth mip chain");
  GPUSceneReferenceSnapshot scene;
  scene.objects = {Object(0, {0, 0, 0.8F}, 0.05F, 1, 1)};
  GPUDrivenView view;
  view.hi_z = &pyramid;
  view.hi_z_policy = HiZPolicy::Enabled;
  auto result = BuildGPUDrivenCommands(scene, view);
  Require(result.instances.empty() && result.statistics.occlusion_rejected == 1,
          "Hi-Z rejects a sphere behind stored depth");
  view.hi_z_policy = HiZPolicy::Invalidated;
  result = BuildGPUDrivenCommands(scene, view);
  Require(result.instances.size() == 1, "invalidated history accepts candidates");
}
void TestInvalidDepthInput() {
  const float depth[] = {1.0F};
  const auto invalid = HiZPyramid::Build(2, 2, depth);
  Require(invalid.mips.empty() && invalid.width == 0, "invalid depth dimensions fail closed");
}
void TestReferenceComparison() {
  GPUSceneReferenceSnapshot scene;
  scene.objects = {Object(3, {0, 0, 0.2F}, 0.05F, 4, 2)};
  const auto reference = BuildGPUDrivenCommands(scene, {});
  auto gpu_output = reference;
  Require(CompareGPUDrivenResults(reference, gpu_output).matches,
          "identical GPU output matches the CPU reference");
  ++gpu_output.commands[0].instance_count;
  const auto mismatch = CompareGPUDrivenResults(reference, gpu_output);
  Require(!mismatch.matches && mismatch.first_command_mismatch == 0,
          "indirect argument mismatch identifies its first command");
}
void TestIndirectDrawRangeRule() {
  using rhi::DrawIndirectArgumentSize;
  using rhi::GPUDrivenIndirectCommandStride;
  using rhi::IndirectDrawRangeFits;
  constexpr std::uint64_t one = GPUDrivenIndirectCommandStride;
  // The last command needs only its draw prefix: (n - 1) * stride + offset + 16 bytes.
  static_assert(IndirectDrawRangeFits(one, 0, GPUDrivenIndirectCommandStride, 1));
  static_assert(IndirectDrawRangeFits(GPUDrivenIndirectCommandStride + DrawIndirectArgumentSize, 0,
                                      GPUDrivenIndirectCommandStride, 2));
  static_assert(
      !IndirectDrawRangeFits(GPUDrivenIndirectCommandStride + DrawIndirectArgumentSize - 1, 0,
                             GPUDrivenIndirectCommandStride, 2));
  static_assert(!IndirectDrawRangeFits(one, 0, GPUDrivenIndirectCommandStride, 2));
  static_assert(IndirectDrawRangeFits(one + 4, 4, GPUDrivenIndirectCommandStride, 1));
  static_assert(!IndirectDrawRangeFits(one, one - DrawIndirectArgumentSize + 1,
                                       GPUDrivenIndirectCommandStride, 1));
  static_assert(!IndirectDrawRangeFits(one, one + 1, GPUDrivenIndirectCommandStride, 1));
  static_assert(!IndirectDrawRangeFits(one, 0, GPUDrivenIndirectCommandStride, 0));
  // Extreme counts and strides cannot overflow into a false "fits".
  // (2^32 - 2) * (2^32 - 1) + 16 bytes is just under 2^64, so this fits without wrapping...
  static_assert(IndirectDrawRangeFits(UINT64_MAX, 0, UINT32_MAX, UINT32_MAX));
  // ...and half that buffer does not, rather than wrapping into a false "fits".
  static_assert(!IndirectDrawRangeFits(UINT64_MAX / 2, 0, UINT32_MAX, UINT32_MAX));
  static_assert(
      !IndirectDrawRangeFits(UINT64_MAX, UINT64_MAX - DrawIndirectArgumentSize + 1, 4, 1));
}

// Binds an indirect buffer sized for `capacity` canonical commands and checks that drawing more
// than fit is rejected before anything reaches the driver, on any backend.
void TestIndirectDrawRangeOn(const std::unique_ptr<rhi::Device> &device, std::string_view label) {
  auto graphics = device->CreateCommandList(rhi::QueueType::Graphics);
  const auto target = device->CreateTexture(
      {1, 1, rhi::TextureFormat::Rgba8Unorm, rhi::ResourceState::RenderTarget, "range target"});
  const auto pipeline = device->CreatePipeline({1, 1, rhi::TextureFormat::Rgba8Unorm, "range"});
  // Two commands: one full record plus the second one's draw prefix.
  const std::uint64_t size = rhi::GPUDrivenIndirectCommandStride + rhi::DrawIndirectArgumentSize;
  const auto indirect = device->CreateBuffer({size, "range indirect"});
  const std::vector<std::byte> zeros(size);
  device->WriteBuffer(indirect, 0, zeros);
  const auto tiny = device->CreateBuffer({rhi::DrawIndirectArgumentSize - 4, "range tiny"});
  graphics->BeginRendering({target, 1, 1});
  graphics->BindPipeline(pipeline);
  const auto throws = [](auto &&call) {
    try {
      call();
    } catch (const std::logic_error &) {
      return true;
    }
    return false;
  };
  Require(
      throws([&] { graphics->BindIndirectBuffer(tiny, 0, rhi::GPUDrivenIndirectCommandStride); }),
      std::string(label) + ": a buffer smaller than one draw must not bind");
  graphics->BindIndirectBuffer(indirect, 0, rhi::GPUDrivenIndirectCommandStride);
  Require(throws([&] { graphics->DrawIndirect(3); }),
          std::string(label) + ": drawing past the bound buffer must be rejected");
  graphics->DrawIndirect(2);
  graphics->BindIndirectBuffer(indirect, 4, rhi::GPUDrivenIndirectCommandStride);
  Require(throws([&] { graphics->DrawIndirect(2); }),
          std::string(label) + ": the offset must count toward the range");
  graphics->DrawIndirect(1);
  graphics->EndRendering();
  device->Submit(*graphics);
  Require(device->Diagnostics().indirect_draw_calls == 2,
          std::string(label) + ": only the in-range draws are recorded");
  device->DestroyBuffer(tiny);
  device->DestroyBuffer(indirect);
  device->DestroyPipeline(pipeline);
  device->DestroyTexture(target);
}

void TestIndirectDrawRange() {
  TestIndirectDrawRangeRule();
  TestIndirectDrawRangeOn(rhi::CreateValidationDevice(), "validation backend");
#if !defined(_WIN32) && !defined(__APPLE__)
  if (rhi::IsBackendAvailable(rhi::Backend::Vulkan))
    TestIndirectDrawRangeOn(rhi::CreateDevice(rhi::Backend::Vulkan), "Vulkan backend");
#endif
}

void TestNormalPathRecordsNoReadbackOn(const std::unique_ptr<rhi::Device> &device,
                                       std::string_view label) {
  auto compute = device->CreateCommandList(rhi::QueueType::Compute);
  auto graphics = device->CreateCommandList(rhi::QueueType::Graphics);
  const auto target = device->CreateTexture(
      {1, 1, rhi::TextureFormat::Rgba8Unorm, rhi::ResourceState::RenderTarget, "target"});
  const auto pipeline =
      device->CreatePipeline({1, 1, rhi::TextureFormat::Rgba8Unorm, "gpu-driven"});
  const auto compute_pipeline = device->CreatePipeline(
      {1, 2, rhi::TextureFormat::Rgba8Unorm, "gpu-driven compute", rhi::PipelineType::Compute});
  const auto storage = device->CreateBuffer({sizeof(std::uint32_t), "gpu-driven storage"});
  compute->BindPipeline(compute_pipeline);
  compute->BindStorageBuffer(0, storage);
  graphics->BeginRendering({target, 1, 1});
  graphics->BindPipeline(pipeline);
  RecordGPUDrivenExecution(*compute, *graphics, 4096, 7);
  graphics->EndRendering();
  device->Submit(*compute);
  device->Submit(*graphics);
  const auto diagnostics = device->Diagnostics();
  Require(diagnostics.compute_dispatches == 1 && diagnostics.indirect_draw_calls == 1 &&
              diagnostics.draw_calls == 1,
          std::string(label) + ": normal path dispatches once and submits GPU-generated bins "
                               "indirectly");
  Require(diagnostics.readbacks == 0,
          std::string(label) + ": normal GPU-driven execution records no readback");
  device->DestroyPipeline(pipeline);
  device->DestroyPipeline(compute_pipeline);
  device->DestroyBuffer(storage);
  device->DestroyTexture(target);
}
void TestNormalPathRecordsNoReadback() {
  TestNormalPathRecordsNoReadbackOn(rhi::CreateValidationDevice(), "validation backend");
}
#if defined(__APPLE__)
void TestMetalCommandRecording() {
  Require(rhi::IsBackendAvailable(rhi::Backend::Metal), "Metal is required on the macOS runner");
  auto device = rhi::CreateDevice(rhi::Backend::Metal);
  auto compute = device->CreateCommandList(rhi::QueueType::Compute);
  auto graphics = device->CreateCommandList(rhi::QueueType::Graphics);
  const auto target = device->CreateTexture(
      {1, 1, rhi::TextureFormat::Rgba8Unorm, rhi::ResourceState::RenderTarget, "metal target"});
  const auto graphicsPipeline =
      device->CreatePipeline({1, 1, rhi::TextureFormat::Rgba8Unorm, "metal indirect"});
  const auto computePipeline = device->CreatePipeline(
      {1, 2, rhi::TextureFormat::Rgba8Unorm, "metal compute", rhi::PipelineType::Compute});
  const auto storage = device->CreateBuffer({sizeof(std::uint32_t), "metal storage"});
  const auto indirect =
      device->CreateBuffer({rhi::GPUDrivenIndirectCommandStride, "metal indirect"});
  rhi::GPUDrivenIndirectCommand command{};
  command.draw.vertex_count = 3;
  command.draw.instance_count = 1;
  device->WriteBuffer(indirect, 0, std::as_bytes(std::span{&command, 1}));
  compute->BindPipeline(computePipeline);
  compute->BindStorageBuffer(0, storage);
  compute->Dispatch(1);
  graphics->BeginRendering({target, 1, 1});
  graphics->BindPipeline(graphicsPipeline);
  graphics->BindIndirectBuffer(indirect, 0, rhi::GPUDrivenIndirectCommandStride);
  graphics->DrawIndirect(1);
  graphics->EndRendering();
  device->Submit(*compute);
  device->Submit(*graphics);
  const auto diagnostics = device->Diagnostics();
  Require(diagnostics.compute_dispatches == 1 && diagnostics.indirect_draw_calls == 1,
          "Metal records compute and canonical-stride indirect work");
  device->DestroyBuffer(indirect);
  device->DestroyBuffer(storage);
  device->DestroyPipeline(computePipeline);
  device->DestroyPipeline(graphicsPipeline);
  device->DestroyTexture(target);
}
#endif
#if !defined(_WIN32) && !defined(__APPLE__)
void TestDispatchPreconditionsOnVulkan() {
  // Keep the Vulkan-specific argument-validation regression alongside its native comparison gate.
  if (!rhi::IsBackendAvailable(rhi::Backend::Vulkan)) {
    const auto *required = std::getenv("NEXORA_REQUIRE_NATIVE_BACKENDS");
    Require(!(required && *required == '1'), "Vulkan is required but unavailable");
    return;
  }
  auto device = rhi::CreateDevice(rhi::Backend::Vulkan);
  auto compute = device->CreateCommandList(rhi::QueueType::Compute);
  const auto pipeline = device->CreatePipeline(
      {1, 2, rhi::TextureFormat::Rgba8Unorm, "compute", rhi::PipelineType::Compute});
  const auto storage = device->CreateBuffer({sizeof(std::uint32_t), "compute storage"});
  compute->BindPipeline(pipeline);
  compute->BindStorageBuffer(0, storage);
  bool threw = false;
  try {
    compute->Dispatch(0);
  } catch (const std::logic_error &) {
    threw = true;
  }
  Require(threw, "Vulkan Dispatch must reject a zero group count before touching the driver");
  device->DestroyBuffer(storage);
  device->DestroyPipeline(pipeline);
}
#endif
void TestCopyGraph(rhi::Backend backend, rhi::DeviceCreationOptions options) {
  options.enable_independent_queues = true;
  options.enable_native_copy_queue = true;
  auto device = rhi::CreateDeviceWithOptions(backend, options);
  const auto source = device->CreateBuffer({4, "source"});
  const auto middle = device->CreateBuffer({4, "middle"});
  const auto destination = device->CreateBuffer({4, "destination"});
  const std::uint32_t expected = 0x12345678;
  device->WriteBuffer(source, 0, std::as_bytes(std::span{&expected, 1}));
  RenderGraph graph;
  const auto a = graph.ImportBuffer(source);
  const auto b = graph.ImportBuffer(middle);
  const auto c = graph.ImportBuffer(destination);
  (void)graph.AddPass(
      {"copy input",
       rhi::QueueType::Copy,
       {},
       {},
       [&](rhi::CommandList &list, auto) { list.CopyBuffer(source, 0, middle, 0, 4); },
       {},
       {{a, rhi::BufferAccess::ShaderRead}},
       {{b, rhi::BufferAccess::StorageReadWrite}}});
  // No shader binding here. The graph barrier alone must carry the declared dependency.
  (void)graph.AddPass({"compute access",
                       rhi::QueueType::Compute,
                       {},
                       {},
                       [](auto &, auto) {},
                       {},
                       {{b, rhi::BufferAccess::ShaderRead}},
                       {}});
  (void)graph.AddPass(
      {"copy output",
       rhi::QueueType::Copy,
       {},
       {},
       [&](rhi::CommandList &list, auto) { list.CopyBuffer(middle, 0, destination, 0, 4); },
       {},
       {{b, rhi::BufferAccess::ShaderRead}},
       {{c, rhi::BufferAccess::StorageReadWrite}}});
  graph.Compile();
  RenderGraph::ExecutionOptions execution_options;
  execution_options.dependency_completion = RenderGraph::DependencyCompletion::GpuOrdered;
  auto execution = graph.ExecuteDeferred(*device, execution_options);
  const auto stats = device->Diagnostics();
  Require(stats.native_copy_queue_submissions == 2 && stats.native_compute_queue_submissions == 1 &&
              stats.native_queue_gpu_waits == 2 && stats.native_timeline_wait_requests == 0,
          "Copy graph did not preserve GPU dependencies");
  execution.Wait();
  std::uint32_t actual{};
  device->ReadBufferForTesting(destination, 0, std::as_writable_bytes(std::span{&actual, 1}));
  Require(actual == expected, "Copy graph data mismatch");
  device->DestroyBuffer(destination);
  device->DestroyBuffer(middle);
  device->DestroyBuffer(source);
}
void TestNativeComputeOnBackend(rhi::Backend backend, std::string_view label,
                                bool owned_graph = false, bool timeline = false,
                                bool gpu_ordered = false, bool queue_handoffs = false) {
  const auto *required = std::getenv("NEXORA_REQUIRE_NATIVE_BACKENDS");
  const bool require_native = required && *required == '1';
  if (!rhi::IsBackendAvailable(backend)) {
    Require(!owned_graph && !require_native,
            std::string(label) + " backend is required but unavailable");
    return;
  }
  if (backend == rhi::Backend::Metal) {
    const auto *metal = std::getenv("NEXORA_SLANG_COMPUTE_METAL_PATH");
    if (!metal || !*metal) {
      Require(!owned_graph && !require_native,
              "Metal GPU-driven artifact is required for native execution");
      return;
    }
  }
  if (backend == rhi::Backend::Direct3D12) {
    const auto *dxil = std::getenv("NEXORA_SLANG_COMPUTE_DXIL_PATH");
    if (!dxil || *dxil == '\0') {
      Require(!owned_graph && !require_native,
              "D3D12 compute DXIL is required for native GPU-driven execution");
      return;
    }
  }
  rhi::DeviceCreationOptions options;
  options.enable_owned_deferred_submission = owned_graph;
  options.enable_native_submission_timeline = timeline;
  if (owned_graph && backend == rhi::Backend::Direct3D12)
    options.d3d12_adapter_policy = rhi::D3D12AdapterPolicy::Software;
  if (queue_handoffs) {
    auto probe = rhi::CreateDeviceWithOptions(backend, options);
    const auto support = probe->Capabilities().native_queue_handoff_support;
    Require(support != rhi::CapabilitySupport::Unknown &&
                !probe->Capabilities().native_queue_handoffs_enabled,
            "exact native queue admission discovery/default-off routing");
    options.enable_native_queue_handoffs = true;
    if (probe->Capabilities().native_copy_queue_support == rhi::CapabilitySupport::Supported)
      TestCopyGraph(backend, options);
    if (probe->Capabilities().cross_family_copy_support == rhi::CapabilitySupport::Supported) {
      auto split = options;
      split.enable_cross_family_queues = true;
      TestCopyGraph(backend, split);
    }
    if (support != rhi::CapabilitySupport::Supported) {
      Require(backend == rhi::Backend::Vulkan, "D3D12 software queue graph must execute");
      bool rejected = false;
      try {
        (void)rhi::CreateDeviceWithOptions(backend, options);
      } catch (const std::exception &) {
        rejected = true;
      }
      Require(rejected, "unavailable native queues silently fell back");
      std::cout << "GRAPH_NATIVE_QUEUES supported=0 backend=" << static_cast<unsigned>(backend)
                << " strict_refusal=1 default_off=1 no_emulation=1\n";
      return;
    }
  }
  auto device =
      owned_graph ? rhi::CreateDeviceWithOptions(backend, options) : rhi::CreateDevice(backend);
  if (owned_graph)
    Require(!device->Capabilities().validation_only &&
                device->Capabilities().owned_deferred_submission_enabled &&
                (backend == rhi::Backend::Metal || device->Capabilities().software_device),
            "actual explicitly admitted native owned GPU-driven graph");
  if (timeline) {
    const auto expected =
        backend == rhi::Backend::Vulkan       ? rhi::NativeSubmissionTimeline::VulkanSemaphore
        : backend == rhi::Backend::Direct3D12 ? rhi::NativeSubmissionTimeline::D3D12Fence
                                              : rhi::NativeSubmissionTimeline::MetalSharedEvent;
    Require(owned_graph && device->Capabilities().native_submission_timeline_enabled &&
                device->Capabilities().native_submission_timeline == expected,
            "GPU-driven consumer requires exact actual native timeline source");
  }
  GPUSceneReferenceSnapshot scene;
  scene.objects = {Object(8, {0, 0, 0.2F}, 0.05F, 8, 2),  Object(2, {0.2F, 0, 0.2F}, 0.05F, 8, 2),
                   Object(7, {0, 0, 0.8F}, 0.05F, 3, 1),  Object(4, {2, 0, 0.2F}, 0.05F, 5, 0),
                   Object(5, {0, 0, 0.95F}, 0.05F, 7, 0), Object(9, {0, 0, 0.4F}, 0.05F, 6, 0)};
  scene.objects.back().descriptor.visibility_flags = 0;
  const float depth[] = {0.25F, 0.25F, 0.25F, 0.25F};
  const auto hi_z = HiZPyramid::Build(2, 2, depth);
  GPUDrivenView view;
  view.maximum_distance = 0.85F;
  view.lod_distances = {0.15F, 0.5F};
  view.hi_z = &hi_z;
  view.hi_z_policy = HiZPolicy::Enabled;
  const auto reference = BuildGPUDrivenCommands(scene, view);
  Require(reference.statistics.frustum_rejected == 1 &&
              reference.statistics.distance_rejected == 1 &&
              reference.statistics.occlusion_rejected == 1 && reference.commands.size() == 1 &&
              reference.commands[0].instance_count == 2,
          "native fixture exercises every culling stage, compaction, and classification");

  constexpr std::size_t header_words = 44;
  constexpr std::size_t candidate_words = 12;
  std::vector<std::uint32_t> packed(header_words + scene.objects.size() * candidate_words);
  const auto bits = [](float value) { return std::bit_cast<std::uint32_t>(value); };
  packed[0] = static_cast<std::uint32_t>(scene.objects.size());
  packed[1] = hi_z.width;
  packed[2] = hi_z.height;
  packed[3] = static_cast<std::uint32_t>(hi_z.mips.size());
  packed[4] = bits(view.maximum_distance);
  packed[5] = bits(view.occlusion_bias);
  packed[6] = static_cast<std::uint32_t>(view.hi_z_policy);
  packed[7] = bits(view.camera_position.x);
  packed[8] = bits(view.camera_position.y);
  packed[9] = bits(view.camera_position.z);
  packed[10] = static_cast<std::uint32_t>(view.lod_distances.size());
  for (std::size_t index = 0; index < view.lod_distances.size(); ++index)
    packed[11 + index] = bits(view.lod_distances[index]);
  for (std::size_t index = 0; index < view.view_projection.values.size(); ++index)
    packed[20 + index] = bits(view.view_projection.values[index]);
  for (std::size_t index = 0; index < scene.objects.size(); ++index) {
    const auto &entry = scene.objects[index];
    const auto &object = entry.descriptor;
    const auto base = header_words + index * candidate_words;
    packed[base] = bits(object.world_bounds.center.x);
    packed[base + 1] = bits(object.world_bounds.center.y);
    packed[base + 2] = bits(object.world_bounds.center.z);
    packed[base + 3] = bits(object.world_bounds.radius);
    packed[base + 4] = entry.object.slot;
    packed[base + 5] = entry.object.generation;
    packed[base + 6] = object.mesh_resource_index;
    packed[base + 7] = object.material_resource_index;
    packed[base + 8] = object.visibility_flags;
    packed[base + 9] = object.lod.lod_count;
  }
  for (std::size_t mip = 0; mip < hi_z.mips.size(); ++mip) {
    packed[36 + mip] = static_cast<std::uint32_t>(packed.size());
    for (const float value : hi_z.mips[mip])
      packed.push_back(bits(value));
  }
  const auto input =
      device->CreateBuffer({packed.size() * sizeof(std::uint32_t), "compute candidates"});
  const auto visible =
      device->CreateBuffer({scene.objects.size() * 5 * sizeof(std::uint32_t), "compute visible"});
  const auto indirect = device->CreateBuffer(
      {scene.objects.size() * rhi::GPUDrivenIndirectCommandStride, "compute indirect"});
  const auto statistics = device->CreateBuffer({8 * sizeof(std::uint32_t), "compute statistics"});
  device->WriteBuffer(input, 0, std::as_bytes(std::span{packed}));
  const auto pipeline = device->CreatePipeline(
      {1, 2, rhi::TextureFormat::Rgba8Unorm, "native compute", rhi::PipelineType::Compute});
  const auto graphics_pipeline =
      device->CreatePipeline({1, 1, rhi::TextureFormat::Rgba8Unorm, "native indirect"});
  const rhi::TextureDescriptor target_descriptor{1, 1, rhi::TextureFormat::Rgba8Unorm,
                                                 rhi::ResourceState::ShaderRead,
                                                 "GPU-driven color target"};
  const auto target = device->CreateTexture(target_descriptor);
  RenderGraph graph;
  const auto token = graph.ImportTexture(target, target_descriptor);
  const auto graph_input = graph.ImportBuffer(input);
  const auto graph_visible = graph.ImportBuffer(visible);
  const auto graph_indirect = graph.ImportBuffer(indirect);
  const auto graph_statistics = graph.ImportBuffer(statistics);
  RenderGraph::PassDescriptor compute_pass{
      "GPU-driven compute",
      rhi::QueueType::Compute,
      {},
      {},
      [&](rhi::CommandList &commands, std::span<const rhi::TextureHandle>) {
        commands.BindStorageBuffer(0, input);
        commands.BindStorageBuffer(1, visible);
        commands.BindStorageBuffer(2, indirect);
        commands.BindStorageBuffer(3, statistics);
        commands.BindPipeline(pipeline);
        RecordGPUDrivenCompute(commands, static_cast<std::uint32_t>(scene.objects.size()));
      },
      {},
      {{graph_input, rhi::BufferAccess::ShaderRead}},
      {{graph_visible, rhi::BufferAccess::StorageReadWrite},
       {graph_indirect, rhi::BufferAccess::StorageReadWrite},
       {graph_statistics, rhi::BufferAccess::StorageReadWrite}}};
  (void)graph.AddPass(compute_pass);
  compute_pass.name = "GPU-driven same-state recompute";
  (void)graph.AddPass(std::move(compute_pass));
  (void)graph.AddPass(
      {"GPU-driven indirect draw",
       rhi::QueueType::Graphics,
       {},
       {{token, rhi::ResourceState::RenderTarget}},
       [&](rhi::CommandList &commands, std::span<const rhi::TextureHandle> textures) {
         commands.BeginRendering({textures[token.id], 1, 1});
         commands.BindPipeline(graphics_pipeline);
         commands.BindIndirectBuffer(indirect, 0, rhi::GPUDrivenIndirectCommandStride);
         RecordGPUDrivenIndirect(commands, static_cast<std::uint32_t>(scene.objects.size()));
         commands.EndRendering();
       },
       {},
       {{graph_indirect, rhi::BufferAccess::IndirectRead}},
       {}});
  graph.Compile();
  if (owned_graph) {
    renderer::RenderGraph::ExecutionOptions execution_options;
    if (gpu_ordered)
      execution_options.dependency_completion =
          renderer::RenderGraph::DependencyCompletion::GpuOrdered;
    auto execution = graph.ExecuteDeferred(*device, execution_options);
    Require(graph.GetStatistics().submitted_pass_count == 3 &&
                graph.GetStatistics().completed_pass_count == (gpu_ordered ? 0U : 2U) &&
                graph.GetStatistics().deferred_pass_count == (gpu_ordered ? 3U : 1U) &&
                device->Diagnostics().owned_deferred_submissions == 3 &&
                device->Diagnostics().synchronous_submission_waits == 0,
            "actual compute/recompute/indirect graph used owned completion cohorts");
    if (gpu_ordered)
      Require(device->Capabilities().gpu_ordered_owned_dependencies &&
                  device->Diagnostics().native_timeline_wait_requests == 0,
              "GPU ordered compute/indirect graph performed implicit CPU timeline wait");
    if (queue_handoffs) {
      const auto observed = device->Diagnostics();
      Require(device->Capabilities().native_queue_handoffs_enabled &&
                  observed.native_compute_queue_submissions == 2 &&
                  observed.native_graphics_queue_submissions == 1 &&
                  observed.native_queue_gpu_waits == 1,
              "actual producer/consumer graph did not use distinct native queues with GPU wait");
    }
    execution.Wait();
    Require(device->Diagnostics().owned_deferred_retirements == 3 &&
                device->Diagnostics().owned_deferred_pending == 0,
            "actual compute/indirect command ownership not retired before caller assets");
  } else {
    graph.Execute(*device);
  }
  Require(graph.GetStatistics().queue_transfer_count == 0 &&
              graph.GetStatistics().buffer_queue_transfer_count == 5 &&
              graph.GetStatistics().buffer_barrier_count == 8,
          "RenderGraph infers compute-to-indirect dependency and real buffer queue handoffs");
  Require(device->Diagnostics().readbacks == 0,
          "production RenderGraph passes do not read back GPU output");
  std::vector<std::uint32_t> output(scene.objects.size() * 5);
  std::vector<std::uint32_t> arguments(scene.objects.size() * rhi::GPUDrivenIndirectCommandWords);
  std::uint32_t counts[8]{};
  device->ReadBufferForTesting(visible, 0, std::as_writable_bytes(std::span{output}));
  device->ReadBufferForTesting(indirect, 0, std::as_writable_bytes(std::span{arguments}));
  device->ReadBufferForTesting(statistics, 0, std::as_writable_bytes(std::span{counts}));
  GPUDrivenResult gpu_output;
  gpu_output.statistics = {counts[0], counts[1], counts[2], counts[3]};
  for (std::size_t index = 0; index < counts[4]; ++index) {
    const auto base = index * 5;
    gpu_output.instances.push_back(
        {{output[base], output[base + 1]}, output[base + 2], output[base + 3], output[base + 4]});
  }
  for (std::size_t index = 0; index < counts[5]; ++index) {
    const auto base = index * rhi::GPUDrivenIndirectCommandWords +
                      rhi::DrawIndirectArgumentSize / sizeof(std::uint32_t);
    gpu_output.commands.push_back({arguments[base], arguments[base + 1], arguments[base + 2],
                                   arguments[base + 3], arguments[base + 4]});
  }
  Require(CompareGPUDrivenResults(reference, gpu_output).matches,
          std::string("native ") + std::string(label) +
              " stages match CPU frustum, distance/LOD, Hi-Z, compaction, "
              "classification, and indirect generation");
  Require(device->Diagnostics().compute_dispatches == 2 && device->Diagnostics().readbacks == 3,
          std::string(label) + " compute diagnostics distinguish dispatch from test-only readback");
  Require(device->Diagnostics().indirect_draw_calls == 1,
          std::string(label) +
              " RenderGraph graphics pass consumes the compute stage before indirect drawing");
  if (timeline) {
    const auto observed = device->Diagnostics();
    Require(observed.native_timeline_signals >= 3 && observed.native_timeline_queries > 0 &&
                observed.native_timeline_wait_requests > 0,
            "actual compute-to-indirect consumer uses native timeline signal/query/wait");
  }
  device->DestroyTexture(target);
  device->DestroyPipeline(graphics_pipeline);
  device->DestroyPipeline(pipeline);
  device->DestroyBuffer(statistics);
  device->DestroyBuffer(indirect);
  device->DestroyBuffer(visible);
  device->DestroyBuffer(input);
  if (queue_handoffs)
    std::cout << "GRAPH_NATIVE_QUEUES supported=1 backend=" << static_cast<unsigned>(backend)
              << " passes=3 compute=2 graphics=1 gpu_waits=1 cpu_oracle=1 raw_waw=1 indirect=1 "
                 "no_production_readback=1 no_prefix_cpu_wait=1 retired=1\n";
  else if (gpu_ordered)
    std::cout << "GRAPH_GPU_ORDERED_GPU_DRIVEN passes=3 dispatches=2 indirect=1 cpu_oracle=1 "
                 "raw_waw=1 logical_handoff=1 no_production_readback=1 no_prefix_wait=1\n";
  else if (timeline)
    std::cout << "GRAPH_NATIVE_TIMELINE_GPU_DRIVEN passes=3 dispatches=2 indirect=1 cpu_oracle=1 "
                 "raw_waw=1 logical_handoff=1 no_production_readback=1 no_submit_wait=1 "
                 "native_timeline=1\n";
  else if (owned_graph)
    std::cout << "GRAPH_OWNED_GPU_DRIVEN passes=3 dispatches=2 indirect=1 cpu_oracle=1 raw_waw=1 "
                 "logical_handoff=1 no_production_readback=1 no_submit_wait=1\n";
}
} // namespace
int main(int argc, char **argv) {
  if (argc == 2 && (std::string_view(argv[1]) == "--owned-graph" ||
                    std::string_view(argv[1]) == "--timeline-graph" ||
                    std::string_view(argv[1]) == "--ordered-graph" ||
                    std::string_view(argv[1]) == "--queue-graph")) {
    const bool timeline = std::string_view(argv[1]) != "--owned-graph";
    const bool queue_handoffs = std::string_view(argv[1]) == "--queue-graph";
    const bool gpu_ordered = std::string_view(argv[1]) == "--ordered-graph" || queue_handoffs;
    try {
#if defined(_WIN32)
      TestNativeComputeOnBackend(rhi::Backend::Direct3D12, "D3D12", true, timeline, gpu_ordered,
                                 queue_handoffs);
#elif defined(__APPLE__)
      TestNativeComputeOnBackend(rhi::Backend::Metal, "Metal", true, timeline, gpu_ordered,
                                 queue_handoffs);
#else
      TestNativeComputeOnBackend(rhi::Backend::Vulkan, "Vulkan", true, timeline, gpu_ordered,
                                 queue_handoffs);
#endif
    } catch (const std::exception &error) {
      std::cerr << error.what() << '\n';
      return 1;
    }
    return 0;
  }
  if (argc != 1)
    return 1;
  TestCullingLODCompactionAndClassification();
  TestHiZAndInvalidation();
  TestInvalidDepthInput();
  TestReferenceComparison();
  TestNormalPathRecordsNoReadback();
  try {
    TestIndirectDrawRange();
  } catch (const std::exception &error) {
    std::cerr << "FAIL: indirect draw range threw: " << error.what() << '\n';
    return 1;
  }
#if defined(__APPLE__)
  if (const auto *artifact = std::getenv("NEXORA_SLANG_COMPUTE_METAL_PATH");
      !artifact || !*artifact)
    TestMetalCommandRecording();
#endif
  try {
#if defined(_WIN32)
    TestNativeComputeOnBackend(rhi::Backend::Direct3D12, "D3D12");
#elif defined(__APPLE__)
    TestNativeComputeOnBackend(rhi::Backend::Metal, "Metal");
#else
    TestDispatchPreconditionsOnVulkan();
    TestNativeComputeOnBackend(rhi::Backend::Vulkan, "Vulkan");
#endif
  } catch (const std::exception &error) {
    std::cerr << "FAIL: native GPU-driven backend threw: " << error.what() << '\n';
    return 1;
  }
  std::cout << "GPU-driven pipeline tests passed\n";
  return 0;
}
