#pragma once
#include "GpuMemory.h"
#include "Nexora/RHI/RayTracing.h"
#include <algorithm>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <type_traits>
// Include after d3d12.h. Baseline SDK builds need not declare ray interfaces.
#if defined(__ID3D12Device5_INTERFACE_DEFINED__) &&                                                \
    defined(__ID3D12GraphicsCommandList4_INTERFACE_DEFINED__)
#define NEXORA_D3D12_RAY_TRACING 1
#include <wrl/client.h>
namespace nexora::rhi::detail {
using Microsoft::WRL::ComPtr;
inline constexpr std::uint64_t RayAllocationLimit = 64ULL * 1024 * 1024;
inline void CheckRay(HRESULT result, const char *operation) {
  if (FAILED(result))
    throw std::runtime_error(std::string(operation) + " failed with HRESULT " +
                             std::to_string(static_cast<unsigned long>(result)));
}
// Snapshots share both the resource and its single allocation charge.
struct RayResource {
  GpuPages::Lease charge;
  ComPtr<ID3D12Resource> native;
  ID3D12Resource *Get() const noexcept { return native.Get(); }
  ID3D12Resource *operator->() const noexcept { return native.Get(); }
  explicit operator bool() const noexcept { return Get() != nullptr; }
};
inline RayResource RayBuffer(GpuPages &pages, ID3D12Device &device, UINT64 size, bool upload,
                             D3D12_RESOURCE_STATES state, bool readback = false) {
  if (!size || size > RayAllocationLimit)
    throw std::invalid_argument("ray allocation exceeds bounded size: " + std::to_string(size));
  D3D12_HEAP_PROPERTIES heap{};
  if (upload && readback)
    throw std::invalid_argument("ray storage cannot be both upload and readback");
  heap.Type = upload     ? D3D12_HEAP_TYPE_UPLOAD
              : readback ? D3D12_HEAP_TYPE_READBACK
                         : D3D12_HEAP_TYPE_DEFAULT;
  heap.CreationNodeMask = heap.VisibleNodeMask = 1;
  D3D12_RESOURCE_DESC description{};
  description.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
  description.Width = size;
  description.Height = 1;
  description.DepthOrArraySize = description.MipLevels = 1;
  description.SampleDesc.Count = 1;
  description.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
  if (!upload && !readback)
    description.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
  RayResource result;
  if (pages.Enabled())
    result.charge =
        pages.Auxiliary(device.GetResourceAllocationInfo(0, 1, &description).SizeInBytes);
  CheckRay(device.CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &description, state, nullptr,
                                          IID_PPV_ARGS(&result.native)),
           "Create ray buffer");
  return result;
}
inline void ValidateRayPrebuild(const D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO &size,
                                const char *operation, bool updatable = false) {
  if (!size.ResultDataMaxSizeInBytes || size.ResultDataMaxSizeInBytes > RayAllocationLimit ||
      size.ScratchDataSizeInBytes > RayAllocationLimit ||
      (updatable && size.UpdateScratchDataSizeInBytes > RayAllocationLimit))
    throw std::runtime_error(std::string(operation) + " prebuild exceeds bounded size: result=" +
                             std::to_string(size.ResultDataMaxSizeInBytes) +
                             " scratch=" + std::to_string(size.ScratchDataSizeInBytes));
}
inline RayResource RayScratchBuffer(GpuPages &pages, ID3D12Device &device, UINT64 size) {
  // Software implementations may build without scratch storage. Keep result allocations nonzero.
  if (!size)
    return {};
  return RayBuffer(pages, device, size, false, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
}
inline D3D12_GPU_VIRTUAL_ADDRESS RayScratchAddress(const RayResource &scratch) {
  return scratch ? scratch->GetGPUVirtualAddress() : 0;
}
inline void UploadRayBytes(ID3D12Resource &resource, std::span<const std::byte> bytes) {
  void *mapped{};
  const D3D12_RANGE read{0, 0};
  CheckRay(resource.Map(0, &read, &mapped), "Map ray upload");
  std::memcpy(mapped, bytes.data(), bytes.size());
  const D3D12_RANGE written{0, bytes.size()};
  resource.Unmap(0, &written);
}
struct NativeRayScene final {
#if NEXORA_ENABLE_D3D12_OPACITY_MICROMAPS
  // Declared first: linked OMM storage outlives the BLAS/TLAS that reference it.
  RayResource opacity_input, opacity_descriptors, opacity_indices, opacity_array;
#endif
  RayResource vertices, instances, bottom, top;
  bool opacity_micromaps{};
  bool updatable{};
  bool allow_compaction{};
  std::uint32_t triangle_count{};
  std::uint32_t instance_count{1};
  std::array<RayInstanceTransform, RayMaximumInstances> transforms{};
  std::array<float, 3> geometry_min{}, geometry_max{};
};
struct PendingRayScene final {
  // An out-of-place update reads old AS storage until its build completion, even on late failure.
  NativeRayScene source;
  NativeRayScene scene;
  RayResource bottom_scratch, top_scratch;
  RayResource compact_info, compact_readback;
  std::uint32_t compact_info_count{};
#if NEXORA_ENABLE_D3D12_OPACITY_MICROMAPS
  RayResource opacity_scratch;
#endif
  ComPtr<ID3D12CommandAllocator> allocator;
  ComPtr<ID3D12GraphicsCommandList4> commands;
};
static_assert(std::is_nothrow_move_constructible_v<PendingRayScene>);
static_assert(std::is_nothrow_move_assignable_v<NativeRayScene>);
inline void BeginRaySceneCommands(ID3D12Device5 &device, PendingRayScene &pending) {
  // A recycled context's previous phase has completed before replacing its allocator/list.
  pending.commands.Reset();
  pending.allocator.Reset();
  CheckRay(device.CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                                         IID_PPV_ARGS(&pending.allocator)),
           "Create ray scene allocator");
  CheckRay(device.CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, pending.allocator.Get(),
                                    nullptr, IID_PPV_ARGS(&pending.commands)),
           "Create ray scene list");
}
inline void ValidateRayInstanceBounds(const NativeRayScene &scene,
                                      const RayInstanceTransform &transform) {
  if (!IsRayInstanceTransformValid(transform))
    throw std::invalid_argument("invalid bounded ray instance transform");
  for (std::size_t row = 0; row < 3; ++row) {
    double extent = std::abs(static_cast<double>(transform.matrix[row * 4 + 3]));
    for (std::size_t column = 0; column < 3; ++column)
      extent += std::abs(static_cast<double>(transform.matrix[row * 4 + column])) *
                std::max(std::abs(static_cast<double>(scene.geometry_min[column])),
                         std::abs(static_cast<double>(scene.geometry_max[column])));
    if (extent > std::numeric_limits<float>::max())
      throw std::invalid_argument("transformed ray scene bounds exceed finite float storage");
  }
}
inline std::span<const RayInstanceTransform> RayTransforms(const NativeRayScene &scene) {
  return {scene.transforms.data(), scene.instance_count};
}
inline void UploadRayInstances(GpuPages &pages, ID3D12Device5 &device, NativeRayScene &scene) {
  std::array<D3D12_RAYTRACING_INSTANCE_DESC, RayMaximumInstances> instances{};
  for (std::uint32_t i = 0; i < scene.instance_count; ++i) {
    auto &instance = instances[i];
    static_assert(sizeof(instance.Transform) == sizeof(scene.transforms[i].matrix));
    std::memcpy(instance.Transform, scene.transforms[i].matrix.data(), sizeof(instance.Transform));
    instance.InstanceID = i * scene.triangle_count;
    instance.InstanceMask = 0xff;
    instance.AccelerationStructure = scene.bottom->GetGPUVirtualAddress();
  }
  const auto bytes = std::as_bytes(std::span{instances.data(), scene.instance_count});
  scene.instances = RayBuffer(pages, device, bytes.size(), true, D3D12_RESOURCE_STATE_GENERIC_READ);
  UploadRayBytes(*scene.instances.Get(), bytes);
}
inline PendingRayScene BuildNativeRayScene(GpuPages &pages, ID3D12Device5 &device,
                                           std::span<const RayTriangle> triangles,
                                           std::span<const std::uint8_t> opacity_masks = {},
                                           const NativeRayScene *source = nullptr,
                                           bool updatable = false, bool allow_compaction = false,
                                           std::span<const RayInstanceTransform> transforms = {}) {
  if (!IsRaySceneValid(triangles))
    throw std::invalid_argument("ray scene requires one to eight finite nondegenerate triangles");
  if (!opacity_masks.empty() && !IsRayOpacitySceneValid(triangles, opacity_masks))
    throw std::invalid_argument("invalid bounded opacity masks");
#if !NEXORA_ENABLE_D3D12_OPACITY_MICROMAPS
  if (!opacity_masks.empty())
    throw std::invalid_argument("opacity micromaps were not compiled in");
#endif
  if (source && (!source->updatable || source->opacity_micromaps || !opacity_masks.empty() ||
                 source->triangle_count != triangles.size() || !source->bottom || !source->top))
    throw std::invalid_argument("ray refit requires an ordinary same-topology source scene");
  if (source) {
    updatable = source->updatable;
    allow_compaction = source->allow_compaction;
  }
  if (updatable && !opacity_masks.empty())
    throw std::invalid_argument("ordinary refit cannot update OMM scenes");
  if (allow_compaction && (!updatable || !opacity_masks.empty()))
    throw std::invalid_argument("compaction requires an admitted updatable ordinary scene");
  PendingRayScene result;
  result.scene.updatable = updatable;
  result.scene.allow_compaction = allow_compaction;
  result.scene.triangle_count = static_cast<std::uint32_t>(triangles.size());
  if (source) {
    result.scene.instance_count = source->instance_count;
    result.scene.transforms = source->transforms;
  } else if (!transforms.empty()) {
    if (transforms.size() > RayMaximumInstances)
      throw std::invalid_argument("too many bounded ray instances");
    result.scene.instance_count = static_cast<std::uint32_t>(transforms.size());
    std::copy(transforms.begin(), transforms.end(), result.scene.transforms.begin());
  }
  if (!IsRayInstanceSetValid(triangles.size(), RayTransforms(result.scene)))
    throw std::invalid_argument("ray instances exceed bounded triangle or transform limits");
  result.scene.geometry_min.fill(std::numeric_limits<float>::infinity());
  result.scene.geometry_max.fill(-std::numeric_limits<float>::infinity());
  for (const auto &triangle : triangles)
    for (std::size_t vertex = 0; vertex < 3; ++vertex)
      for (std::size_t axis = 0; axis < 3; ++axis) {
        const float value = triangle.vertices[vertex * 3 + axis];
        result.scene.geometry_min[axis] = std::min(result.scene.geometry_min[axis], value);
        result.scene.geometry_max[axis] = std::max(result.scene.geometry_max[axis], value);
      }
  for (const auto &transform : RayTransforms(result.scene))
    ValidateRayInstanceBounds(result.scene, transform);
  if (source)
    result.source = *source;
  result.scene.vertices =
      RayBuffer(pages, device, triangles.size_bytes(), true, D3D12_RESOURCE_STATE_GENERIC_READ);
  UploadRayBytes(*result.scene.vertices.Get(), std::as_bytes(triangles));
  D3D12_RAYTRACING_GEOMETRY_DESC geometry{};
  geometry.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
  geometry.Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;
  geometry.Triangles.VertexBuffer = {result.scene.vertices->GetGPUVirtualAddress(),
                                     3 * sizeof(float)};
  geometry.Triangles.VertexCount = static_cast<UINT>(triangles.size() * 3);
  geometry.Triangles.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT;
  geometry.Triangles.IndexFormat = DXGI_FORMAT_UNKNOWN;
#if NEXORA_ENABLE_D3D12_OPACITY_MICROMAPS
  const auto triangle_description = geometry.Triangles;
  D3D12_RAYTRACING_GEOMETRY_OMM_LINKAGE_DESC linkage{};
  D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS opacity{};
  D3D12_RAYTRACING_OPACITY_MICROMAP_HISTOGRAM_ENTRY histogram{};
  D3D12_RAYTRACING_OPACITY_MICROMAP_ARRAY_DESC opacity_description{};
  if (!opacity_masks.empty()) {
    result.scene.opacity_micromaps = true;
    std::array<std::uint32_t, 32> input{}; // The API requires a128-byte aligned base.
    std::array<D3D12_RAYTRACING_OPACITY_MICROMAP_DESC, RayMaximumTriangles> descriptors{};
    std::array<std::uint32_t, RayMaximumTriangles> indices{};
    for (std::size_t i = 0; i < opacity_masks.size(); ++i) {
      input[i] = opacity_masks[i];
      descriptors[i] = {static_cast<UINT>(i * sizeof(std::uint32_t)), 1,
                        D3D12_RAYTRACING_OPACITY_MICROMAP_FORMAT_OC1_2_STATE};
      indices[i] = static_cast<UINT>(i);
    }
    result.scene.opacity_input =
        RayBuffer(pages, device, sizeof(input), true, D3D12_RESOURCE_STATE_GENERIC_READ);
    result.scene.opacity_descriptors =
        RayBuffer(pages, device, sizeof(descriptors), true, D3D12_RESOURCE_STATE_GENERIC_READ);
    result.scene.opacity_indices =
        RayBuffer(pages, device, sizeof(indices), true, D3D12_RESOURCE_STATE_GENERIC_READ);
    UploadRayBytes(*result.scene.opacity_input.Get(), std::as_bytes(std::span{input}));
    UploadRayBytes(*result.scene.opacity_descriptors.Get(), std::as_bytes(std::span{descriptors}));
    UploadRayBytes(*result.scene.opacity_indices.Get(), std::as_bytes(std::span{indices}));
    histogram = {static_cast<UINT>(opacity_masks.size()), 1,
                 D3D12_RAYTRACING_OPACITY_MICROMAP_FORMAT_OC1_2_STATE};
    opacity_description = {1,
                           &histogram,
                           result.scene.opacity_input->GetGPUVirtualAddress(),
                           {result.scene.opacity_descriptors->GetGPUVirtualAddress(),
                            sizeof(D3D12_RAYTRACING_OPACITY_MICROMAP_DESC)}};
    opacity.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_OPACITY_MICROMAP_ARRAY;
    opacity.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
    opacity.NumDescs = 1;
    opacity.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
    opacity.pOpacityMicromapArrayDesc = &opacity_description;
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO size{};
    device.GetRaytracingAccelerationStructurePrebuildInfo(&opacity, &size);
    ValidateRayPrebuild(size, "OMM");
    result.scene.opacity_array = RayBuffer(pages, device, size.ResultDataMaxSizeInBytes, false,
                                           D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);
    result.opacity_scratch = RayScratchBuffer(pages, device, size.ScratchDataSizeInBytes);
    linkage = {{result.scene.opacity_indices->GetGPUVirtualAddress(), sizeof(std::uint32_t)},
               DXGI_FORMAT_R32_UINT,
               0,
               result.scene.opacity_array->GetGPUVirtualAddress()};
    geometry.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_OMM_TRIANGLES;
    geometry.OmmTriangles = {&triangle_description, &linkage};
  }
#endif
  D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS bottom{};
  bottom.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
  bottom.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
  if (updatable)
    bottom.Flags |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_UPDATE;
  if (allow_compaction)
    bottom.Flags |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_COMPACTION;
  bottom.NumDescs = 1;
  bottom.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
  bottom.pGeometryDescs = &geometry;
  D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO bottom_size{};
  device.GetRaytracingAccelerationStructurePrebuildInfo(&bottom, &bottom_size);
  ValidateRayPrebuild(bottom_size, "BLAS", updatable);
  result.scene.bottom = RayBuffer(pages, device, bottom_size.ResultDataMaxSizeInBytes, false,
                                  D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);
  result.bottom_scratch = RayScratchBuffer(pages, device,
                                           source ? bottom_size.UpdateScratchDataSizeInBytes
                                                  : bottom_size.ScratchDataSizeInBytes);
  UploadRayInstances(pages, device, result.scene);
  D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS top{};
  top.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
  top.Flags = bottom.Flags;
  top.NumDescs = result.scene.instance_count;
  top.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
  top.InstanceDescs = result.scene.instances->GetGPUVirtualAddress();
  D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO top_size{};
  device.GetRaytracingAccelerationStructurePrebuildInfo(&top, &top_size);
  ValidateRayPrebuild(top_size, "TLAS", updatable);
  result.scene.top = RayBuffer(pages, device, top_size.ResultDataMaxSizeInBytes, false,
                               D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);
  result.top_scratch = RayScratchBuffer(pages, device,
                                        source ? top_size.UpdateScratchDataSizeInBytes
                                               : top_size.ScratchDataSizeInBytes);
  if (source) {
    bottom.Flags |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PERFORM_UPDATE;
    top.Flags |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PERFORM_UPDATE;
  }
  BeginRaySceneCommands(device, result);
#if NEXORA_ENABLE_D3D12_OPACITY_MICROMAPS
  if (result.scene.opacity_micromaps) {
    const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC build{
        result.scene.opacity_array->GetGPUVirtualAddress(), opacity, 0,
        RayScratchAddress(result.opacity_scratch)};
    result.commands->BuildRaytracingAccelerationStructure(&build, 0, nullptr);
    D3D12_RESOURCE_BARRIER dependency{};
    dependency.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    dependency.UAV.pResource = result.scene.opacity_array.Get();
    result.commands->ResourceBarrier(1, &dependency);
  }
#endif
  const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC bottom_build{
      result.scene.bottom->GetGPUVirtualAddress(), bottom,
      source ? source->bottom->GetGPUVirtualAddress() : 0,
      RayScratchAddress(result.bottom_scratch)};
  result.commands->BuildRaytracingAccelerationStructure(&bottom_build, 0, nullptr);
  D3D12_RESOURCE_BARRIER barrier{};
  barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
  barrier.UAV.pResource = result.scene.bottom.Get();
  result.commands->ResourceBarrier(1, &barrier);
  const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC top_build{
      result.scene.top->GetGPUVirtualAddress(), top,
      source ? source->top->GetGPUVirtualAddress() : 0, RayScratchAddress(result.top_scratch)};
  result.commands->BuildRaytracingAccelerationStructure(&top_build, 0, nullptr);
  barrier.UAV.pResource = result.scene.top.Get();
  result.commands->ResourceBarrier(1, &barrier);
  return result;
}
inline PendingRayScene RefitNativeRayTransforms(GpuPages &pages, ID3D12Device5 &device,
                                                const NativeRayScene &source,
                                                std::span<const RayInstanceTransform> transforms) {
  if (!source.updatable || source.opacity_micromaps || !source.bottom || !source.top)
    throw std::invalid_argument("instance transforms require an ordinary updatable source scene");
  if (transforms.size() != source.instance_count ||
      !IsRayInstanceSetValid(source.triangle_count, transforms))
    throw std::invalid_argument("ray transform update must preserve the bounded instance count");
  for (const auto &transform : transforms)
    ValidateRayInstanceBounds(source, transform);
  PendingRayScene pending;
  pending.source = source;
  pending.scene = source; // Keep the existing BLAS and object-space vertex storage.
  std::copy(transforms.begin(), transforms.end(), pending.scene.transforms.begin());
  UploadRayInstances(pages, device, pending.scene);
  D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs{};
  inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
  inputs.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE |
                 D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_UPDATE;
  if (source.allow_compaction)
    inputs.Flags |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_COMPACTION;
  inputs.NumDescs = pending.scene.instance_count;
  inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
  inputs.InstanceDescs = pending.scene.instances->GetGPUVirtualAddress();
  D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO size{};
  device.GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &size);
  ValidateRayPrebuild(size, "instance transform TLAS", true);
  pending.scene.top = RayBuffer(pages, device, size.ResultDataMaxSizeInBytes, false,
                                D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);
  pending.top_scratch = RayScratchBuffer(pages, device, size.UpdateScratchDataSizeInBytes);
  BeginRaySceneCommands(device, pending);
  inputs.Flags |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PERFORM_UPDATE;
  const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC update{
      pending.scene.top->GetGPUVirtualAddress(), inputs, source.top->GetGPUVirtualAddress(),
      RayScratchAddress(pending.top_scratch)};
  pending.commands->BuildRaytracingAccelerationStructure(&update, 0, nullptr);
  D3D12_RESOURCE_BARRIER barrier{};
  barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
  barrier.UAV.pResource = pending.scene.top.Get();
  pending.commands->ResourceBarrier(1, &barrier);
  return pending;
}
struct NativeRayProgram final {
  RayTracingMode mode{};
  ComPtr<ID3D12RootSignature> root;
  RayResource table;
  ComPtr<ID3D12StateObject> state;
  ComPtr<ID3D12PipelineState> compute;
};
inline NativeRayProgram CreateNativeRayProgram(GpuPages &pages, ID3D12Device5 &device,
                                               RayTracingMode mode,
                                               std::span<const std::byte> code) {
  NativeRayProgram result;
  result.mode = mode;
  std::array<D3D12_ROOT_PARAMETER, 3> parameters{};
  for (UINT index = 0; index < 2; ++index) {
    parameters[index].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    parameters[index].Descriptor.ShaderRegister = index;
    parameters[index].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
  }
  parameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
  parameters[2].Descriptor.ShaderRegister = 1;
  parameters[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
  const D3D12_ROOT_SIGNATURE_DESC root{3, parameters.data(), 0, nullptr,
                                       D3D12_ROOT_SIGNATURE_FLAG_NONE};
  ComPtr<ID3DBlob> serialized, errors;
  CheckRay(D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1, &serialized, &errors),
           "Serialize ray root");
  CheckRay(device.CreateRootSignature(0, serialized->GetBufferPointer(),
                                      serialized->GetBufferSize(), IID_PPV_ARGS(&result.root)),
           "Create ray root");
  if (mode == RayTracingMode::InlineQuery) {
    D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline{};
    pipeline.pRootSignature = result.root.Get();
    pipeline.CS = {code.data(), code.size()};
    CheckRay(device.CreateComputePipelineState(&pipeline, IID_PPV_ARGS(&result.compute)),
             "Create inline ray pipeline");
    return result;
  }
  const D3D12_EXPORT_DESC exports[]{{L"rayGeneration", nullptr, D3D12_EXPORT_FLAG_NONE},
                                    {L"rayMiss", nullptr, D3D12_EXPORT_FLAG_NONE},
                                    {L"rayClosest", nullptr, D3D12_EXPORT_FLAG_NONE}};
  const D3D12_DXIL_LIBRARY_DESC library{{code.data(), code.size()}, 3, exports};
  D3D12_HIT_GROUP_DESC group{};
  group.HitGroupExport = L"NexoraTriangleHitGroup";
  group.Type = D3D12_HIT_GROUP_TYPE_TRIANGLES;
  group.ClosestHitShaderImport = L"rayClosest";
  const D3D12_RAYTRACING_SHADER_CONFIG shader{sizeof(RayHit), 2 * sizeof(float)};
  const D3D12_GLOBAL_ROOT_SIGNATURE signature{result.root.Get()};
  const D3D12_RAYTRACING_PIPELINE_CONFIG pipeline{1};
  D3D12_STATE_SUBOBJECT objects[]{
      {D3D12_STATE_SUBOBJECT_TYPE_DXIL_LIBRARY, &library},
      {D3D12_STATE_SUBOBJECT_TYPE_HIT_GROUP, &group},
      {D3D12_STATE_SUBOBJECT_TYPE_RAYTRACING_SHADER_CONFIG, &shader},
      {D3D12_STATE_SUBOBJECT_TYPE_GLOBAL_ROOT_SIGNATURE, &signature},
      {D3D12_STATE_SUBOBJECT_TYPE_RAYTRACING_PIPELINE_CONFIG, &pipeline}};
#if NEXORA_ENABLE_D3D12_OPACITY_MICROMAPS
  const D3D12_RAYTRACING_PIPELINE_CONFIG1 opacity_pipeline{
      1, D3D12_RAYTRACING_PIPELINE_FLAG_ALLOW_OPACITY_MICROMAPS};
  if (mode == RayTracingMode::ReorderedOpacityPipeline)
    objects[4] = {D3D12_STATE_SUBOBJECT_TYPE_RAYTRACING_PIPELINE_CONFIG1, &opacity_pipeline};
#endif
  const D3D12_STATE_OBJECT_DESC description{D3D12_STATE_OBJECT_TYPE_RAYTRACING_PIPELINE,
                                            static_cast<UINT>(std::size(objects)), objects};
  CheckRay(device.CreateStateObject(&description, IID_PPV_ARGS(&result.state)),
           "Create ray state object");
  ComPtr<ID3D12StateObjectProperties> properties;
  CheckRay(result.state.As(&properties), "Query ray identifiers");
  std::array<std::byte, 192> records{};
  const wchar_t *names[]{L"rayGeneration", L"rayMiss", L"NexoraTriangleHitGroup"};
  for (std::size_t index = 0; index < 3; ++index) {
    const auto *identifier = properties->GetShaderIdentifier(names[index]);
    if (!identifier)
      throw std::invalid_argument("ray library lacks required shader-table export");
    std::memcpy(records.data() + index * 64, identifier, D3D12_SHADER_IDENTIFIER_SIZE_IN_BYTES);
  }
  result.table = RayBuffer(pages, device, records.size(), true, D3D12_RESOURCE_STATE_GENERIC_READ);
  UploadRayBytes(*result.table.Get(), records);
  return result;
}
inline void RecordNativeRays(ID3D12GraphicsCommandList4 &commands, const NativeRayProgram &program,
                             const NativeRayScene &scene, ID3D12Resource &input,
                             ID3D12Resource &output, UINT count) {
  commands.SetComputeRootSignature(program.root.Get());
  commands.SetComputeRootShaderResourceView(0, scene.top->GetGPUVirtualAddress());
  commands.SetComputeRootShaderResourceView(1, input.GetGPUVirtualAddress());
  commands.SetComputeRootUnorderedAccessView(2, output.GetGPUVirtualAddress());
  if (program.mode == RayTracingMode::InlineQuery) {
    commands.SetPipelineState(program.compute.Get());
    commands.Dispatch(count, 1, 1);
    return;
  }
  commands.SetPipelineState1(program.state.Get());
  const auto address = program.table->GetGPUVirtualAddress();
  D3D12_DISPATCH_RAYS_DESC description{};
  description.RayGenerationShaderRecord = {address, D3D12_SHADER_IDENTIFIER_SIZE_IN_BYTES};
  description.MissShaderTable = {address + 64, 64, 64};
  description.HitGroupTable = {address + 128, 64, 64};
  description.Width = count;
  description.Height = description.Depth = 1;
  commands.DispatchRays(&description);
}
} // namespace nexora::rhi::detail
#else
#define NEXORA_D3D12_RAY_TRACING 0
#endif
