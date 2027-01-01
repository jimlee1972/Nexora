#include "ComputeReferenceArtifact.h"
#include "EnvironmentValue.h"
#include "GpuMemory.h"
#include "Nexora/RHI/PoseAdditiveABI.inc"
#include "Nexora/RHI/PoseBlendABI.h"
#include "Nexora/RHI/PosePaletteABI.h"
#include "Nexora/RHI/PoseSamplingABI.h"
#include "Nexora/RHI/SkinningABI.h"
#include "OwnedCommandQueue.h"
#if !defined(_WIN32)
#error "D3D12Device.cpp is only built on Windows"
#endif

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN

#include "Nexora/RHI/Capabilities.h"
#include "Nexora/RHI/Device.h"
#include "Nexora/RHI/DxilArtifact.h"

#include "D3D12CapabilityMapping.h"

#include <d3d12.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <windows.h>
#include <wrl/client.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <limits>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "D3D12AdapterSelection.h"
#include "D3D12PreviewRuntime.h"
#if NEXORA_ENABLE_D3D12_SER
#include "SerArtifactIdentity.h"
#endif
#if NEXORA_ENABLE_D3D12_PREVIEW
#include "ModernShaderArtifactIdentity.h"
#endif

#include "D3D12ShadingRateImage.h"

#include "D3D12EnhancedBarriers.h"
#include "D3D12MeshPipeline.h"
#include "D3D12RayCompaction.h"
#include "D3D12RayTracing.h"
#include "D3D12SamplerFeedback.h"
#if NEXORA_HAS_PINNED_FEEDBACK_ARTIFACTS
#include "SamplerFeedbackArtifactIdentity.h"
#endif
#include "D3D12WorkGraphs.h"
#if NEXORA_HAS_PINNED_RAY_ARTIFACTS
#include "RayArtifactIdentity.h"
#endif

namespace nexora::rhi {
namespace {
using Microsoft::WRL::ComPtr;

// Failure to query an optional feature leaves it Unknown, not Unsupported. In particular an old
// SDK/runtime must not turn missing declarations or E_INVALIDARG into a hardware diagnosis.
GraphicsDeviceCapabilities QueryCapabilities(ID3D12Device &device, IDXGIAdapter1 &adapter) {
  GraphicsDeviceCapabilities result;
  result.backend = Backend::Direct3D12;
  DXGI_ADAPTER_DESC1 identity{};
  if (SUCCEEDED(adapter.GetDesc1(&identity))) {
    result.software_device = detail::IsD3D12SoftwareAdapter(identity);
    result.vendor_id = identity.VendorId;
    result.device_id = identity.DeviceId;
  }
  LARGE_INTEGER driver{};
  if (SUCCEEDED(adapter.CheckInterfaceSupport(__uuidof(IDXGIDevice), &driver)))
    result.driver_version = static_cast<std::uint64_t>(driver.QuadPart);
  const auto report = [&result](GraphicsFeature feature, FeatureVersion tier, bool enabled = false,
                                bool implemented = false) {
    result.features[static_cast<std::size_t>(feature)] = {
        tier == FeatureVersion{} ? CapabilitySupport::Unsupported : CapabilitySupport::Supported,
        tier, enabled, implemented};
  };
  const auto report_native_tier = [&report](GraphicsFeature feature, std::uint32_t native_tier) {
    if (const auto tier = detail::DecodeD3D12Tier(feature, native_tier))
      report(feature, *tier);
  };
  report(GraphicsFeature::Compute, {1, 0}, true, true);
  report(GraphicsFeature::IndirectDraw, {1, 0}, true, true);
  // Creation requires feature level 11_0, which provides hull/domain hardware support.
  report(GraphicsFeature::Tessellation, {1, 0}, true, true);
  report(GraphicsFeature::ParallelCommandRecording, {1, 0});
  result.independent_compute_recording = true;
  result.independent_graphics_recording = true;
  result.shared_buffer_read_recording = true;

  // Numeric query values allow older SDK builds to query a newer runtime without referencing
  // newer compiler enums. Retry lower known models when the runtime rejects a newer query.
  constexpr unsigned shader_models[]{0x6a, 0x69, 0x68, 0x67, 0x66, 0x65,
                                     0x64, 0x63, 0x62, 0x61, 0x60, 0x51};
  for (const auto requested : shader_models) {
    D3D12_FEATURE_DATA_SHADER_MODEL model{static_cast<D3D_SHADER_MODEL>(requested)};
    if (SUCCEEDED(device.CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &model, sizeof(model)))) {
      const auto actual = static_cast<unsigned>(model.HighestShaderModel);
      if (actual >= 0x51 && actual <= requested) {
        result.dxil_shader_model_support =
            actual >= 0x60 ? CapabilitySupport::Supported : CapabilitySupport::Unsupported;
        if (actual >= 0x60)
          result.highest_dxil_shader_model = {static_cast<std::uint16_t>(actual >> 4U),
                                              static_cast<std::uint16_t>(actual & 0xfU)};
      }
      break;
    }
  }
#if defined(__ID3D12Device5_INTERFACE_DEFINED__)
  D3D12_FEATURE_DATA_D3D12_OPTIONS5 options5{};
  if (SUCCEEDED(
          device.CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &options5, sizeof(options5)))) {
    report_native_tier(GraphicsFeature::RayTracing,
                       static_cast<std::uint32_t>(options5.RaytracingTier));
  }
#endif
#if defined(__ID3D12GraphicsCommandList5_INTERFACE_DEFINED__)
  D3D12_FEATURE_DATA_D3D12_OPTIONS6 options6{};
  if (SUCCEEDED(
          device.CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS6, &options6, sizeof(options6)))) {
    report_native_tier(GraphicsFeature::VariableRateShading,
                       static_cast<std::uint32_t>(options6.VariableShadingRateTier));
    const auto tile = options6.ShadingRateImageTileSize;
    if (options6.VariableShadingRateTier == D3D12_VARIABLE_SHADING_RATE_TIER_2 && tile >= 8 &&
        tile <= 32 && !(tile & (tile - 1)))
      result.shading_rate_image_tile_size = tile;
  }
#endif
#if defined(__ID3D12GraphicsCommandList6_INTERFACE_DEFINED__)
  D3D12_FEATURE_DATA_D3D12_OPTIONS7 options7{};
  if (SUCCEEDED(
          device.CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS7, &options7, sizeof(options7)))) {
    report_native_tier(GraphicsFeature::MeshShader,
                       static_cast<std::uint32_t>(options7.MeshShaderTier));
    report_native_tier(GraphicsFeature::SamplerFeedback,
                       static_cast<std::uint32_t>(options7.SamplerFeedbackTier));
  }
#endif
#if defined(__ID3D12GraphicsCommandList7_INTERFACE_DEFINED__)
  D3D12_FEATURE_DATA_D3D12_OPTIONS12 options12{};
  if (SUCCEEDED(
          device.CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS12, &options12, sizeof(options12))))
    report(GraphicsFeature::EnhancedBarriers,
           options12.EnhancedBarriersSupported ? FeatureVersion{1, 0} : FeatureVersion{});
#endif
#if defined(__ID3D12GraphicsCommandList10_INTERFACE_DEFINED__)
  D3D12_FEATURE_DATA_D3D12_OPTIONS21 options21{};
  if (SUCCEEDED(device.CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS21, &options21,
                                           sizeof(options21)))) {
    report_native_tier(GraphicsFeature::WorkGraphs,
                       static_cast<std::uint32_t>(options21.WorkGraphsTier));
  }
#endif
#if NEXORA_ENABLE_D3D12_PREVIEW
  D3D12_FEATURE_DATA_D3D12_OPTIONS22 options22{};
  if (SUCCEEDED(device.CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS22, &options22,
                                           sizeof(options22)))) {
    result.actual_shader_reordering_support = options22.ShaderExecutionReorderingActuallyReorders
                                                  ? CapabilitySupport::Supported
                                                  : CapabilitySupport::Unsupported;
    const auto &ray = result.features[static_cast<std::size_t>(GraphicsFeature::RayTracing)];
    // Published HLSL SER Device Support requires both SM6.9 and raytracing. The optimization
    // query can be false on conforming implementations, including the pinned WARP package.
    if (result.dxil_shader_model_support != CapabilitySupport::Unknown &&
        ray.support != CapabilitySupport::Unknown)
      report(GraphicsFeature::ShaderExecutionReordering,
             result.highest_dxil_shader_model >= FeatureVersion{6, 9} &&
                     ray.support == CapabilitySupport::Supported
                 ? FeatureVersion{1, 0}
                 : FeatureVersion{});
  }
#endif
  // Ray-tracing tier or SM 6.9 alone does not prove an implemented/enabled SER path.
  return result;
}

[[noreturn]] void ThrowHResult(HRESULT result, const char *operation) {
  const auto message = std::string(operation) + " failed with HRESULT " +
                       std::to_string(static_cast<unsigned long>(result));
  if (result == DXGI_ERROR_DEVICE_REMOVED || result == DXGI_ERROR_DEVICE_RESET ||
      result == DXGI_ERROR_DEVICE_HUNG)
    throw DeviceLostError(message);
  throw std::runtime_error(message);
}

void Check(HRESULT result, const char *operation) {
  if (FAILED(result))
    ThrowHResult(result, operation);
}

#if NEXORA_D3D12_VRS_IMAGE
std::uint64_t Key(ShadingRateImageHandle handle) {
  return (static_cast<std::uint64_t>(handle.generation) << 32U) | handle.index;
}
#endif

std::uint64_t Key(TextureHandle handle) {
  return (static_cast<std::uint64_t>(handle.generation) << 32U) | handle.index;
}

std::uint64_t Key(PipelineHandle handle) {
  return (static_cast<std::uint64_t>(handle.generation) << 32U) | handle.index;
}

#if NEXORA_D3D12_WORK_GRAPHS
std::uint64_t Key(WorkGraphHandle handle) {
  return (static_cast<std::uint64_t>(handle.generation) << 32U) | handle.index;
}
#endif

#if NEXORA_D3D12_RAY_TRACING
std::uint64_t Key(RaySceneHandle handle) {
  return (static_cast<std::uint64_t>(handle.generation) << 32U) | handle.index;
}
std::uint64_t Key(RayProgramHandle handle) {
  return (static_cast<std::uint64_t>(handle.generation) << 32U) | handle.index;
}
#endif

#if NEXORA_D3D12_SAMPLER_FEEDBACK
std::uint64_t Key(SamplerFeedbackProgramHandle handle) {
  return (static_cast<std::uint64_t>(handle.generation) << 32U) | handle.index;
}
#endif
std::uint64_t Key(BufferHandle handle) {
  return (static_cast<std::uint64_t>(handle.generation) << 32U) | handle.index;
}

DXGI_FORMAT ToFormat(TextureFormat format) {
  switch (format) {
  case TextureFormat::Rgba8Unorm:
    return DXGI_FORMAT_R8G8B8A8_UNORM;
  case TextureFormat::Bgra8Unorm:
    return DXGI_FORMAT_B8G8R8A8_UNORM;
  case TextureFormat::Depth32Float:
    return DXGI_FORMAT_D32_FLOAT;
  case TextureFormat::Rgba16Float:
    return DXGI_FORMAT_R16G16B16A16_FLOAT;
  }
  throw std::invalid_argument("unsupported D3D12 texture format");
}

D3D12_RESOURCE_STATES ToState(ResourceState state) {
  switch (state) {
  case ResourceState::Undefined:
    return D3D12_RESOURCE_STATE_COMMON;
  case ResourceState::CopySource:
    return D3D12_RESOURCE_STATE_COPY_SOURCE;
  case ResourceState::CopyDestination:
    return D3D12_RESOURCE_STATE_COPY_DEST;
  case ResourceState::ShaderRead:
    return D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE |
           D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
  case ResourceState::RenderTarget:
    return D3D12_RESOURCE_STATE_RENDER_TARGET;
  case ResourceState::Present:
    return D3D12_RESOURCE_STATE_PRESENT;
  }
  throw std::invalid_argument("unsupported D3D12 resource state");
}

ComPtr<ID3DBlob> CompileShader(const char *source, const char *entry, const char *profile) {
  ComPtr<ID3DBlob> bytecode;
  ComPtr<ID3DBlob> errors;
  constexpr UINT flags = D3DCOMPILE_ENABLE_STRICTNESS;
  const auto result = D3DCompile(source, std::strlen(source), "NexoraTriangle.hlsl", nullptr,
                                 nullptr, entry, profile, flags, 0, &bytecode, &errors);
  if (FAILED(result)) {
    const auto *message =
        errors ? static_cast<const char *>(errors->GetBufferPointer()) : "unknown shader error";
    throw std::runtime_error(std::string("D3DCompile failed: ") + message);
  }
  return bytecode;
}

ComPtr<ID3DBlob> LoadShaderArtifact(const char *environment_name, ShaderStage stage,
                                    bool mip = false) {
  const auto path = detail::EnvironmentValue(environment_name);
  if (path.empty())
    return {};
  ComPtr<ID3DBlob> bytecode;
  auto file = std::filesystem::path(path);
  if (mip)
    file.replace_filename("MipSample.dxil");
  Check(D3DReadFileToBlob(file.c_str(), &bytecode), "D3DReadFileToBlob");
  if (!bytecode || bytecode->GetBufferSize() < 4 ||
      std::memcmp(bytecode->GetBufferPointer(), "DXBC", 4) != 0)
    throw std::runtime_error(std::string("DXIL artifact is not a valid DXBC container: ") + path);
  (void)RequireDxilArtifact(
      {static_cast<const std::byte *>(bytecode->GetBufferPointer()), bytecode->GetBufferSize()},
      stage);
  return bytecode;
}

constexpr char kTriangleShader[] = R"(
cbuffer FrameConstants : register(b0) {
  float4x4 transform;
};
struct VertexOutput {
  float4 position : SV_Position;
  float3 color : COLOR0;
};
VertexOutput vsMain(uint id : SV_VertexID) {
  const float2 positions[3] = {
    float2(0.0, -0.5), float2(0.5, 0.5), float2(-0.5, 0.5)
  };
  const float3 colors[3] = {
    float3(1.0, 0.0, 0.0), float3(0.0, 1.0, 0.0), float3(0.0, 0.0, 1.0)
  };
  VertexOutput output;
  output.position = mul(transform, float4(positions[id], 0.0, 1.0));
  output.color = colors[id];
  return output;
}
Texture2D<float4> mipImage:register(t1);
SamplerState mipSampler:register(s0);
float4 mipMain(VertexOutput input):SV_Target {return mipImage.Sample(mipSampler,input.color.xy);}
float4 psMain(VertexOutput input) : SV_Target {
  return float4(input.color, 1.0);
}
)";

class D3D12Device;

class D3D12CommandList final : public CommandList {
public:
  D3D12CommandList(D3D12Device &device, QueueType queue);
  ~D3D12CommandList() override = default;

  void Transition(const Barrier &barrier) override;
  void TransitionBuffer(const BufferBarrier &barrier) override;
  void CopyBuffer(BufferHandle, std::uint64_t, BufferHandle, std::uint64_t, std::uint64_t) override;
  void BeginRendering(const RenderingInfo &info) override;
  void BindPipeline(PipelineHandle pipeline) override;
  void BindTexture(std::uint32_t, TextureHandle) override;
  bool needs_mips_{}, bound_mips_{};
  void BindStorageBuffer(std::uint32_t binding, BufferHandle buffer) override;
#if NEXORA_D3D12_VRS_IMAGE
  void BindShadingRateImage(ShadingRateImageHandle image) override;
#endif
  void BindIndirectBuffer(BufferHandle buffer, std::uint64_t offset, std::uint32_t stride) override;
  void Draw(std::uint32_t vertex_count, std::uint32_t instance_count) override;
  void Dispatch(std::uint32_t group_count_x, std::uint32_t group_count_y,
                std::uint32_t group_count_z) override;
  void DrawIndirect(std::uint32_t draw_count) override;
  void DispatchMesh(std::uint32_t x, std::uint32_t y, std::uint32_t z) override;
#if NEXORA_D3D12_WORK_GRAPHS
  void BindWorkGraph(WorkGraphHandle graph) override;
  void DispatchWorkGraph(WorkGraphInput input) override;
#endif
  [[nodiscard]] std::uint64_t WorkGraphDispatches() const noexcept {
#if NEXORA_D3D12_WORK_GRAPHS
    return work_graph_dispatches_;
#else
    return 0;
#endif
  }
#if NEXORA_D3D12_RAY_TRACING
  void TraceRays(RayProgramHandle, RaySceneHandle, BufferHandle, BufferHandle,
                 std::uint32_t) override;
#endif
#if NEXORA_D3D12_SAMPLER_FEEDBACK
  void DispatchSamplerFeedback(SamplerFeedbackProgramHandle, BufferHandle, BufferHandle,
                               std::uint32_t) override;
#endif
  void EndRendering() override;

  [[nodiscard]] bool IsClosed() const noexcept { return !rendering_; }
  [[nodiscard]] bool IsSubmitted() const noexcept { return submitted_; }
  [[nodiscard]] bool BelongsTo(const D3D12Device &device) const noexcept {
    return &device_ == &device;
  }
  [[nodiscard]] std::uint64_t Barriers() const noexcept { return barriers_; }
  [[nodiscard]] std::uint64_t DrawCalls() const noexcept { return draws_; }
  [[nodiscard]] std::uint64_t Dispatches() const noexcept { return dispatches_; }
  [[nodiscard]] std::uint64_t IndirectDraws() const noexcept { return indirect_draws_; }
  void MarkSubmitted() noexcept {
    submitted_ = true;
    memory_pin_.reset();
  }
  void Close();

private:
  friend class D3D12Device;
  std::shared_ptr<int> memory_pin_;
  struct BufferSnapshot final {
    BufferHandle handle;
    std::uint64_t revision{};
    D3D12_RESOURCE_STATES state{};
    bool upload_pending{};
    bool writes{};
  };
  ID3D12Resource *PrepareBuffer(BufferHandle buffer, D3D12_RESOURCE_STATES state);
  struct TextureSnapshot final {
    TextureHandle handle;
    std::uint64_t revision;
    ResourceState state;
    TextureFormat format;
    std::uint32_t width;
    std::uint32_t height;
    Microsoft::WRL::ComPtr<ID3D12Resource> resource;
    D3D12_CPU_DESCRIPTOR_HANDLE rtv;
    bool placed;
    std::uint64_t order{};
  };
  TextureSnapshot &SnapshotTexture(TextureHandle texture);
  D3D12Device &device_;
  QueueType queue_type_{QueueType::Graphics};
  bool native_compute_{};
  std::uint64_t timestamp_frequency_{};
  std::chrono::steady_clock::time_point submitted_at_{};
  std::unordered_map<std::uint64_t, TextureSnapshot> texture_snapshots_;
  TextureHandle render_target_{};
  std::unordered_map<std::uint64_t, BufferSnapshot> buffer_snapshots_;
  std::optional<double> GpuMilliseconds(std::chrono::steady_clock::time_point submitted,
                                        double &start) const noexcept;
#if NEXORA_D3D12_WORK_GRAPHS
  struct WorkGraphSnapshot final {
    WorkGraphHandle handle;
    detail::NativeWorkGraph program;
  };
  // These references retire after every native command-list interface, even on abandonment.
  std::array<WorkGraphSnapshot, detail::WorkGraphListCapacity> work_graph_snapshots_{};
  std::array<detail::GpuPages::Lease, detail::WorkGraphListCapacity> graph_charges_{};
  std::array<Microsoft::WRL::ComPtr<ID3D12Resource>, detail::WorkGraphListCapacity>
      work_graph_backing_{};
  std::size_t work_graph_snapshot_count_{};
  std::size_t bound_work_graph_{}; // One-based private snapshot index, zero is unbound.
  std::uint64_t work_graph_dispatches_{};
#endif
#if NEXORA_D3D12_RAY_TRACING
  struct RaySnapshot final {
    RayProgramHandle program_handle;
    RaySceneHandle scene_handle;
    detail::NativeRayProgram program;
    detail::NativeRayScene scene;
  };
  std::array<RaySnapshot, RayMaximumDispatchesPerList> ray_snapshots_{};
  std::size_t ray_snapshot_count_{};
  std::uint64_t ray_dispatches_{}, inline_ray_dispatches_{}, ser_ray_dispatches_{},
      opacity_ray_dispatches_{};
#endif
#if NEXORA_D3D12_SAMPLER_FEEDBACK
  struct FeedbackSnapshot final {
    SamplerFeedbackProgramHandle handle;
    detail::NativeFeedbackProgram program;
    detail::NativeFeedbackContext context;
  };
  std::array<FeedbackSnapshot, SamplerFeedbackMaximumDispatchesPerList> feedback_snapshots_{};
  std::size_t feedback_snapshot_count_{};
#endif
#if NEXORA_D3D12_VRS_IMAGE
  struct RateImageSnapshot final {
    ShadingRateImageHandle handle;
    detail::NativeShadingRateImage image;
  };
  // Source references outlive all recorded native command-list interfaces, including abandonment.
  std::array<RateImageSnapshot, ShadingRateImageMaximumBindingsPerList> rate_image_snapshots_{};
  std::size_t rate_image_snapshot_count_{};
#endif
  std::uint64_t bound_rate_image_{}, rate_image_draws_{};
  void RequireRateImage() const {
    if (shading_rate_ == ShadingRate::Image && !bound_rate_image_)
      throw std::logic_error("rate-image pipeline requires an explicit matching image binding");
  }
  Microsoft::WRL::ComPtr<ID3D12QueryHeap> timestamp_heap_;
  detail::GpuPages::Lease timestamp_charge_;
  Microsoft::WRL::ComPtr<ID3D12Resource> timestamp_readback_;
  Microsoft::WRL::ComPtr<ID3D12CommandAllocator> allocator_;
  Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> list_;
#if NEXORA_D3D12_SAMPLER_FEEDBACK
  Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList1> feedback_list_;
#endif
#if NEXORA_D3D12_RAY_TRACING
  Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList4> ray_list_;
#endif
#if defined(__ID3D12GraphicsCommandList7_INTERFACE_DEFINED__)
  Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList7> enhanced_list_;
#endif
  std::uint64_t enhanced_buffer_barriers_{};
  std::uint64_t enhanced_texture_barriers_{};

#if NEXORA_D3D12_WORK_GRAPHS
  Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList10> graph_list_;
#endif
#if defined(__ID3D12GraphicsCommandList5_INTERFACE_DEFINED__)
  Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList5> shading_list_;
#endif
#if defined(__ID3D12GraphicsCommandList6_INTERFACE_DEFINED__) &&                                   \
    defined(__ID3D12Device2_INTERFACE_DEFINED__)
  Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList6> mesh_list_;
#endif
  BufferHandle mesh_input_{};
  std::uint64_t mesh_dispatches_{};
  ShadingRate shading_rate_{ShadingRate::Full};
  std::uint64_t coarse_shading_draws_{};
  bool rendering_{false};
  bool pipeline_bound_{false};
  PipelineType pipeline_type_{PipelineType::Graphics};
  ComputeShaderVariant compute_shader_{ComputeShaderVariant::GPUDriven};
  PrimitiveTopology topology_{PrimitiveTopology::TriangleList};
  GraphicsShaderVariant graphics_shader_{GraphicsShaderVariant::Triangle};
  bool submitted_{false};
  bool closed_{false};
  std::uint64_t barriers_{};
  std::uint64_t draws_{};
  std::uint64_t dispatches_{};
  std::uint64_t indirect_draws_{};
  ID3D12Resource *indirect_buffer_{};
  std::uint64_t indirect_offset_{};
  std::uint64_t indirect_size_{};
  std::uint32_t indirect_stride_{};
  std::array<D3D12_GPU_VIRTUAL_ADDRESS, 4> storage_buffers_{};
  std::array<bool, 4> storage_bound_{};
  std::array<BufferHandle, 4> storage_handles_{};
};

class D3D12Device final : public detail::ManagedDevice {
  struct TextureRecord;
  struct PipelineRecord;
  struct BufferRecord;

public:
  explicit D3D12Device(const DeviceCreationOptions &options) {
    ConfigureMemory(options);
    ComPtr<IDXGIAdapter1> selected;
    if (options.enable_d3d12_preview_runtime) {
#if NEXORA_ENABLE_D3D12_PREVIEW
      preview_runtime_.Create(device_, selected, options.d3d12_adapter_policy);
#else
      throw std::invalid_argument("D3D12 preview runtime was not compiled in");
#endif
    } else {
      detail::SelectD3D12Adapter(
          options.d3d12_adapter_policy, false,
          [](IDXGIAdapter1 *adapter, ID3D12Device **device) {
            return D3D12CreateDevice(adapter, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(device));
          },
          device_, selected);
    }

    memory_adapter_ = selected;
    if (pages_.Automatic()) {
      pages_.Residency(GpuResidencyMode::D3D12Eviction, device_.Get(),
                       [](void *context, std::uint64_t, void *storage, bool restore) noexcept {
                         auto *device = static_cast<ID3D12Device *>(context);
                         ID3D12Pageable *heap = static_cast<ComPtr<ID3D12Heap> *>(storage)->Get();
                         return SUCCEEDED(restore ? device->MakeResident(1, &heap)
                                                  : device->Evict(1, &heap));
                       });
      const auto luid = device_->GetAdapterLuid();
      pages_.Join(SharedGpuBudget(GpuAdapterKey::Luid(&luid)));
      RefreshGpuMemoryBudget();
    }
    driver_reserve_ = pages_.InitializeReserves(options);
    capabilities_ = QueryCapabilities(*device_.Get(), *selected.Get());
#if NEXORA_ENABLE_D3D12_PREVIEW
    capabilities_.d3d12_preview_runtime_enabled = options.enable_d3d12_preview_runtime;
    D3D12_FEATURE_DATA_D3D12_OPTIONS_PREVIEW preview{};
    if (SUCCEEDED(device_->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS_PREVIEW, &preview,
                                               sizeof(preview)))) {
      capabilities_.compute_shared_memory_support = CapabilitySupport::Supported;
      capabilities_.maximum_compute_shared_memory_bytes = preview.MaxGroupSharedMemoryPerGroupCS;
    }
    D3D12_FEATURE_DATA_LINEAR_ALGEBRA_SUPPORT algebra{};
    if (SUCCEEDED(device_->CheckFeatureSupport(D3D12_FEATURE_LINEAR_ALGEBRA_SUPPORT, &algebra,
                                               sizeof(algebra)))) {
      if (algebra.LinearAlgebraTier == D3D12_LINEAR_ALGEBRA_TIER_NOT_SUPPORTED)
        capabilities_.linear_algebra_support = CapabilitySupport::Unsupported;
      else if (algebra.LinearAlgebraTier == D3D12_LINEAR_ALGEBRA_TIER_1_0)
        capabilities_.linear_algebra_support = CapabilitySupport::Supported;
    }
    D3D12_FEATURE_DATA_LINEAR_ALGEBRA_MATRIX_OPERATION_SUPPORT operation{};
    operation.OperationType = D3D12_LINEAR_ALGEBRA_OPERATION_TYPE_THREAD_VECTOR_MATRIX_MULTIPLY;
    operation.ThreadVectorMatrixMultiply = {
        D3D12_LINEAR_ALGEBRA_DATATYPE_FLOAT32, D3D12_LINEAR_ALGEBRA_DATATYPE_FLOAT32,
        D3D12_LINEAR_ALGEBRA_DATATYPE_FLOAT32, D3D12_LINEAR_ALGEBRA_DATATYPE_FLOAT32,
        D3D12_LINEAR_ALGEBRA_MULTIPLICATION_SUPPORT_FLAG_NONE};
    if (SUCCEEDED(device_->CheckFeatureSupport(
            D3D12_FEATURE_LINEAR_ALGEBRA_LINEAR_ALGEBRA_MATRIX_OPERATION_SUPPORT, &operation,
            sizeof(operation))))
      capabilities_.linear_algebra_f32_matvec_support =
          (operation.ThreadVectorMatrixMultiply.SupportFlags &
           D3D12_LINEAR_ALGEBRA_MULTIPLICATION_SUPPORT_FLAG_SUPPORTED)
              ? CapabilitySupport::Supported
              : CapabilitySupport::Unsupported;
#endif
#if defined(__ID3D12GraphicsCommandList7_INTERFACE_DEFINED__)
    auto &enhanced =
        capabilities_.features[static_cast<std::size_t>(GraphicsFeature::EnhancedBarriers)];
    enhanced.implemented = true;
    if (options.enable_enhanced_barriers && enhanced.support == CapabilitySupport::Supported) {
      ComPtr<ID3D12CommandAllocator> allocator;
      ComPtr<ID3D12GraphicsCommandList> probe;
      ComPtr<ID3D12GraphicsCommandList7> enhanced_interface;
      if (SUCCEEDED(device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                                                    IID_PPV_ARGS(&allocator))) &&
          SUCCEEDED(device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(),
                                               nullptr, IID_PPV_ARGS(&probe))) &&
          SUCCEEDED(probe.As(&enhanced_interface))) {
        enhanced.enabled = SUCCEEDED(probe->Close());
      }
    }
#endif

#if defined(__ID3D12GraphicsCommandList5_INTERFACE_DEFINED__)
    auto &vrs =
        capabilities_.features[static_cast<std::size_t>(GraphicsFeature::VariableRateShading)];
    vrs.implemented = true;
    vrs.implemented_tier =
        capabilities_.shading_rate_image_tile_size ? FeatureVersion{2, 0} : FeatureVersion{1, 0};
    if (vrs.support == CapabilitySupport::Supported) {
      ComPtr<ID3D12CommandAllocator> allocator;
      ComPtr<ID3D12GraphicsCommandList> probe;
      ComPtr<ID3D12GraphicsCommandList5> shading_interface;
      if (SUCCEEDED(device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                                                    IID_PPV_ARGS(&allocator))) &&
          SUCCEEDED(device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(),
                                               nullptr, IID_PPV_ARGS(&probe))) &&
          SUCCEEDED(probe.As(&shading_interface)))
        vrs.enabled = SUCCEEDED(probe->Close());
    }
#endif
#if defined(__ID3D12GraphicsCommandList6_INTERFACE_DEFINED__) &&                                   \
    defined(__ID3D12Device2_INTERFACE_DEFINED__)
    auto &mesh = capabilities_.features[static_cast<std::size_t>(GraphicsFeature::MeshShader)];
    mesh.implemented = true;
    mesh.implemented_tier = {1, 0};
    if (mesh.support == CapabilitySupport::Supported && SUCCEEDED(device_.As(&mesh_device_))) {
      ComPtr<ID3D12CommandAllocator> allocator;
      ComPtr<ID3D12GraphicsCommandList> probe;
      ComPtr<ID3D12GraphicsCommandList6> mesh_interface;
      if (SUCCEEDED(device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                                                    IID_PPV_ARGS(&allocator))) &&
          SUCCEEDED(device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(),
                                               nullptr, IID_PPV_ARGS(&probe))) &&
          SUCCEEDED(probe.As(&mesh_interface)))
        mesh.enabled = SUCCEEDED(probe->Close());
    }
#endif
#if NEXORA_D3D12_WORK_GRAPHS
    auto &work_graph =
        capabilities_.features[static_cast<std::size_t>(GraphicsFeature::WorkGraphs)];
    work_graph.implemented = true;
    work_graph.implemented_tier = {1, 0};
    if (work_graph.support == CapabilitySupport::Supported &&
        capabilities_.highest_dxil_shader_model >= FeatureVersion{6, 8} &&
        SUCCEEDED(device_.As(&graph_device_))) {
      ComPtr<ID3D12CommandAllocator> allocator;
      ComPtr<ID3D12GraphicsCommandList> probe;
      ComPtr<ID3D12GraphicsCommandList10> graph_interface;
      if (SUCCEEDED(device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                                                    IID_PPV_ARGS(&allocator))) &&
          SUCCEEDED(device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(),
                                               nullptr, IID_PPV_ARGS(&probe))) &&
          SUCCEEDED(probe.As(&graph_interface)))
        work_graph.enabled = SUCCEEDED(probe->Close());
    }
#endif
#if NEXORA_D3D12_RAY_TRACING && NEXORA_HAS_PINNED_RAY_ARTIFACTS
    auto &ray = capabilities_.features[static_cast<std::size_t>(GraphicsFeature::RayTracing)];
    ray.implemented = true;
    ray.implemented_tier = {1, 1};
#if NEXORA_ENABLE_D3D12_OPACITY_MICROMAPS
    ray.implemented_tier = {1, 2};
#endif
    if (ray.support == CapabilitySupport::Supported &&
        capabilities_.highest_dxil_shader_model >= FeatureVersion{6, 3} &&
        SUCCEEDED(device_.As(&ray_device_))) {
      ComPtr<ID3D12CommandAllocator> allocator;
      ComPtr<ID3D12GraphicsCommandList4> probe;
      if (SUCCEEDED(device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                                                    IID_PPV_ARGS(&allocator))) &&
          SUCCEEDED(device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(),
                                               nullptr, IID_PPV_ARGS(&probe))))
        ray.enabled = SUCCEEDED(probe->Close());
    }
    // Raw DXR support does not prove this update recipe on the system runtime. Hosted system
    // execution crashes while the isolated pinned runtime passes both update/output fixtures.
    capabilities_.ray_scene_refit_enabled =
        ray.enabled && capabilities_.d3d12_preview_runtime_enabled;
#endif
#if NEXORA_D3D12_SAMPLER_FEEDBACK && NEXORA_HAS_PINNED_FEEDBACK_ARTIFACTS
    auto &feedback =
        capabilities_.features[static_cast<std::size_t>(GraphicsFeature::SamplerFeedback)];
    feedback.implemented = true;
    feedback.implemented_tier = {0, 9};
    // Hosted system-runtime execution reports support but decodes explicit mip2 as0, even
    // without the software-adapter flag. Preserve raw queries and admit only the tested route.
    const bool feedback_runtime_ready =
        capabilities_.d3d12_preview_runtime_enabled &&
        capabilities_.highest_dxil_shader_model >= FeatureVersion{6, 10};
    if (feedback_runtime_ready && feedback.support == CapabilitySupport::Supported &&
        capabilities_.highest_dxil_shader_model >= FeatureVersion{6, 5} &&
        SUCCEEDED(device_.As(&feedback_device_))) {
      ComPtr<ID3D12CommandAllocator> allocator;
      ComPtr<ID3D12GraphicsCommandList1> probe;
      if (SUCCEEDED(device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                                                    IID_PPV_ARGS(&allocator))) &&
          SUCCEEDED(device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(),
                                               nullptr, IID_PPV_ARGS(&probe))))
        feedback.enabled = SUCCEEDED(probe->Close());
    }
#endif
#if NEXORA_ENABLE_D3D12_SER && NEXORA_D3D12_RAY_TRACING
    auto &ser = capabilities_
                    .features[static_cast<std::size_t>(GraphicsFeature::ShaderExecutionReordering)];
    ser.implemented = true;
    ser.implemented_tier = {1, 0};
    ser.enabled =
        ser.support == CapabilitySupport::Supported &&
        capabilities_.features[static_cast<std::size_t>(GraphicsFeature::RayTracing)].enabled;
#endif
    D3D12_COMMAND_QUEUE_DESC queue_description{};
    queue_description.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    Check(device_->CreateCommandQueue(&queue_description, IID_PPV_ARGS(&queue_)),
          "CreateCommandQueue");
    capabilities_.native_queue_handoff_support = CapabilitySupport::Supported;
    capabilities_.texture_heap_aliasing = true;
    capabilities_.gpu_memory_reuse_enabled = options.enable_gpu_memory_reuse;
    capabilities_.native_copy_queue_support = CapabilitySupport::Supported;
    capabilities_.independent_queues_enabled = options.enable_independent_queues;
    capabilities_.native_copy_queue_enabled = options.enable_native_copy_queue;
    if (options.enable_independent_queues) {
      // A signal-only queue publishes the public prefix without stalling any producer.
      Check(device_->CreateCommandQueue(&queue_description, IID_PPV_ARGS(&join_queue_)),
            "CreateCommandQueue(join)");
      if (options.enable_native_copy_queue) {
        queue_description.Type = D3D12_COMMAND_LIST_TYPE_COPY;
        Check(device_->CreateCommandQueue(&queue_description, IID_PPV_ARGS(&copy_queue_)),
              "CreateCommandQueue(copy)");
      }
      for (auto &lane : lane_fences_)
        Check(device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&lane)),
              "CreateFence(queue)");
    }
    if (options.enable_native_queue_handoffs) {
      queue_description.Type = D3D12_COMMAND_LIST_TYPE_COMPUTE;
      Check(device_->CreateCommandQueue(&queue_description, IID_PPV_ARGS(&compute_queue_)),
            "CreateCommandQueue(compute)");
      if (compute_queue_.Get() == queue_.Get())
        throw std::runtime_error("distinct native D3D12 queues were not created");
      UINT64 compute_frequency{};
      if (SUCCEEDED(compute_queue_->GetTimestampFrequency(&compute_frequency)))
        compute_timestamp_frequency_ = compute_frequency;
      capabilities_.native_queue_handoffs_enabled = true;
    }
    if (SUCCEEDED(queue_->GetTimestampFrequency(&timestamp_frequency_)) && timestamp_frequency_)
      capabilities_.gpu_timing_support = CapabilitySupport::Supported;
    capabilities_.owned_deferred_submission_enabled = options.enable_owned_deferred_submission;
    capabilities_.gpu_ordered_owned_dependencies = options.enable_owned_deferred_submission;
    capabilities_.native_submission_timeline_support = CapabilitySupport::Supported;
    capabilities_.native_submission_timeline_enabled = options.enable_native_submission_timeline;
    if (options.enable_native_submission_timeline) {
      capabilities_.native_submission_timeline = NativeSubmissionTimeline::D3D12Fence;
      diagnostics_.native_submission_timeline = NativeSubmissionTimeline::D3D12Fence;
    }
    capabilities_.gpu_timing_enabled =
        options.enable_gpu_timing &&
        capabilities_.gpu_timing_support == CapabilitySupport::Supported;

    D3D12_DESCRIPTOR_HEAP_DESC heap_description{};
    heap_description.NumDescriptors = RtvCapacity;
    free_rtv_slots_.reserve(RtvCapacity);
    heap_description.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    Check(device_->CreateDescriptorHeap(&heap_description, IID_PPV_ARGS(&rtv_heap_)),
          "CreateDescriptorHeap");
    rtv_increment_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

    Check(device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_)), "CreateFence");

    CreateRootSignature();
    CreateFrameConstants();
    D3D12_INDIRECT_ARGUMENT_DESC indirect_argument{};
    indirect_argument.Type = D3D12_INDIRECT_ARGUMENT_TYPE_DRAW;
    D3D12_COMMAND_SIGNATURE_DESC signature{};
    signature.ByteStride = GPUDrivenIndirectCommandStride;
    signature.NumArgumentDescs = 1;
    signature.pArgumentDescs = &indirect_argument;
    Check(device_->CreateCommandSignature(&signature, nullptr,
                                          IID_PPV_ARGS(&draw_indirect_signature_)),
          "CreateCommandSignature(draw indirect)");
    vertex_shader_ = LoadShaderArtifact("NEXORA_SLANG_DXIL_VERTEX_PATH", ShaderStage::Vertex);
    pixel_shader_ = LoadShaderArtifact("NEXORA_SLANG_DXIL_FRAGMENT_PATH", ShaderStage::Fragment);
    compute_shader_ = LoadShaderArtifact("NEXORA_SLANG_COMPUTE_DXIL_PATH", ShaderStage::Compute);
    if (!vertex_shader_ || !pixel_shader_) {
      if (vertex_shader_ || pixel_shader_)
        throw std::runtime_error("both Slang DXIL entry-point artifacts are required");
      using_fxc_graphics_shaders_ = true;
      vertex_shader_ = CompileShader(kTriangleShader, "vsMain", "vs_5_0");
      pixel_shader_ = CompileShader(kTriangleShader, "psMain", "ps_5_0");
    }
    // Create the raw event last: constructor failures (including artifact rejection) must not
    // leak a handle, since the device destructor does not run for a failed constructor.
    fence_event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!fence_event_)
      throw std::runtime_error("CreateEventW failed");
  }

  ~D3D12Device() override {
    try {
      WaitIdle();
    } catch (...) {
    }
    if (fence_event_)
      CloseHandle(fence_event_);
  }

  Backend GetBackend() const noexcept override { return Backend::Direct3D12; }
  GraphicsDeviceCapabilities Capabilities() const noexcept override { return capabilities_; }

#if NEXORA_D3D12_VRS_IMAGE
  ShadingRateImageHandle CreateShadingRateImage(const ShadingRateImageDescriptor &descriptor,
                                                std::span<const std::uint8_t> rates) override {
    GraphicsRequirements requirements;
    requirements.minimum_tiers[static_cast<std::size_t>(GraphicsFeature::VariableRateShading)] = {
        2, 0};
    RequireGraphicsCapabilities(Capabilities(), requirements);
    std::lock_guard lock{mutex_};
    auto build = detail::BuildShadingRateImage(pages_, *device_.Get(), descriptor,
                                               capabilities_.shading_rate_image_tile_size, rates);
    Check(build.commands->Close(), "Close immutable rate-image upload");
    ID3D12CommandList *commands = build.commands.Get();
    PrepareNativeQueueLocked(QueueType::Graphics)->ExecuteCommandLists(1, &commands);
    const auto completion = ++next_fence_;
    SignalNativeLocked(QueueType::Graphics, completion);
    WaitForFence(completion);
    const auto handle = rate_image_pool_.Create();
    try {
      rate_images_.emplace(Key(handle), std::move(build.image));
    } catch (...) {
      (void)rate_image_pool_.Destroy(handle);
      throw;
    }
    return handle;
  }
  void DestroyShadingRateImage(ShadingRateImageHandle image) override {
    std::lock_guard lock{mutex_};
    Require(rate_image_pool_.Contains(image) && rate_images_.contains(Key(image)),
            "destroying stale rate image");
    rate_images_.erase(Key(image));
    Require(rate_image_pool_.Destroy(image), "destroying stale rate-image generation");
  }
#endif
  TextureHandle CreateTexture(const TextureDescriptor &descriptor) override {
    return AllocateTexture(descriptor, false, {});
  }
  TextureHandle CreateHeapTexture(const TextureDescriptor &descriptor,
                                  TextureHandle owner) override {
    return AllocateTexture(descriptor, true, owner);
  }
  unsigned SampledPatchLimit() const noexcept override { return SampledUpload::MaxPatches; }
  bool SupportsSampled(TextureEncoding) const override { return true; }
  bool GrowSampledPages(TextureHandle handle, unsigned current, unsigned pages) override {
    std::lock_guard lock{mutex_};
    auto &record = ValidateTextureLocked(handle);
    Require(record.tiles && current == record.pageCapacity && pages > current && pages <= 256,
            "invalid tiled resource expansion");
    D3D12_HEAP_DESC desc{};
    desc.Properties.Type = D3D12_HEAP_TYPE_DEFAULT;
    desc.Properties.CreationNodeMask = desc.Properties.VisibleNodeMask = 1;
    desc.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_NON_RT_DS_TEXTURES;
    desc.SizeInBytes = UINT64(pages - current) * 65536;
    auto charge = pages_.Charge(desc.SizeInBytes);
    ComPtr<ID3D12Heap> heap;
    const auto result = device_->CreateHeap(&desc, IID_PPV_ARGS(&heap));
    if (result == E_OUTOFMEMORY)
      throw GpuBudgetExceeded{};
    Check(result, "sparse extension heap");
    record.extensions.push_back({current, std::move(charge), std::move(heap)});
    record.pageCapacity = pages;
    return true;
  }
  TextureHandle CreateSampled(const SampledUpload &chain) override {
    const auto &d = chain.descriptor;
    const bool bc = chain.encoding != TextureEncoding::Raw;
    if (bc && (d.width % 4 || d.height % 4))
      throw std::invalid_argument("BC base extent must align to blocks");
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = d.width;
    desc.Height = d.height;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = static_cast<UINT16>(chain.count);
    desc.SampleDesc.Count = 1;
    desc.Format = bc ? (chain.encoding == TextureEncoding::BC1 ? DXGI_FORMAT_BC1_UNORM
                                                               : DXGI_FORMAT_BC3_UNORM)
                     : ToFormat(d.format);
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    heap.CreationNodeMask = heap.VisibleNodeMask = 1;
    TextureRecord rec;
    rec.descriptor = d;
    rec.logical_state = d.initial_state;
    D3D12_FEATURE_DATA_D3D12_OPTIONS options{};
    if (chain.SparseRequested() && (!bc || !(chain.virtualWidth % 4 || chain.virtualHeight % 4)) &&
        SUCCEEDED(
            device_->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &options, sizeof(options))) &&
        options.TiledResourcesTier >= D3D12_TILED_RESOURCES_TIER_2) {
      auto sparse = desc;
      sparse.Layout = D3D12_TEXTURE_LAYOUT_64KB_UNDEFINED_SWIZZLE;
      sparse.Width = chain.virtualWidth;
      sparse.Height = chain.virtualHeight;
      sparse.MipLevels = static_cast<UINT16>(chain.count + chain.base);
      if (SUCCEEDED(device_->CreateReservedResource(
              &sparse, copy_queue_ ? D3D12_RESOURCE_STATE_COMMON : ToState(d.initial_state),
              nullptr, IID_PPV_ARGS(&rec.resource)))) {
        D3D12_PACKED_MIP_INFO packed{};
        D3D12_SUBRESOURCE_TILING tilings[32]{};
        UINT count = sparse.MipLevels, total{};
        D3D12_TILE_SHAPE shape{};
        device_->GetResourceTiling(rec.resource.Get(), &total, &packed, &shape, &count, 0, tilings);
        const UINT first = (std::min)(chain.base, UINT(packed.NumStandardMips));
        const UINT offset = first < packed.NumStandardMips
                                ? tilings[first].StartTileIndexInOverallResource
                                : packed.StartTileIndexInOverallResource;
        UINT skipped{};
        SampledRegion box{};
        if (!chain.region.Full() && first < packed.NumStandardMips && shape.WidthInTexels &&
            shape.HeightInTexels) {
          box = chain.Coverage(0, shape.WidthInTexels, shape.HeightInTexels);
          rec.start = {box.x / shape.WidthInTexels, box.y / shape.HeightInTexels, 0, first};
          const UINT w = (box.width + shape.WidthInTexels - 1) / shape.WidthInTexels;
          const UINT h = (box.height + shape.HeightInTexels - 1) / shape.HeightInTexels;
          rec.region = {w * h, TRUE, w, static_cast<UINT16>(h), 1};
          skipped = tilings[first].WidthInTiles * tilings[first].HeightInTiles - w * h;
        }
        if ((offset || skipped) && offset + skipped < total) {
          D3D12_HEAP_DESC backing{};
          backing.Properties = heap;
          backing.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_NON_RT_DS_TEXTURES;
          backing.SizeInBytes = UINT64(total - offset - skipped) * 65536;
          const auto spare = chain.reserve ? (std::min)(chain.reserve->capacity, skipped) : 0u;
          backing.SizeInBytes += UINT64(spare) * 65536;
          auto charge = pages_.Charge(backing.SizeInBytes);
          if (SUCCEEDED(device_->CreateHeap(&backing, IID_PPV_ARGS(&rec.tiles)))) {
            rec.sample_charge = std::move(charge);
            rec.base = chain.base;
            rec.firstTileMip = first;
            rec.tileCount = total - offset - skipped;
            rec.pageCapacity = spare;
            if (spare)
              *chain.reserve = {shape.WidthInTexels, shape.HeightInTexels, spare};
            if (skipped)
              rec.coverage = box;
          }
        }
        if (!rec.tiles)
          rec.resource.Reset();
      }
    }
    if (!rec.tiles) {
      auto info = device_->GetResourceAllocationInfo(0, 1, &desc);
      if (info.SizeInBytes == UINT64_MAX)
        throw std::invalid_argument("unsupported sampled allocation");
      rec.sample_charge = pages_.Charge(info.SizeInBytes);
      Check(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                                             copy_queue_ ? D3D12_RESOURCE_STATE_COMMON
                                                         : ToState(d.initial_state),
                                             nullptr, IID_PPV_ARGS(&rec.resource)),
            "create sampled texture");
    }
    D3D12_DESCRIPTOR_HEAP_DESC views{};
    views.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    views.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    views.NumDescriptors = 1;
    Check(device_->CreateDescriptorHeap(&views, IID_PPV_ARGS(&rec.srv)), "sampled descriptor");
    D3D12_SHADER_RESOURCE_VIEW_DESC view{};
    view.Format = desc.Format;
    view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    view.Texture2D.MostDetailedMip = rec.base;
    view.Texture2D.MipLevels = chain.count;
    device_->CreateShaderResourceView(rec.resource.Get(), &view,
                                      rec.srv->GetCPUDescriptorHandleForHeapStart());
    std::lock_guard lock{mutex_};
    auto h = texture_pool_.Create();
    try {
      textures_.emplace(Key(h), std::move(rec));
    } catch (...) {
      (void)texture_pool_.Destroy(h);
      throw;
    }
    return h;
  }
  TextureHandle CreateUploadTexture(const TextureDescriptor &d) override {
    return AllocateTexture(d, false, {}, bool(copy_queue_));
  }
  TextureHandle AllocateTexture(const TextureDescriptor &descriptor, bool placed,
                                TextureHandle owner, bool copy = false) {
    if (placed && !detail::HeapCompatible(descriptor, descriptor))
      throw std::invalid_argument("invalid D3D12 heap texture");
    if (descriptor.width == 0 || descriptor.height == 0)
      throw std::invalid_argument("invalid texture extent");
    const auto format = ToFormat(descriptor.format);
    if (descriptor.format == TextureFormat::Depth32Float)
      throw std::invalid_argument("D3D12 triangle backend only supports color textures");

    D3D12_RESOURCE_DESC resource_description{};
    resource_description.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    resource_description.Width = descriptor.width;
    resource_description.Height = descriptor.height;
    resource_description.DepthOrArraySize = 1;
    resource_description.MipLevels = 1;
    resource_description.Format = format;
    resource_description.SampleDesc.Count = 1;
    resource_description.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    resource_description.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;

    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    heap.CreationNodeMask = 1;
    heap.VisibleNodeMask = 1;
    D3D12_CLEAR_VALUE clear{};
    clear.Format = format;
    clear.Color[3] = 1.0F;

    UINT slot{};
    {
      std::lock_guard lock{mutex_};
      Require(!free_rtv_slots_.empty() || next_rtv_ < RtvCapacity,
              "D3D12 RTV descriptor heap exhausted");
      if (free_rtv_slots_.empty())
        slot = next_rtv_++;
      else {
        slot = free_rtv_slots_.back();
        free_rtv_slots_.pop_back();
      }
    }
    try {
      TextureRecord record;
      if (copy) {
        const auto info = device_->GetResourceAllocationInfo(0, 1, &resource_description);
        if (info.SizeInBytes == UINT64_MAX)
          throw std::invalid_argument("unsupported copy texture");
        record.sample_charge = pages_.Charge(info.SizeInBytes);
      } else if (pages_.Enabled() && !owner.IsValid()) {
        const auto requirements = device_->GetResourceAllocationInfo(0, 1, &resource_description);
        if (requirements.SizeInBytes == UINT64_MAX)
          throw std::invalid_argument("unsupported texture size");
        (void)ToState(descriptor.initial_state);
        record.initialize = descriptor.initial_state != ResourceState::Undefined;
        record.slice =
            pages_.Allocate(requirements.SizeInBytes, requirements.Alignment, 2, [&](auto size) {
              auto native = std::make_shared<ComPtr<ID3D12Heap>>();
              D3D12_HEAP_DESC h{};
              h.Properties = heap;
              h.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_RT_DS_TEXTURES;
              h.Alignment = requirements.Alignment;
              h.SizeInBytes = size;
              Check(device_->CreateHeap(&h, IID_PPV_ARGS(native->GetAddressOf())), "texture page");
              return native;
            });
        record.slice->alias = placed;
        if (placed)
          record.heap = record.slice->Storage<ComPtr<ID3D12Heap>>();
        Check(device_->CreatePlacedResource(record.slice->Storage<ComPtr<ID3D12Heap>>().Get(),
                                            record.slice->offset, &resource_description,
                                            D3D12_RESOURCE_STATE_COMMON, &clear,
                                            IID_PPV_ARGS(&record.resource)),
              "place texture");
      }
      if (placed && !record.resource) {
        if (owner.IsValid()) {
          std::lock_guard lock{mutex_};
          auto &root = ValidateTextureLocked(owner);
          Require(root.heap && detail::HeapCompatible(descriptor, root.descriptor),
                  "incompatible D3D12 heap slot");
          record.heap = root.heap;
          record.slice = root.slice;
        } else {
          const auto info = device_->GetResourceAllocationInfo(0, 1, &resource_description);
          if (info.SizeInBytes == UINT64_MAX)
            throw std::runtime_error("D3D12 heap requirements unavailable");
          D3D12_HEAP_DESC desc{};
          desc.Properties = heap;
          desc.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_RT_DS_TEXTURES;
          desc.SizeInBytes = info.SizeInBytes;
          desc.Alignment = info.Alignment;
          Check(device_->CreateHeap(&desc, IID_PPV_ARGS(&record.heap)), "CreateHeap(transient)");
        }
        Check(device_->CreatePlacedResource(
                  record.heap.Get(), record.slice ? record.slice->offset : 0, &resource_description,
                  D3D12_RESOURCE_STATE_COMMON, &clear, IID_PPV_ARGS(&record.resource)),
              "CreatePlacedResource(transient)");
      } else if (!copy && !pages_.Enabled() && capabilities_.gpu_memory_reuse_enabled) {
        std::lock_guard lock{mutex_};
        record.resource = retired_.TakeTexture(descriptor, diagnostics_);
      }
      if (!record.resource)
        Check(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &resource_description,
                                               copy ? D3D12_RESOURCE_STATE_COMMON
                                                    : ToState(descriptor.initial_state),
                                               &clear, IID_PPV_ARGS(&record.resource)),
              "CreateCommittedResource");
      record.descriptor = descriptor;
      record.logical_state = descriptor.initial_state;
      record.rtv_slot = slot;
      record.rtv.ptr = rtv_heap_->GetCPUDescriptorHandleForHeapStart().ptr +
                       static_cast<SIZE_T>(slot) * rtv_increment_;
      D3D12_RENDER_TARGET_VIEW_DESC rtv_description{};
      rtv_description.Format = format;
      rtv_description.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
      device_->CreateRenderTargetView(record.resource.Get(), &rtv_description, record.rtv);
      std::lock_guard lock{mutex_};
      const auto handle = texture_pool_.Create();
      try {
        textures_.emplace(Key(handle), std::move(record));
      } catch (...) {
        (void)texture_pool_.Destroy(handle);
        throw;
      }
      return handle;
    } catch (...) {
      std::lock_guard lock{mutex_};
      free_rtv_slots_.push_back(slot); // Capacity was reserved during construction.
      throw;
    }
  }

  void ReadTextureForTesting(TextureHandle texture, std::span<std::byte> data) override {
    TransferTexture(texture, data, {}, 0);
  }
  void WriteTextureRgba8(TextureHandle texture, std::span<const std::byte> pixels,
                         std::uint32_t pitch) override {
    if (pixels.empty())
      throw std::invalid_argument("empty texture upload");
    TransferTexture(texture, {}, pixels, pitch);
  }
  struct ColorTransfer {
    detail::GpuPages::Lease charge;
    ComPtr<ID3D12Resource> staging;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    std::uint64_t value{};
    ComPtr<ID3D12CommandAllocator> finish_allocator;
    ComPtr<ID3D12GraphicsCommandList> finish, prepare;
  };
  std::array<ColorTransfer, MaxUploads> transfers_{};
  bool ColorReady() override {
    std::lock_guard lock{mutex_};
    const auto done = fence_->GetCompletedValue();
    if (done == UINT64_MAX)
      throw DeviceLostError("texture upload device removed");
    if (done < transfers_[upload_slot_].value)
      return false;
    transfers_[upload_slot_] = {};
    upload_records_[upload_slot_] = nullptr;
    return true;
  }
  void SubmitColor(TextureHandle texture, std::span<const std::byte> pixels, std::uint32_t pitch,
                   bool hdr, const SampledUpload *chain) override {
    TransferTexture(texture, {}, pixels, pitch, hdr, true, chain);
  }
  void WriteTextureRgba16Float(TextureHandle texture, std::span<const std::byte> pixels,
                               std::uint32_t pitch) override {
    if (pixels.empty())
      throw std::invalid_argument("empty HDR upload");
    TransferTexture(texture, {}, pixels, pitch, true);
  }
  void TransferTexture(TextureHandle texture, std::span<std::byte> data,
                       std::span<const std::byte> pixels, std::uint32_t pitch, bool hdr = false,
                       bool deferred = false, const SampledUpload *chain = nullptr);

  void DestroyTexture(TextureHandle texture) override {
    std::lock_guard lock{mutex_};
    Require(texture_pool_.Contains(texture) && textures_.contains(Key(texture)),
            "destroying invalid D3D12 texture");
    auto &record = textures_.at(Key(texture));
    CheckAccess(&record);
    if (record.srv || record.slice || record.heap || capabilities_.gpu_memory_reuse_enabled ||
        join_queue_)
      RequireRetired(record.last_use);
    if (!record.srv && !record.sample_charge && !record.slice &&
        capabilities_.gpu_memory_reuse_enabled && !record.heap) {
      const auto desc = record.resource->GetDesc();
      const auto info = device_->GetResourceAllocationInfo(0, 1, &desc);
      retired_.PutTexture(record.resource, record.descriptor, record.logical_state,
                          info.SizeInBytes, diagnostics_);
    }
    if (!record.srv)
      free_rtv_slots_.push_back(record.rtv_slot);
    textures_.erase(Key(texture));
    Require(texture_pool_.Destroy(texture), "destroying stale D3D12 texture");
  }

  BufferHandle CreateBuffer(const BufferDescriptor &descriptor) override {
    if (descriptor.size == 0)
      throw std::invalid_argument("D3D12 buffer size must be non-zero");
    D3D12_RESOURCE_DESC resource{};
    resource.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    resource.Width = descriptor.size;
    resource.Height = 1;
    resource.DepthOrArraySize = 1;
    resource.MipLevels = 1;
    resource.SampleDesc.Count = 1;
    resource.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_UPLOAD;
    heap.CreationNodeMask = 1;
    heap.VisibleNodeMask = 1;
    BufferRecord record;
    record.descriptor = descriptor;
    record.upload_charge = ChargeAuxiliary(resource);
    auto gpu_resource_description = resource;
    gpu_resource_description.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    auto gpu_heap = heap;
    gpu_heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    if (capabilities_.native_copy_queue_enabled)
      record.gpu_state = D3D12_RESOURCE_STATE_COMMON;
    if (pages_.Enabled()) {
      const auto info = device_->GetResourceAllocationInfo(0, 1, &gpu_resource_description);
      if (info.SizeInBytes == UINT64_MAX)
        throw std::invalid_argument("unsupported buffer size");
      record.slice = pages_.Allocate(info.SizeInBytes, info.Alignment, 1, [&](std::uint64_t size) {
        auto native = std::make_shared<ComPtr<ID3D12Heap>>();
        D3D12_HEAP_DESC desc{};
        desc.Properties = gpu_heap;
        desc.SizeInBytes = size;
        desc.Alignment = info.Alignment;
        desc.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS;
        Check(device_->CreateHeap(&desc, IID_PPV_ARGS(native->GetAddressOf())),
              "CreateHeap(buffer page)");
        return native;
      });
      record.gpu_state = D3D12_RESOURCE_STATE_COMMON;
      Check(device_->CreatePlacedResource(record.slice->Storage<ComPtr<ID3D12Heap>>().Get(),
                                          record.slice->offset, &gpu_resource_description,
                                          record.gpu_state, nullptr,
                                          IID_PPV_ARGS(&record.gpu_resource)),
            "CreatePlacedResource(buffer)");
    } else if (capabilities_.gpu_memory_reuse_enabled) {
      std::lock_guard lock{mutex_};
      std::uint32_t state{};
      record.gpu_resource = retired_.TakeBuffer(descriptor.size, diagnostics_, &state);
      if (record.gpu_resource)
        record.gpu_state = static_cast<D3D12_RESOURCE_STATES>(state);
    }
    if (!record.gpu_resource)
      Check(device_->CreateCommittedResource(&gpu_heap, D3D12_HEAP_FLAG_NONE,
                                             &gpu_resource_description, record.gpu_state, nullptr,
                                             IID_PPV_ARGS(&record.gpu_resource)),
            "CreateCommittedResource(buffer GPU)");
    Check(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &resource,
                                           D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                           IID_PPV_ARGS(&record.resource)),
          "CreateCommittedResource(buffer)");
    std::lock_guard lock{mutex_};
    const auto handle = buffer_pool_.Create();
    try {
      buffers_.emplace(Key(handle), std::move(record));
    } catch (...) {
      (void)buffer_pool_.Destroy(handle);
      throw;
    }
    return handle;
  }

  detail::BudgetSample SampleBudget() override {
    ComPtr<IDXGIAdapter3> adapter;
    DXGI_QUERY_VIDEO_MEMORY_INFO info{};
    if (SUCCEEDED(memory_adapter_.As(&adapter)) &&
        SUCCEEDED(adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info)) &&
        info.Budget)
      return {GpuBudgetSource::DxgiBudget, info.Budget, info.CurrentUsage};
    DXGI_ADAPTER_DESC1 desc{};
    Check(memory_adapter_->GetDesc1(&desc), "DXGI memory capacity");
    const auto bytes =
        desc.DedicatedVideoMemory ? desc.DedicatedVideoMemory : desc.SharedSystemMemory;
    if (!bytes)
      throw std::runtime_error("DXGI budget unavailable");
    return {GpuBudgetSource::AdapterCapacity, bytes, 0};
  }
  GpuMemoryStep Advance(bool wait) override {
    std::lock_guard lock{mutex_};
    auto completed = fence_->GetCompletedValue();
    Require(completed != UINT64_MAX && !timeline_failure_.load() && !quarantined_,
            "D3D12 relocation unavailable");
    return Step(
        buffers_, textures_, completed,
        [&](TextureRecord *t, BufferRecord *b) {
          Relocation w;
          auto *src = t ? t->resource.Get() : b->gpu_resource.Get();
          auto desc = src->GetDesc();
          D3D12_CLEAR_VALUE clear{};
          clear.Format = desc.Format;
          clear.Color[3] = 1.0f;
          Check(device_->CreatePlacedResource(
                    destination_->Storage<ComPtr<ID3D12Heap>>().Get(), destination_->offset, &desc,
                    D3D12_RESOURCE_STATE_COMMON, t ? &clear : nullptr, IID_PPV_ARGS(&w.target)),
                "place relocation");
          for (auto &m : aliases_) {
            auto target = std::make_shared<ComPtr<ID3D12Resource>>();
            Check(device_->CreatePlacedResource(destination_->Storage<ComPtr<ID3D12Heap>>().Get(),
                                                destination_->offset, &desc,
                                                D3D12_RESOURCE_STATE_COMMON, &clear,
                                                IID_PPV_ARGS(target->GetAddressOf())),
                  "place alias sibling");
            m.native = target;
          }
          // Discard undefined images. A dirty upload buffer still owns the newest contents.
          if (t ? preserve_texture_ && !t->initialize &&
                      t->logical_state != ResourceState::Undefined
                : !b->upload_dirty) {
            Check(device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&w.fence)),
                  "relocation fence");
            Check(device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                                                  IID_PPV_ARGS(&w.allocator)),
                  "relocation allocator");
            Check(device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, w.allocator.Get(),
                                             nullptr, IID_PPV_ARGS(&w.list)),
                  "relocation list");
            Activate(*w.list.Get(), w.target.Get());
            auto transition = [&](ID3D12Resource *resource, D3D12_RESOURCE_STATES from,
                                  D3D12_RESOURCE_STATES to) {
              if (from == to)
                return;
              D3D12_RESOURCE_BARRIER barrier{};
              barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
              barrier.Transition = {resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
              w.list->ResourceBarrier(1, &barrier);
            };
            if (t) {
              transition(src, ToState(t->logical_state), D3D12_RESOURCE_STATE_COPY_SOURCE);
              transition(w.target.Get(), D3D12_RESOURCE_STATE_COMMON,
                         D3D12_RESOURCE_STATE_COPY_DEST);
            }
            w.list->CopyResource(w.target.Get(), src);
            if (t)
              transition(w.target.Get(), D3D12_RESOURCE_STATE_COPY_DEST, ToState(t->logical_state));
            Check(w.list->Close(), "close relocation");
            ID3D12CommandList *list = w.list.Get();
            queue_->ExecuteCommandLists(1, &list);
            const auto hr = queue_->Signal(w.fence.Get(), 1);
            if (FAILED(hr)) {
              relocation_ = std::move(w);
              quarantined_ = true;
              timeline_failure_.store(true);
              Check(hr, "signal relocation");
            }
          }
          relocation_ = std::move(w);
        },
        [&](TextureRecord *t, BufferRecord *b) {
          auto &w = relocation_;
          if (w.fence) {
            if (wait)
              Check(w.fence->SetEventOnCompletion(1, nullptr), "wait relocation");
            auto value = w.fence->GetCompletedValue();
            Require(value != UINT64_MAX, "relocation device lost");
            if (value < 1)
              return false;
          }
          if (t) {
            if (destination_->alias) {
              t->heap = destination_->Storage<ComPtr<ID3D12Heap>>();
              for (auto &m : aliases_) {
                auto &other = *static_cast<TextureRecord *>(m.record);
                other.resource = std::move(*static_cast<ComPtr<ID3D12Resource> *>(m.native.get()));
                other.heap = t->heap;
                device_->CreateRenderTargetView(other.resource.Get(), nullptr, other.rtv);
              }
            }
            t->resource = std::move(w.target);
            device_->CreateRenderTargetView(t->resource.Get(), nullptr, t->rtv);
          } else {
            b->gpu_resource = std::move(w.target);
            b->gpu_state = D3D12_RESOURCE_STATE_COMMON;
            b->lane = 0;
          }
          w = {};
          return true;
        });
  }
  void WriteBuffer(BufferHandle buffer, std::uint64_t offset,
                   std::span<const std::byte> data) override {
    std::lock_guard lock{mutex_};
    auto &record = ValidateBufferLocked(buffer);
    if (record.slice || capabilities_.gpu_memory_reuse_enabled || join_queue_)
      RequireRetired(record.last_use);
    Require(offset <= record.descriptor.size && data.size() <= record.descriptor.size - offset,
            "D3D12 buffer upload exceeds allocation");
    void *mapped{};
    D3D12_RANGE read_range{0, 0};
    Check(record.resource->Map(0, &read_range, &mapped), "Map(buffer)");
    std::memcpy(static_cast<std::byte *>(mapped) + offset, data.data(), data.size());
    const D3D12_RANGE written_range{static_cast<SIZE_T>(offset),
                                    static_cast<SIZE_T>(offset + data.size())};
    record.resource->Unmap(0, &written_range);
    record.upload_dirty = true;
    ++record.revision;
  }

  void ReadBufferForTesting(BufferHandle buffer, std::uint64_t offset,
                            std::span<std::byte> data) override;

  void DestroyBuffer(BufferHandle buffer) override {
    std::lock_guard lock{mutex_};
    Require(buffer_pool_.Contains(buffer) && buffers_.contains(Key(buffer)),
            "destroying invalid D3D12 buffer");
    auto &record = buffers_.at(Key(buffer));
    CheckAccess(&record);
    if (record.slice || capabilities_.gpu_memory_reuse_enabled || join_queue_)
      RequireRetired(record.last_use);
    if (!record.slice && capabilities_.gpu_memory_reuse_enabled) {
      const auto desc = record.gpu_resource->GetDesc();
      const auto info = device_->GetResourceAllocationInfo(0, 1, &desc);
      retired_.PutBuffer(record.gpu_resource, record.descriptor.size, info.SizeInBytes,
                         diagnostics_, record.gpu_state);
    }
    buffers_.erase(Key(buffer));
    Require(buffer_pool_.Destroy(buffer), "destroying stale D3D12 buffer");
  }

  PipelineHandle CreatePipeline(const PipelineDescriptor &descriptor) override {
    RequirePipelineCapabilities(Capabilities(), descriptor);
    if (descriptor.layout_hash == 0 || descriptor.shader_hash == 0)
      throw std::invalid_argument("pipeline hashes must be non-zero");
    const bool patch = descriptor.topology == PrimitiveTopology::PatchList;
    auto selected_pixel = pixel_shader_;
    if (descriptor.sample_mips) {
      selected_pixel =
          LoadShaderArtifact("NEXORA_SLANG_DXIL_FRAGMENT_PATH", ShaderStage::Fragment, true);
      if (!selected_pixel)
        selected_pixel = CompileShader(kTriangleShader, "mipMain", "ps_5_0");
    }
    ComPtr<ID3DBlob> selected_vertex = vertex_shader_;
    ComPtr<ID3DBlob> selected_compute = compute_shader_;
    ComPtr<ID3DBlob> control, evaluation, mesh;
    const auto required_artifact = [](const char *environment, ShaderStage stage) {
      auto artifact = LoadShaderArtifact(environment, stage);
      if (!artifact)
        throw std::runtime_error(std::string("required geometry DXIL artifact is unset: ") +
                                 environment);
      return artifact;
    };
    if (descriptor.compute_shader >= ComputeShaderVariant::LongVector69 &&
        descriptor.compute_shader <= ComputeShaderVariant::GroupShared610) {
#if NEXORA_ENABLE_D3D12_PREVIEW
      if (descriptor.compute_shader != ComputeShaderVariant::LongVector69 &&
          !capabilities_.d3d12_preview_runtime_enabled)
        throw std::invalid_argument("Shader Model 6.10 requires the isolated preview runtime");
      if (descriptor.compute_shader == ComputeShaderVariant::LinearAlgebra610 &&
          (capabilities_.linear_algebra_support != CapabilitySupport::Supported ||
           capabilities_.linear_algebra_f32_matvec_support != CapabilitySupport::Supported))
        throw std::invalid_argument("F32 thread matrix-vector operation is unavailable");
      if (descriptor.compute_shader == ComputeShaderVariant::GroupShared610 &&
          (capabilities_.compute_shared_memory_support != CapabilitySupport::Supported ||
           capabilities_.maximum_compute_shared_memory_bytes < 65536))
        throw std::invalid_argument("64 KiB compute shared memory is unavailable");
      const auto kind = static_cast<std::size_t>(descriptor.compute_shader) -
                        static_cast<std::size_t>(ComputeShaderVariant::LongVector69);
      const char *environments[]{"NEXORA_MODERN_LONG_VECTOR_DXIL_PATH",
                                 "NEXORA_MODERN_LINEAR_ALGEBRA_DXIL_PATH",
                                 "NEXORA_MODERN_GROUP_SHARED_DXIL_PATH"};
      selected_compute = required_artifact(environments[kind], ShaderStage::Compute);
      (void)RequireDxilArtifact(
          {static_cast<const std::byte *>(selected_compute->GetBufferPointer()),
           selected_compute->GetBufferSize()},
          ShaderStage::Compute,
          descriptor.compute_shader == ComputeShaderVariant::LongVector69 ? FeatureVersion{6, 9}
                                                                          : FeatureVersion{6, 10});
      const auto expected = detail::ModernShaderBytes(kind);
      if (selected_compute->GetBufferSize() != expected.size() ||
          std::memcmp(selected_compute->GetBufferPointer(), expected.data(), expected.size()) != 0)
        throw std::invalid_argument("modern shader artifact does not match the pinned recipe");
#else
      throw std::invalid_argument("modern shader programs were not compiled in");
#endif
    } else if (descriptor.compute_shader != ComputeShaderVariant::GPUDriven) {
      selected_compute = required_artifact(
          detail::ComputeReferenceEnvironment(descriptor.compute_shader, Backend::Direct3D12),
          ShaderStage::Compute);
    }
    if (descriptor.graphics_shader == GraphicsShaderVariant::PreTessellatedPatch)
      selected_vertex =
          required_artifact("NEXORA_SLANG_PRETESSELLATED_DXIL_PATH", ShaderStage::Vertex);
    const bool mesh_pipeline = descriptor.graphics_shader == GraphicsShaderVariant::MeshTriangle;
    if (mesh_pipeline) {
      mesh = required_artifact("NEXORA_SLANG_MESH_DXIL_PATH", ShaderStage::Mesh);
      (void)RequireDxilArtifact(
          {static_cast<const std::byte *>(mesh->GetBufferPointer()), mesh->GetBufferSize()},
          ShaderStage::Mesh, {6, 5});
      // Native mesh PSOs require DXIL for every attached stage; FXC fallback is insufficient.
      (void)RequireDxilArtifact({static_cast<const std::byte *>(selected_pixel->GetBufferPointer()),
                                 selected_pixel->GetBufferSize()},
                                ShaderStage::Fragment, {6, 0});
    }
    if (patch) {
      control = required_artifact("NEXORA_SLANG_TESSELLATION_CONTROL_DXIL_PATH",
                                  ShaderStage::TessellationControl);
      evaluation = required_artifact("NEXORA_SLANG_TESSELLATION_EVALUATION_DXIL_PATH",
                                     ShaderStage::TessellationEvaluation);
    }
    // Actual bytecode can exceed an omitted caller minimum. Keep trusted local FXC fallback
    // independent from DXIL queries, but close every attached modern DXIL stage before PSO
    // creation.
    const auto admit_modern_artifact = [&](ID3DBlob *artifact, ShaderStage stage,
                                           bool trusted_fxc = false) {
      if (!artifact || trusted_fxc)
        return;
      const auto info = RequireDxilArtifact(
          {static_cast<const std::byte *>(artifact->GetBufferPointer()), artifact->GetBufferSize()},
          stage);
      if (info.shader_model < FeatureVersion{6, 9})
        return;
      GraphicsRequirements actual;
      actual.minimum_dxil_shader_model = info.shader_model;
      RequireGraphicsCapabilities(capabilities_, actual);
      if (info.shader_model >= FeatureVersion{6, 10} &&
          (!descriptor.allow_preview_shader_models || !capabilities_.d3d12_preview_runtime_enabled))
        throw std::invalid_argument(
            "modern DXIL preview artifact requires explicit preview permission and runtime");
    };
    if (descriptor.type == PipelineType::Compute) {
      admit_modern_artifact(selected_compute.Get(), ShaderStage::Compute);
    } else {
      if (mesh_pipeline)
        admit_modern_artifact(mesh.Get(), ShaderStage::Mesh);
      else
        admit_modern_artifact(selected_vertex.Get(), ShaderStage::Vertex,
                              using_fxc_graphics_shaders_ &&
                                  selected_vertex.Get() == vertex_shader_.Get());
      if (patch) {
        admit_modern_artifact(control.Get(), ShaderStage::TessellationControl);
        admit_modern_artifact(evaluation.Get(), ShaderStage::TessellationEvaluation);
      }
      admit_modern_artifact(selected_pixel.Get(), ShaderStage::Fragment,
                            using_fxc_graphics_shaders_);
    }
    const auto minimum_model = descriptor.graphics_requirements.minimum_dxil_shader_model;
    if (minimum_model != FeatureVersion{}) {
      const auto check = [&](ID3DBlob *artifact, ShaderStage stage) {
        const auto bytes = artifact ? std::span<const std::byte>{static_cast<const std::byte *>(
                                                                     artifact->GetBufferPointer()),
                                                                 artifact->GetBufferSize()}
                                    : std::span<const std::byte>{};
        (void)RequireDxilArtifact(bytes, stage, minimum_model);
      };
      if (descriptor.type == PipelineType::Compute)
        check(selected_compute.Get(), ShaderStage::Compute);
      else {
        if (mesh_pipeline)
          check(mesh.Get(), ShaderStage::Mesh);
        else
          check(selected_vertex.Get(), ShaderStage::Vertex);
        if (patch) {
          check(control.Get(), ShaderStage::TessellationControl);
          check(evaluation.Get(), ShaderStage::TessellationEvaluation);
        }
        check(selected_pixel.Get(), ShaderStage::Fragment);
      }
    }
    PipelineRecord record;
    record.reserve = pages_.ReservePipeline();
    record.type = descriptor.type;
    record.format = descriptor.color_format;
    record.topology = descriptor.topology;
    record.sample_mips = descriptor.sample_mips;
    record.graphics_shader = descriptor.graphics_shader;
    record.shading_rate = descriptor.shading_rate;
    record.compute_shader = descriptor.compute_shader;
    if (descriptor.type == PipelineType::Compute) {
      if (!selected_compute)
        throw std::runtime_error("D3D12 compute pipeline requires Slang DXIL");
      D3D12_COMPUTE_PIPELINE_STATE_DESC compute_description{};
      compute_description.pRootSignature = root_signature_.Get();
      compute_description.CS = {selected_compute->GetBufferPointer(),
                                selected_compute->GetBufferSize()};
      Check(
          device_->CreateComputePipelineState(&compute_description, IID_PPV_ARGS(&record.pipeline)),
          "CreateComputePipelineState");
      std::lock_guard lock{mutex_};
      const auto handle = pipeline_pool_.Create();
      pipelines_.emplace(Key(handle), std::move(record));
      return handle;
    }
    if (mesh_pipeline) {
#if defined(__ID3D12GraphicsCommandList6_INTERFACE_DEFINED__) &&                                   \
    defined(__ID3D12Device2_INTERFACE_DEFINED__)
      Check(detail::CreateMeshPipeline(
                *mesh_device_.Get(), root_signature_.Get(),
                {mesh->GetBufferPointer(), mesh->GetBufferSize()},
                {selected_pixel->GetBufferPointer(), selected_pixel->GetBufferSize()},
                ToFormat(descriptor.color_format), record.pipeline.GetAddressOf()),
            "CreatePipelineState(mesh)");
      std::lock_guard lock{mutex_};
      const auto handle = pipeline_pool_.Create();
      try {
        pipelines_.emplace(Key(handle), std::move(record));
      } catch (...) {
        (void)pipeline_pool_.Destroy(handle);
        throw;
      }
      return handle;
#else
      throw std::invalid_argument("native mesh pipeline requires a newer D3D12 SDK");
#endif
    }
    D3D12_GRAPHICS_PIPELINE_STATE_DESC pipeline_description{};
    pipeline_description.pRootSignature = root_signature_.Get();
    pipeline_description.VS = {selected_vertex->GetBufferPointer(),
                               selected_vertex->GetBufferSize()};
    if (patch) {
      pipeline_description.HS = {control->GetBufferPointer(), control->GetBufferSize()};
      pipeline_description.DS = {evaluation->GetBufferPointer(), evaluation->GetBufferSize()};
    }
    pipeline_description.PS = {selected_pixel->GetBufferPointer(), selected_pixel->GetBufferSize()};
    pipeline_description.BlendState.RenderTarget[0].RenderTargetWriteMask =
        D3D12_COLOR_WRITE_ENABLE_ALL;
    pipeline_description.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    pipeline_description.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    pipeline_description.RasterizerState.DepthClipEnable = TRUE;
    pipeline_description.DepthStencilState.DepthEnable = FALSE;
    pipeline_description.DepthStencilState.StencilEnable = FALSE;
    pipeline_description.SampleMask = std::numeric_limits<UINT>::max();
    pipeline_description.PrimitiveTopologyType =
        patch ? D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH : D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pipeline_description.NumRenderTargets = 1;
    pipeline_description.RTVFormats[0] = ToFormat(descriptor.color_format);
    pipeline_description.SampleDesc.Count = 1;

    Check(
        device_->CreateGraphicsPipelineState(&pipeline_description, IID_PPV_ARGS(&record.pipeline)),
        "CreateGraphicsPipelineState");
    std::lock_guard lock{mutex_};
    const auto handle = pipeline_pool_.Create();
    pipelines_.emplace(Key(handle), std::move(record));
    return handle;
  }

  void DestroyPipeline(PipelineHandle pipeline) override {
    std::lock_guard lock{mutex_};
    Require(pipeline_pool_.Contains(pipeline) && pipelines_.contains(Key(pipeline)),
            "destroying invalid D3D12 pipeline");
    pipelines_.erase(Key(pipeline));
    Require(pipeline_pool_.Destroy(pipeline), "destroying stale D3D12 pipeline");
  }

#if NEXORA_D3D12_WORK_GRAPHS
  WorkGraphHandle CreateWorkGraph(const WorkGraphDescriptor &descriptor) override {
    const auto requirements = EffectiveWorkGraphRequirements(descriptor);
    RequireGraphicsCapabilities(Capabilities(), requirements);
    const auto path = detail::EnvironmentValue("NEXORA_D3D12_WORK_GRAPH_DXIL_PATH");
    if (path.empty())
      throw std::runtime_error("required Work Graph DXIL library is unset");
    const auto size = std::filesystem::file_size(std::filesystem::path(path));
    if (size == 0 || size > 16ULL * 1024 * 1024)
      throw std::invalid_argument("Work Graph library exceeds the admitted size range");
    ComPtr<ID3DBlob> library;
    Check(D3DReadFileToBlob(std::filesystem::path(path).c_str(), &library),
          "Read Work Graph library");
    const auto bytes = std::span<const std::byte>{
        static_cast<const std::byte *>(library->GetBufferPointer()), library->GetBufferSize()};
    const auto info = RequireDxilLibrary(bytes, requirements.minimum_dxil_shader_model);
    if (info.shader_model > capabilities_.highest_dxil_shader_model)
      throw std::invalid_argument("selected Work Graph library profile exceeds the device limit");
    auto program = detail::CreateNativeWorkGraph(*graph_device_.Get(), bytes);
    std::lock_guard lock{mutex_};
    const auto handle = work_graph_pool_.Create();
    try {
      work_graphs_.emplace(Key(handle), std::move(program));
    } catch (...) {
      (void)work_graph_pool_.Destroy(handle);
      throw;
    }
    return handle;
  }
  void DestroyWorkGraph(WorkGraphHandle graph) override {
    std::lock_guard lock{mutex_};
    Require(work_graph_pool_.Contains(graph) && work_graphs_.contains(Key(graph)),
            "destroying invalid Work Graph program");
    work_graphs_.erase(Key(graph));
    Require(work_graph_pool_.Destroy(graph), "destroying stale Work Graph program");
  }
#endif
#if NEXORA_D3D12_RAY_TRACING && NEXORA_HAS_PINNED_RAY_ARTIFACTS
  RaySceneHandle CreateRayScene(std::span<const RayTriangle> triangles) override {
    return CreateRaySceneWithOptions(triangles, {});
  }
  RaySceneHandle CreateRaySceneWithOptions(std::span<const RayTriangle> triangles,
                                           const RaySceneCreationOptions &options) override {
    const std::array<RayInstanceTransform, 1> identity{};
    return CreateInstancedRayScene(triangles, identity, options);
  }
  RaySceneHandle CreateInstancedRayScene(std::span<const RayTriangle> triangles,
                                         std::span<const RayInstanceTransform> transforms,
                                         const RaySceneCreationOptions &options) override {
    RequireGraphicsCapabilities(Capabilities(), EffectiveRayProgramRequirements({}));
    if (options.allow_compaction && !capabilities_.ray_scene_refit_enabled)
      throw std::logic_error("ray compaction requires the admitted private runtime");
    if (!IsRaySceneValid(triangles) || !IsRayInstanceSetValid(triangles.size(), transforms))
      throw std::invalid_argument("invalid bounded ray triangles or instances");
    // Immutable construction is caller-serialized with submit/mutation, like other resource
    // creation.
    std::lock_guard lock{mutex_};
    Require(!pending_ray_build_, "a previous accepted ray build failed; recreate the device");
    auto completed = CompleteRayBuild(detail::BuildNativeRayScene(
        pages_, *ray_device_.Get(), triangles, {}, nullptr, capabilities_.ray_scene_refit_enabled,
        options.allow_compaction, transforms));
    const auto handle = ray_scene_pool_.Create();
    try {
      ray_scenes_.emplace(Key(handle), std::move(completed.scene));
    } catch (...) {
      (void)ray_scene_pool_.Destroy(handle);
      throw;
    }
    return handle;
  }
#if NEXORA_ENABLE_D3D12_OPACITY_MICROMAPS
  RaySceneHandle CreateOpacityMicromapScene(std::span<const RayTriangle> triangles,
                                            std::span<const std::uint8_t> masks) override {
    RayProgramDescriptor descriptor;
    descriptor.mode = RayTracingMode::ReorderedOpacityPipeline;
    RequireGraphicsCapabilities(Capabilities(), EffectiveRayProgramRequirements(descriptor));
    if (!IsRayOpacitySceneValid(triangles, masks))
      throw std::invalid_argument("invalid bounded opacity triangles or masks");
    std::lock_guard lock{mutex_};
    Require(!pending_ray_build_, "a previous accepted ray build failed; recreate the device");
    auto completed =
        CompleteRayBuild(detail::BuildNativeRayScene(pages_, *ray_device_.Get(), triangles, masks));
    const auto handle = ray_scene_pool_.Create();
    try {
      ray_scenes_.emplace(Key(handle), std::move(completed.scene));
    } catch (...) {
      (void)ray_scene_pool_.Destroy(handle);
      throw;
    }
    return handle;
  }
#endif
  void UpdateRayScene(RaySceneHandle scene, std::span<const RayTriangle> triangles) override {
    if (!capabilities_.ray_scene_refit_enabled)
      throw std::logic_error("ray scene refit requires the admitted private runtime");
    RequireGraphicsCapabilities(Capabilities(), EffectiveRayProgramRequirements({}));
    if (!IsRaySceneValid(triangles))
      throw std::invalid_argument("invalid bounded refit triangles");
    std::lock_guard lock{mutex_};
    Require(ray_scene_pool_.Contains(scene) && ray_scenes_.contains(Key(scene)),
            "updating stale ray scene");
    const auto &source = ray_scenes_.at(Key(scene));
    if (!source.updatable || source.opacity_micromaps || source.triangle_count != triangles.size())
      throw std::invalid_argument("ray refit requires an ordinary same-topology scene");
    Require(!pending_ray_build_, "a previous accepted ray build failed; recreate the device");
    auto replacement = CompleteRayBuild(
        detail::BuildNativeRayScene(pages_, *ray_device_.Get(), triangles, {}, &source));
    // Move assignment of native ComPtrs cannot allocate. Publish only after the update fence.
    ray_scenes_.at(Key(scene)) = std::move(replacement.scene);
    ++diagnostics_.ray_scene_refits;
  }
  void SetRaySceneTransform(RaySceneHandle scene, const RayInstanceTransform &transform) override {
    SetRaySceneTransforms(scene, std::span{&transform, 1});
  }
  void SetRaySceneTransforms(RaySceneHandle scene,
                             std::span<const RayInstanceTransform> transforms) override {
    if (!capabilities_.ray_scene_refit_enabled)
      throw std::logic_error("ray instance transforms require the admitted private runtime");
    std::lock_guard lock{mutex_};
    Require(ray_scene_pool_.Contains(scene) && ray_scenes_.contains(Key(scene)),
            "transforming stale ray scene");
    Require(!pending_ray_build_, "a previous accepted ray build failed; recreate the device");
    auto replacement = CompleteRayBuild(detail::RefitNativeRayTransforms(
        pages_, *ray_device_.Get(), ray_scenes_.at(Key(scene)), transforms));
    ray_scenes_.at(Key(scene)) = std::move(replacement.scene);
    ++diagnostics_.ray_scene_transform_updates;
  }
  void RebuildRayScene(RaySceneHandle scene, std::span<const RayTriangle> triangles) override {
    RequireGraphicsCapabilities(Capabilities(), EffectiveRayProgramRequirements({}));
    if (!IsRaySceneValid(triangles))
      throw std::invalid_argument("invalid bounded rebuild triangles");
    std::lock_guard lock{mutex_};
    Require(ray_scene_pool_.Contains(scene) && ray_scenes_.contains(Key(scene)),
            "rebuilding stale ray scene");
    if (ray_scenes_.at(Key(scene)).opacity_micromaps)
      throw std::invalid_argument("ordinary rebuild cannot replace OMM linkage");
    Require(!pending_ray_build_, "a previous accepted ray build failed; recreate the device");
    auto replacement = CompleteRayBuild(detail::BuildNativeRayScene(
        pages_, *ray_device_.Get(), triangles, {}, nullptr, capabilities_.ray_scene_refit_enabled,
        ray_scenes_.at(Key(scene)).allow_compaction,
        detail::RayTransforms(ray_scenes_.at(Key(scene)))));
    ray_scenes_.at(Key(scene)) = std::move(replacement.scene);
    ++diagnostics_.ray_scene_rebuilds;
  }
  void CompactRayScene(RaySceneHandle scene) override {
    if (!capabilities_.ray_scene_refit_enabled)
      throw std::logic_error("ray compaction requires the admitted private runtime");
    RequireGraphicsCapabilities(Capabilities(), EffectiveRayProgramRequirements({}));
    std::lock_guard lock{mutex_};
    Require(ray_scene_pool_.Contains(scene) && ray_scenes_.contains(Key(scene)),
            "compacting stale ray scene");
    const auto &source = ray_scenes_.at(Key(scene));
    if (!source.updatable || source.opacity_micromaps || !source.allow_compaction)
      throw std::invalid_argument("compaction requires an explicitly opted ordinary scene");
    Require(!pending_ray_build_, "a previous accepted ray build failed; recreate the device");
    const auto before = source.bottom->GetDesc().Width + source.top->GetDesc().Width;
    auto query = CompleteRayBuild(detail::QueryRayCompaction(pages_, *ray_device_.Get(), source));
    const auto bottom_bytes =
        detail::ReadRayCompactedSize(query, 0, source.bottom->GetDesc().Width);
    auto relink = CompleteRayBuild(detail::CompactRayBottomAndRelinkTop(
        pages_, *ray_device_.Get(), std::move(query), bottom_bytes));
    const auto top_bytes = detail::ReadRayCompactedSize(relink, 0, source.top->GetDesc().Width);
    auto compacted = CompleteRayBuild(
        detail::CompactRayTop(pages_, *ray_device_.Get(), std::move(relink), top_bytes));
    const auto after =
        compacted.scene.bottom->GetDesc().Width + compacted.scene.top->GetDesc().Width;
    ray_scenes_.at(Key(scene)) = std::move(compacted.scene);
    ++diagnostics_.ray_scene_compactions;
    diagnostics_.ray_compaction_buffer_bytes_before += before;
    diagnostics_.ray_compaction_buffer_bytes_after += after;
  }
  void DestroyRayScene(RaySceneHandle scene) override {
    std::lock_guard lock{mutex_};
    Require(ray_scene_pool_.Contains(scene) && ray_scenes_.contains(Key(scene)),
            "destroying stale ray scene");
    ray_scenes_.erase(Key(scene));
    Require(ray_scene_pool_.Destroy(scene), "destroying stale ray scene generation");
  }
  RayProgramHandle CreateRayProgram(const RayProgramDescriptor &descriptor) override {
    const auto requirements = EffectiveRayProgramRequirements(descriptor);
    RequireGraphicsCapabilities(Capabilities(), requirements);
    const auto *environment =
        descriptor.mode >= RayTracingMode::ReorderedPipeline ? "NEXORA_SER_RAY_LIBRARY_DXIL_PATH"
        : descriptor.mode == RayTracingMode::Pipeline        ? "NEXORA_SLANG_RAY_LIBRARY_DXIL_PATH"
                                                             : "NEXORA_SLANG_RAY_QUERY_DXIL_PATH";
    const auto path = detail::EnvironmentValue(environment);
    if (path.empty())
      throw std::runtime_error("required ray artifact is unset");
    const auto size = std::filesystem::file_size(std::filesystem::path(path));
    if (!size || size > 16ULL * 1024 * 1024)
      throw std::invalid_argument("ray artifact exceeds bounded size");
    ComPtr<ID3DBlob> artifact;
    Check(D3DReadFileToBlob(std::filesystem::path(path).c_str(), &artifact), "Read ray artifact");
    const auto bytes = std::span<const std::byte>{
        static_cast<const std::byte *>(artifact->GetBufferPointer()), artifact->GetBufferSize()};
    const auto model =
        descriptor.mode != RayTracingMode::InlineQuery
            ? RequireDxilLibrary(bytes, requirements.minimum_dxil_shader_model).shader_model
            : RequireDxilArtifact(bytes, ShaderStage::Compute,
                                  requirements.minimum_dxil_shader_model)
                  .shader_model;
    if (model > capabilities_.highest_dxil_shader_model)
      throw std::invalid_argument("ray artifact exceeds device shader profile");
#if NEXORA_HAS_PINNED_RAY_ARTIFACTS
    std::span<const unsigned char> expected;
    if (descriptor.mode >= RayTracingMode::ReorderedPipeline) {
#if NEXORA_ENABLE_D3D12_SER
      expected = detail::SerRayLibraryBytes;
#else
      throw std::invalid_argument("SER ray recipe was not compiled in");
#endif
    } else {
      expected = descriptor.mode == RayTracingMode::Pipeline
                     ? std::span<const unsigned char>{detail::RayLibraryBytes}
                     : std::span<const unsigned char>{detail::RayQueryBytes};
    }
    if (bytes.size() != expected.size() ||
        std::memcmp(bytes.data(), expected.data(), bytes.size()) != 0)
      throw std::invalid_argument("ray recipe identity does not match the reflected built-in ABI");
#else
    throw std::invalid_argument("ray recipe was not built with pinned Slang artifacts");
#endif
    auto program =
        detail::CreateNativeRayProgram(pages_, *ray_device_.Get(), descriptor.mode, bytes);
    std::lock_guard lock{mutex_};
    const auto handle = ray_program_pool_.Create();
    try {
      ray_programs_.emplace(Key(handle), std::move(program));
    } catch (...) {
      (void)ray_program_pool_.Destroy(handle);
      throw;
    }
    return handle;
  }
  void DestroyRayProgram(RayProgramHandle program) override {
    std::lock_guard lock{mutex_};
    Require(ray_program_pool_.Contains(program) && ray_programs_.contains(Key(program)),
            "destroying stale ray program");
    ray_programs_.erase(Key(program));
    Require(ray_program_pool_.Destroy(program), "destroying stale ray program generation");
  }
#endif
#if NEXORA_D3D12_SAMPLER_FEEDBACK && NEXORA_HAS_PINNED_FEEDBACK_ARTIFACTS
  SamplerFeedbackProgramHandle
  CreateSamplerFeedbackProgram(const SamplerFeedbackProgramDescriptor &descriptor) override {
    RequireGraphicsCapabilities(Capabilities(), EffectiveSamplerFeedbackRequirements(descriptor));
    const auto load = [&](const char *environment, FeatureVersion minimum) {
      const auto path = detail::EnvironmentValue(environment);
      if (path.empty())
        throw std::runtime_error("required sampler feedback artifact is unset");
      const auto size = std::filesystem::file_size(std::filesystem::path(path));
      if (!size || size > 16ULL * 1024 * 1024)
        throw std::invalid_argument("sampler feedback artifact exceeds bounded size");
      auto artifact = LoadShaderArtifact(environment, ShaderStage::Compute);
      if (!artifact)
        throw std::runtime_error("required sampler feedback artifact is unset");
      const auto bytes = std::span<const std::byte>{
          static_cast<const std::byte *>(artifact->GetBufferPointer()), artifact->GetBufferSize()};
      const auto info = RequireDxilArtifact(bytes, ShaderStage::Compute, minimum);
      if (info.shader_model > capabilities_.highest_dxil_shader_model)
        throw std::invalid_argument("sampler feedback artifact exceeds device shader profile");
      return artifact;
    };
    const auto requested = descriptor.graphics_requirements.minimum_dxil_shader_model;
    const auto write =
        load("NEXORA_SLANG_FEEDBACK_WRITE_DXIL_PATH", std::max(FeatureVersion{6, 5}, requested));
    const auto pack =
        load("NEXORA_SLANG_FEEDBACK_PACK_DXIL_PATH", std::max(FeatureVersion{6, 0}, requested));
    const auto bytes = [](ID3DBlob &code) {
      return std::span<const std::byte>{static_cast<const std::byte *>(code.GetBufferPointer()),
                                        code.GetBufferSize()};
    };
#if NEXORA_HAS_PINNED_FEEDBACK_ARTIFACTS
    const auto matches = [](std::span<const std::byte> actual,
                            std::span<const unsigned char> expected) {
      return actual.size() == expected.size() &&
             std::memcmp(actual.data(), expected.data(), actual.size()) == 0;
    };
    if (!matches(bytes(*write.Get()), detail::FeedbackWriteBytes) ||
        !matches(bytes(*pack.Get()), detail::FeedbackPackBytes))
      throw std::invalid_argument("sampler feedback recipe identity does not match reflected ABI");
#else
    throw std::invalid_argument("sampler feedback artifacts were not built");
#endif
    auto program = detail::CreateNativeFeedbackProgram(pages_, *feedback_device_.Get(),
                                                       bytes(*write.Get()), bytes(*pack.Get()));
    std::lock_guard lock{mutex_};
    const auto handle = feedback_program_pool_.Create();
    try {
      feedback_programs_.emplace(Key(handle), std::move(program));
    } catch (...) {
      (void)feedback_program_pool_.Destroy(handle);
      throw;
    }
    return handle;
  }
  void DestroySamplerFeedbackProgram(SamplerFeedbackProgramHandle program) override {
    std::lock_guard lock{mutex_};
    Require(feedback_program_pool_.Contains(program) && feedback_programs_.contains(Key(program)),
            "destroying stale sampler feedback program");
    feedback_programs_.erase(Key(program));
    Require(feedback_program_pool_.Destroy(program),
            "destroying stale sampler feedback generation");
  }
#endif
  std::unique_ptr<CommandList> CreateCommandList(QueueType queue) override {
    if (!IsValidQueue(queue) ||
        (queue == QueueType::Copy && !capabilities_.native_copy_queue_enabled))
      throw std::invalid_argument("D3D12 backend does not expose a copy command list");
    auto list = std::make_unique<D3D12CommandList>(*this, queue);
    list->memory_pin_ = recording_pin_;
    return list;
  }

  std::uint64_t Submit(CommandList &commands) override { return SubmitInternal(commands, true); }

  std::uint64_t SubmitOwned(std::unique_ptr<CommandList> commands) override {
    auto *validated = dynamic_cast<D3D12CommandList *>(commands.get());
    {
      std::lock_guard lock{mutex_};
      Require(capabilities_.owned_deferred_submission_enabled,
              "owned deferred submission was not enabled");
      Require(validated && validated->BelongsTo(*this),
              "owned command list belongs to another device");
      Require(validated->IsClosed() && !validated->IsSubmitted(),
              "owned command list is open or already submitted");
    }
    CollectCompletedSubmissions();
    const auto slot = owned_commands_.Reserve(std::move(commands));
    try {
      const auto value = SubmitInternal(owned_commands_.Commands(slot), false);
      owned_commands_.Publish(slot, value);
      std::lock_guard lock{mutex_};
      ++diagnostics_.owned_deferred_submissions;
      diagnostics_.owned_deferred_pending = owned_commands_.Size();
      return value;
    } catch (...) {
      owned_commands_.Reject(slot, validated->IsSubmitted());
      std::lock_guard lock{mutex_};
      diagnostics_.owned_deferred_pending = owned_commands_.Size();
      throw;
    }
  }

  void FinishOwnedSubmission(CommandList &commands, std::uint64_t value) {
    if (!value || !capabilities_.gpu_timing_enabled)
      return;
    const auto &validated = static_cast<D3D12CommandList &>(commands);
    double start = -1;
    const auto measured = validated.GpuMilliseconds(validated.submitted_at_, start);
    std::lock_guard lock{mutex_};
    if (measured && start >= 0)
      overlap_.Add(diagnostics_.queue_overlap, validated.native_compute_, start, start + *measured);
    detail::PublishGpuTiming(diagnostics_.gpu_timing, GpuTimingSource::Dx12Timestamps, value,
                             measured);
  }

  std::size_t CollectCompletedSubmissions() override {
    const auto completed = CompletedSubmissionValue();
    if (timeline_failure_.load(std::memory_order_relaxed))
      throw std::runtime_error("D3D12 submission timeline reports device removal");
    if (completed == UINT64_MAX)
      throw std::runtime_error("D3D12 device removed during owned submission");
    const auto retired =
        owned_commands_.Collect(completed, [this](CommandList &commands, std::uint64_t value) {
          FinishOwnedSubmission(commands, value);
        });
    std::lock_guard lock{mutex_};
    diagnostics_.owned_deferred_retirements += retired;
    diagnostics_.owned_deferred_pending = owned_commands_.Size();
    return retired;
  }

  std::uint64_t SubmitInternal(CommandList &commands, bool wait) {
    auto *validated = dynamic_cast<D3D12CommandList *>(&commands);
    std::uint64_t fence_value{};
    std::chrono::steady_clock::time_point submitted_at{};
    {
      std::lock_guard lock{mutex_};
      Require(!timeline_failure_.load(std::memory_order_relaxed),
              "submission timeline requires device recovery");
      Require(validated != nullptr, "command list belongs to another device");
      Require(validated->BelongsTo(*this), "command list belongs to another device");
      Require(validated->IsClosed(), "cannot submit an open command list");
      Require(!validated->IsSubmitted(), "command list was already submitted");
      // Validate every snapshot before Close or native execution. Recording/abandoning a list
      // never reserves a resource or commits upload/state changes on the device.
      for (const auto &entry : validated->buffer_snapshots_) {
        const auto &snapshot = entry.second;
        const auto &record = ValidateBufferLocked(snapshot.handle);
        Require(record.revision == snapshot.revision, "stale D3D12 buffer recording snapshot");
      }
      for (const auto &entry : validated->texture_snapshots_) {
        const auto &snapshot = entry.second;
        Require(ValidateTextureLocked(snapshot.handle).revision == snapshot.revision,
                "stale D3D12 texture recording snapshot");
      }
#if NEXORA_D3D12_WORK_GRAPHS
      for (std::size_t index = 0; index < validated->work_graph_snapshot_count_; ++index) {
        const auto handle = validated->work_graph_snapshots_[index].handle;
        Require(work_graph_pool_.Contains(handle) && work_graphs_.contains(Key(handle)),
                "stale Work Graph recording snapshot");
      }
#endif
#if NEXORA_D3D12_RAY_TRACING
      for (std::size_t index = 0; index < validated->ray_snapshot_count_; ++index) {
        const auto &snapshot = validated->ray_snapshots_[index];
        Require(ray_program_pool_.Contains(snapshot.program_handle) &&
                    ray_programs_.contains(Key(snapshot.program_handle)) &&
                    ray_scene_pool_.Contains(snapshot.scene_handle) &&
                    ray_scenes_.contains(Key(snapshot.scene_handle)),
                "stale ray program or scene recording snapshot");
      }
#endif
#if NEXORA_D3D12_SAMPLER_FEEDBACK
      for (std::size_t index = 0; index < validated->feedback_snapshot_count_; ++index) {
        const auto handle = validated->feedback_snapshots_[index].handle;
        Require(feedback_program_pool_.Contains(handle) && feedback_programs_.contains(Key(handle)),
                "stale sampler feedback program snapshot");
      }
#endif
#if NEXORA_D3D12_VRS_IMAGE
      for (std::size_t i = 0; i < validated->rate_image_snapshot_count_; ++i) {
        const auto image = validated->rate_image_snapshots_[i].handle;
        Require(rate_image_pool_.Contains(image) && rate_images_.contains(Key(image)),
                "rate image changed before submission");
      }
#endif
      Require(!owned_commands_.Poisoned(), "submission queue requires idle drain");
      Require(next_fence_ != UINT64_MAX && (!capabilities_.native_submission_timeline_enabled ||
                                            next_fence_ < UINT64_MAX - 1),
              "submission value exhausted");
      if (fence_->GetCompletedValue() == UINT64_MAX)
        throw std::runtime_error("D3D12 device removed before submission");
      validated->Close();
      ID3D12CommandList *native_list = validated->list_.Get();
      if (capabilities_.gpu_timing_enabled)
        submitted_at = std::chrono::steady_clock::now();
      const auto lane = static_cast<std::size_t>(validated->queue_type_);
      if (join_queue_) {
        detail::QueueValues required{};
        for (const auto &entry : validated->buffer_snapshots_) {
          const auto &record = buffers_.at(entry.first);
          required[record.lane] = (std::max)(required[record.lane], record.last_use);
        }
        auto *queue = Lane(lane);
        for (std::size_t i = 0; i < required.size(); ++i)
          if (i != lane && required[i]) {
            Check(queue->Wait(lane_fences_[i].Get(), required[i]), "Wait(buffer producer)");
            ++diagnostics_.native_queue_gpu_waits;
          }
        queue->ExecuteCommandLists(1, &native_list);
      } else
        PrepareNativeQueueLocked(validated->queue_type_)->ExecuteCommandLists(1, &native_list);
      validated->submitted_at_ = submitted_at;
      // ExecuteCommandLists accepted the list, even if a later Signal/wait fails. Buffers
      // decay to COMMON at each execution boundary on either admitted native queue.
      for (const auto &entry : validated->buffer_snapshots_) {
        auto &record = buffers_.at(entry.first);
        record.lane = lane;
        record.last_use = next_fence_ + 1;
        record.gpu_state = D3D12_RESOURCE_STATE_COMMON;
        record.upload_dirty = false;
        // Immutable SRV/indirect readers preserve the data revision. Their buffer states decay
        // to COMMON; a repeated initial upload copies the same revision's retained staging data.
        // Potential UAV writes still invalidate all older readers and writers.
        if (entry.second.writes)
          ++record.revision;
      }
      for (const auto &entry : validated->texture_snapshots_) {
        auto &texture = textures_.at(entry.first);
        texture.logical_state = entry.second.state; // Non-simultaneous textures do not decay.
        texture.initialize = false;
        texture.last_use = next_fence_ + 1;
        if (texture.slice)
          texture.slice->Use(entry.first, texture.last_use, entry.second.order);
        ++texture.revision;
      }
      validated->MarkSubmitted();
      ++diagnostics_.submitted_command_lists;
      if (capabilities_.native_queue_handoffs_enabled) {
        if (validated->queue_type_ == QueueType::Copy)
          ++diagnostics_.native_copy_queue_submissions;
        else if (validated->queue_type_ == QueueType::Compute)
          ++diagnostics_.native_compute_queue_submissions;
        else
          ++diagnostics_.native_graphics_queue_submissions;
      }
      diagnostics_.barriers += validated->Barriers();
      diagnostics_.enhanced_buffer_barriers += validated->enhanced_buffer_barriers_;
      diagnostics_.enhanced_texture_barriers += validated->enhanced_texture_barriers_;
      diagnostics_.draw_calls += validated->DrawCalls();
      diagnostics_.coarse_shading_draw_calls += validated->coarse_shading_draws_;
      diagnostics_.shading_rate_image_draw_calls += validated->rate_image_draws_;
      diagnostics_.mesh_dispatch_calls += validated->mesh_dispatches_;
      diagnostics_.work_graph_dispatch_calls += validated->WorkGraphDispatches();
#if NEXORA_D3D12_RAY_TRACING
      diagnostics_.ray_dispatch_calls += validated->ray_dispatches_;
      diagnostics_.inline_ray_dispatch_calls += validated->inline_ray_dispatches_;
      diagnostics_.ser_ray_dispatch_calls += validated->ser_ray_dispatches_;
      diagnostics_.opacity_ray_dispatch_calls += validated->opacity_ray_dispatches_;
#endif
#if NEXORA_D3D12_SAMPLER_FEEDBACK
      diagnostics_.sampler_feedback_dispatch_calls += validated->feedback_snapshot_count_;
#endif
      diagnostics_.compute_dispatches += validated->Dispatches();
      diagnostics_.indirect_draw_calls += validated->IndirectDraws();
      fence_value = ++next_fence_;
      SignalNativeLocked(validated->queue_type_, fence_value);
      if (capabilities_.native_submission_timeline_enabled)
        timeline_signals_.fetch_add(1, std::memory_order_relaxed);
    }
    if (wait) {
      {
        std::lock_guard lock{mutex_};
        ++diagnostics_.synchronous_submission_waits;
      }
      WaitForFence(fence_value);
      CollectCompletedSubmissions();
      if (capabilities_.gpu_timing_enabled) {
        double start = -1;
        const auto measured = validated->GpuMilliseconds(submitted_at, start);
        std::lock_guard lock{mutex_};
        if (measured && start >= 0)
          overlap_.Add(diagnostics_.queue_overlap, validated->native_compute_, start,
                       start + *measured);
        detail::PublishGpuTiming(diagnostics_.gpu_timing, GpuTimingSource::Dx12Timestamps,
                                 fence_value, measured);
      }
    }
    return fence_value;
  }

  std::uint64_t CompletedSubmissionValue() const noexcept override {
    const auto value = fence_ ? fence_->GetCompletedValue() : 0;
    if (!capabilities_.native_submission_timeline_enabled)
      return value;
    timeline_queries_.fetch_add(1, std::memory_order_relaxed);
    if (value == UINT64_MAX)
      timeline_failure_.store(true, std::memory_order_relaxed);
    if (timeline_failure_.load(std::memory_order_relaxed))
      return timeline_last_good_.load(std::memory_order_relaxed);
    auto previous = timeline_last_good_.load(std::memory_order_relaxed);
    while (previous < value &&
           !timeline_last_good_.compare_exchange_weak(previous, value, std::memory_order_relaxed)) {
    }
    return (std::max)(previous, value);
  }

  void WaitForSubmission(std::uint64_t value) override {
    {
      std::lock_guard lock{mutex_};
      Require(value <= next_fence_, "waiting for an unknown D3D12 submission");
    }
    WaitForFence(value);
    CollectCompletedSubmissions();
  }

  void Present(TextureHandle texture) override {
    std::lock_guard lock{mutex_};
    const auto found = textures_.find(Key(texture));
    if (found != textures_.end())
      CheckAccess(&found->second);
    Require(found != textures_.end(), "presenting invalid D3D12 texture");
    Require(found->second.logical_state == ResourceState::Present,
            "present texture is not in Present state");
    ++diagnostics_.presents;
  }

  void WaitIdle() override {
    std::uint64_t fence_value{};
    {
      std::lock_guard lock{mutex_};
      Require(next_fence_ != UINT64_MAX && (!capabilities_.native_submission_timeline_enabled ||
                                            next_fence_ < UINT64_MAX - 1),
              "submission value exhausted");
      fence_value = ++next_fence_;
      // A fresh marker on every independent queue also covers accepted work whose original
      // signal failed. Ordered mode needs only the last queue.
      if (join_queue_) {
        for (std::size_t i = 0; i < lane_fences_.size(); ++i)
          if (Lane(i))
            JoinLocked(i, fence_value);
        Check(join_queue_->Signal(fence_.Get(), fence_value), "Signal(idle prefix)");
        last_native_signal_ = fence_value;
      } else
        SignalNativeLocked(last_native_queue_, fence_value);
      if (capabilities_.native_submission_timeline_enabled)
        timeline_signals_.fetch_add(1, std::memory_order_relaxed);
    }
    WaitForFence(fence_value);
    DrainMove();
    const auto retired = owned_commands_.Drain([this](CommandList &commands, std::uint64_t value) {
      FinishOwnedSubmission(commands, value);
    });
    std::lock_guard lock{mutex_};
    diagnostics_.owned_deferred_retirements += retired;
    diagnostics_.owned_deferred_pending = 0;
  }

  bool RequiresRecreation() const noexcept override {
    return timeline_failure_.load() || FAILED(device_->GetDeviceRemovedReason());
  }
  [[nodiscard]] DeviceDiagnostics Diagnostics() const noexcept override {
    std::lock_guard lock{mutex_};
    auto result = diagnostics_;
    result.native_timeline_queries = timeline_queries_.load(std::memory_order_relaxed);
    result.native_timeline_signals = timeline_signals_.load(std::memory_order_relaxed);
    result.native_timeline_wait_requests = timeline_waits_.load(std::memory_order_relaxed);
    return result;
  }

  PipelineRecord &ValidatePipeline(PipelineHandle pipeline) {
    std::lock_guard lock{mutex_};
    const auto found = pipelines_.find(Key(pipeline));
    Require(found != pipelines_.end(), "binding invalid D3D12 pipeline");
    return found->second;
  }

  BufferRecord &ValidateBuffer(BufferHandle buffer) {
    std::lock_guard lock{mutex_};
    return ValidateBufferLocked(buffer);
  }

  ID3D12RootSignature *RootSignature() const noexcept { return root_signature_.Get(); }
  D3D12_GPU_VIRTUAL_ADDRESS ConstantsAddress() const noexcept {
    return constants_->GetGPUVirtualAddress();
  }

private:
  struct TextureRecord final {
    detail::GpuPages::Lease sample_charge;
    ComPtr<ID3D12Heap> tiles;
    struct Extension {
      UINT first;
      detail::GpuPages::Lease charge;
      ComPtr<ID3D12Heap> heap;
    };
    std::vector<Extension> extensions;
    UINT base{}, firstTileMip{}, tileCount{}, pageCapacity{};
    SampledRegion coverage{};
    D3D12_TILED_RESOURCE_COORDINATE start{};
    D3D12_TILE_REGION_SIZE region{};
    ComPtr<ID3D12DescriptorHeap> srv;
    detail::GpuPages::Lease slice;
    TextureDescriptor descriptor;
    ComPtr<ID3D12Heap> heap;
    ComPtr<ID3D12Resource> resource;
    D3D12_CPU_DESCRIPTOR_HANDLE rtv{};
    ResourceState logical_state{ResourceState::Undefined};
    std::uint64_t revision{};
    UINT rtv_slot{};
    bool initialize{};
    std::uint64_t last_use{};
  };
  struct PipelineRecord final {
    bool sample_mips{};
    detail::GpuPages::Lease reserve;
    ComPtr<ID3D12PipelineState> pipeline;
    PipelineType type{PipelineType::Graphics};
    TextureFormat format{TextureFormat::Rgba8Unorm};
    PrimitiveTopology topology{PrimitiveTopology::TriangleList};
    GraphicsShaderVariant graphics_shader{GraphicsShaderVariant::Triangle};
    ShadingRate shading_rate{ShadingRate::Full};
    ComputeShaderVariant compute_shader{ComputeShaderVariant::GPUDriven};
  };
  struct BufferRecord final {
    detail::GpuPages::Lease slice, upload_charge;
    BufferDescriptor descriptor;
    ComPtr<ID3D12Resource> resource;
    ComPtr<ID3D12Resource> gpu_resource;
    D3D12_RESOURCE_STATES gpu_state{D3D12_RESOURCE_STATE_COPY_DEST};
    bool upload_dirty{true};
    std::size_t lane{};
    std::uint64_t last_use{};
    std::uint64_t revision{};
  };

  TextureRecord &ValidateTextureLocked(TextureHandle texture) {
    const auto found = textures_.find(Key(texture));
    if (found != textures_.end())
      CheckAccess(&found->second);
    Require(texture_pool_.Contains(texture) && found != textures_.end(),
            "command list references invalid D3D12 texture");
    return found->second;
  }

  BufferRecord &ValidateBufferLocked(BufferHandle buffer) {
    const auto found = buffers_.find(Key(buffer));
    if (found != buffers_.end())
      CheckAccess(&found->second);
    Require(found != buffers_.end(), "binding invalid D3D12 buffer");
    return found->second;
  }

  template <typename Pool, typename Handle> static std::uint64_t HandleKey(Handle handle) {
    return (static_cast<std::uint64_t>(handle.generation) << 32U) | handle.index;
  }

  void Require(bool condition, const char *message) {
    if (condition)
      return;
    ++diagnostics_.validation_errors;
    throw std::logic_error(message);
  }

  void CreateRootSignature() {
    std::array<D3D12_ROOT_PARAMETER, 6> parameters{};
    parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    parameters[0].Descriptor.ShaderRegister = 0;
    parameters[0].Descriptor.RegisterSpace = 0;
    parameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    for (std::uint32_t index = 1; index < 4; ++index) {
      parameters[index].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
      parameters[index].Descriptor.ShaderRegister = index;
      parameters[index].Descriptor.RegisterSpace = 0;
      parameters[index].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    }
    parameters[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    parameters[4].Descriptor.ShaderRegister = 0;
    parameters[4].Descriptor.RegisterSpace = 0;
    // The same frame constant is used by baseline VS and the optional built-in MS.
    parameters[4].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 1, 0, 0};
    parameters[5].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    parameters[5].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    parameters[5].DescriptorTable = {1, &range};
    D3D12_STATIC_SAMPLER_DESC sampler{};
    sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    sampler.MaxAnisotropy = 1;
    sampler.MaxLOD = D3D12_FLOAT32_MAX;
    D3D12_ROOT_SIGNATURE_DESC description{};
    description.NumStaticSamplers = 1;
    description.pStaticSamplers = &sampler;
    description.NumParameters = static_cast<UINT>(parameters.size());
    description.pParameters = parameters.data();
    description.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

    ComPtr<ID3DBlob> serialized;
    ComPtr<ID3DBlob> errors;
    Check(D3D12SerializeRootSignature(&description, D3D_ROOT_SIGNATURE_VERSION_1, &serialized,
                                      &errors),
          "D3D12SerializeRootSignature");
    Check(device_->CreateRootSignature(0, serialized->GetBufferPointer(),
                                       serialized->GetBufferSize(), IID_PPV_ARGS(&root_signature_)),
          "ID3D12Device::CreateRootSignature");
  }
  void CreateFrameConstants() {
    D3D12_RESOURCE_DESC description{};
    description.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    description.Width = 256;
    description.Height = 1;
    description.DepthOrArraySize = 1;
    description.MipLevels = 1;
    description.Format = DXGI_FORMAT_UNKNOWN;
    description.SampleDesc.Count = 1;
    description.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_UPLOAD;
    heap.CreationNodeMask = 1;
    heap.VisibleNodeMask = 1;
    constants_charge_ = ChargeAuxiliary(description);
    Check(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &description,
                                           D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                           IID_PPV_ARGS(&constants_)),
          "CreateCommittedResource(constants)");
    void *mapped = nullptr;
    D3D12_RANGE read_range{0, 0};
    Check(constants_->Map(0, &read_range, &mapped), "Map(constants)");
    const float identity[16] = {1.0F, 0.0F, 0.0F, 0.0F, 0.0F, 1.0F, 0.0F, 0.0F,
                                0.0F, 0.0F, 1.0F, 0.0F, 0.0F, 0.0F, 0.0F, 1.0F};
    std::memcpy(mapped, identity, sizeof(identity));
    constants_->Unmap(0, nullptr);
  }

  struct Relocation {
    ComPtr<ID3D12Fence> fence;
    ComPtr<ID3D12Resource> target;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
  };
  // Activating an aliased render target requires a full initialization. Record it
  // lazily so abandoning a list never publishes an unexecuted state transition.
  static void InitializeTexture(ID3D12GraphicsCommandList &list, const TextureRecord &record) {
    if (!record.initialize)
      return;
    Activate(list, record.resource.Get());
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {record.resource.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                          D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_RENDER_TARGET};
    list.ResourceBarrier(1, &barrier);
    constexpr float clear[]{0, 0, 0, 1};
    list.ClearRenderTargetView(record.rtv, clear, 0, nullptr);
    if (record.logical_state != ResourceState::RenderTarget) {
      barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
      barrier.Transition.StateAfter = ToState(record.logical_state);
      list.ResourceBarrier(1, &barrier);
    }
  }
  static void Activate(ID3D12GraphicsCommandList &list, ID3D12Resource *after) {
    D3D12_RESOURCE_BARRIER alias{};
    alias.Type = D3D12_RESOURCE_BARRIER_TYPE_ALIASING;
    alias.Aliasing.pResourceAfter = after;
    list.ResourceBarrier(1, &alias);
  }
  void RequireRetired(std::uint64_t value) {
    const auto completed = fence_->GetCompletedValue();
    Require(completed != UINT64_MAX && completed >= value, "D3D12 resource in flight");
  }
  void WaitForFence(std::uint64_t value) {
    if (capabilities_.native_submission_timeline_enabled && value)
      timeline_waits_.fetch_add(1, std::memory_order_relaxed);
    const auto completed = fence_->GetCompletedValue();
    if (completed == UINT64_MAX)
      throw DeviceLostError("D3D12 fence reports device removal");
    if (completed >= value)
      return;
    Check(fence_->SetEventOnCompletion(value, fence_event_), "ID3D12Fence::SetEventOnCompletion");
    if (WaitForSingleObject(fence_event_, INFINITE) != WAIT_OBJECT_0)
      throw std::runtime_error("WaitForSingleObject failed for D3D12 fence");
    if (fence_->GetCompletedValue() == UINT64_MAX)
      throw DeviceLostError("D3D12 fence reports device removal");
  }

#if NEXORA_D3D12_RAY_TRACING && NEXORA_HAS_PINNED_RAY_ARTIFACTS
  // Called with mutex_ held. Only one accepted build can remain quarantined after Signal/wait
  // failure; further AS construction fails closed until device recreation. Existing scenes and
  // recorded snapshots stay unchanged. The destructor attempts queue idle before releasing it.
  detail::PendingRayScene CompleteRayBuild(detail::PendingRayScene build) {
    Require(!pending_ray_build_, "a previous accepted ray build failed; recreate the device");
    Check(build.commands->Close(), "Close ray scene build list");
    pending_ray_build_.emplace(std::move(build));
    auto &pending = *pending_ray_build_;
    ID3D12CommandList *commands = pending.commands.Get();
    PrepareNativeQueueLocked(QueueType::Graphics)->ExecuteCommandLists(1, &commands);
    const auto completion = ++next_fence_;
    SignalNativeLocked(QueueType::Graphics, completion);
    WaitForFence(completion);
    auto result = std::move(pending);
    pending_ray_build_.reset();
    return result;
  }
#endif

  GraphicsDeviceCapabilities capabilities_;
  // The private SDK factory must outlive the device and all device-owned resources.
  [[maybe_unused]] detail::D3D12PreviewRuntime preview_runtime_;
  ComPtr<ID3D12Device> device_;
#if NEXORA_D3D12_SAMPLER_FEEDBACK
  ComPtr<ID3D12Device8> feedback_device_;
  core::HandlePool<SamplerFeedbackProgramTag> feedback_program_pool_;
  std::unordered_map<std::uint64_t, detail::NativeFeedbackProgram> feedback_programs_;
#endif
#if NEXORA_D3D12_VRS_IMAGE
  core::HandlePool<ShadingRateImageTag> rate_image_pool_;
  std::unordered_map<std::uint64_t, detail::NativeShadingRateImage> rate_images_;
#endif
#if NEXORA_D3D12_WORK_GRAPHS
  ComPtr<ID3D12Device5> graph_device_;
#endif
#if NEXORA_D3D12_RAY_TRACING
  ComPtr<ID3D12Device5> ray_device_;
  core::HandlePool<RaySceneTag> ray_scene_pool_;
  core::HandlePool<RayProgramTag> ray_program_pool_;
  std::unordered_map<std::uint64_t, detail::NativeRayScene> ray_scenes_;
  std::optional<detail::PendingRayScene> pending_ray_build_;
  std::unordered_map<std::uint64_t, detail::NativeRayProgram> ray_programs_;
#endif
#if defined(__ID3D12GraphicsCommandList6_INTERFACE_DEFINED__) &&                                   \
    defined(__ID3D12Device2_INTERFACE_DEFINED__)
  ComPtr<ID3D12Device2> mesh_device_;
#endif
  ID3D12CommandQueue *Lane(std::size_t lane) const noexcept {
    return lane == 2 ? copy_queue_.Get() : lane == 1 ? compute_queue_.Get() : queue_.Get();
  }
  void JoinLocked(std::size_t lane, std::uint64_t value) {
    auto *signal = lane_fences_[lane].Get();
    Check(Lane(lane)->Signal(signal, value), "Signal(queue)");
    Check(join_queue_->Wait(signal, value), "Wait(prefix)");
  }
  ID3D12CommandQueue *PrepareNativeQueueLocked(QueueType requested) {
    if (join_queue_) {
      // Private uploads, builds and readbacks are global synchronization points.
      if (last_native_signal_)
        Check(queue_->Wait(fence_.Get(), last_native_signal_), "Wait(private graphics)");
      return queue_.Get();
    }
    const auto actual =
        capabilities_.native_queue_handoffs_enabled ? requested : QueueType::Graphics;
    auto *queue = actual == QueueType::Compute ? compute_queue_.Get() : queue_.Get();
    if (actual != last_native_queue_ && last_native_signal_) {
      Check(queue->Wait(fence_.Get(), last_native_signal_), "ID3D12CommandQueue::Wait(handoff)");
      ++diagnostics_.native_queue_gpu_waits;
    }
    last_native_queue_ = actual;
    return queue;
  }
  void SignalNativeLocked(QueueType queue, std::uint64_t value) {
    if (join_queue_) {
      try {
        JoinLocked(static_cast<std::size_t>(queue), value);
        Check(join_queue_->Signal(fence_.Get(), value), "Signal(prefix)");
      } catch (...) {
        timeline_failure_.store(true, std::memory_order_relaxed);
        throw;
      }
      last_native_signal_ = value;
      return;
    }
    Check(PrepareNativeQueueLocked(queue)->Signal(fence_.Get(), value),
          "ID3D12CommandQueue::Signal");
    last_native_signal_ = value;
  }
  ComPtr<ID3D12CommandQueue> queue_, compute_queue_, copy_queue_, join_queue_;
  std::array<ComPtr<ID3D12Fence>, 3> lane_fences_{};
  QueueType last_native_queue_{QueueType::Graphics};
  std::uint64_t last_native_signal_{}, compute_timestamp_frequency_{};
  ComPtr<ID3D12DescriptorHeap> rtv_heap_;
  ComPtr<ID3D12Fence> fence_;
  ComPtr<ID3D12RootSignature> root_signature_;
  ComPtr<ID3D12CommandSignature> draw_indirect_signature_;
  detail::GpuPages::Lease ChargeAuxiliary(const D3D12_RESOURCE_DESC &desc) {
    if (!pages_.Enabled())
      return {};
    const auto bytes = device_->GetResourceAllocationInfo(0, 1, &desc).SizeInBytes;
    if (!bytes || bytes == UINT64_MAX)
      throw std::runtime_error("invalid D3D12 auxiliary requirements");
    return pages_.Auxiliary(bytes);
  }
  detail::GpuPages::Lease constants_charge_;
  ComPtr<ID3D12Resource> constants_;
  ComPtr<ID3DBlob> vertex_shader_;
  ComPtr<ID3DBlob> pixel_shader_;
  ComPtr<ID3DBlob> compute_shader_;
  bool using_fxc_graphics_shaders_{};
  HANDLE fence_event_{};
  UINT rtv_increment_{};
  static constexpr UINT RtvCapacity = 256;
  UINT next_rtv_{};
  std::vector<UINT> free_rtv_slots_;
  std::uint64_t next_fence_{};
  UINT64 timestamp_frequency_{};
  mutable std::mutex mutex_;
  core::HandlePool<TextureTag> texture_pool_;
  core::HandlePool<PipelineTag> pipeline_pool_;
  core::HandlePool<BufferTag> buffer_pool_;
  detail::RetiredResources<ComPtr<ID3D12Resource>, ComPtr<ID3D12Resource>> retired_;
  std::unordered_map<std::uint64_t, TextureRecord> textures_;
  std::unordered_map<std::uint64_t, PipelineRecord> pipelines_;
#if NEXORA_D3D12_WORK_GRAPHS
  core::HandlePool<WorkGraphTag> work_graph_pool_;
  std::unordered_map<std::uint64_t, detail::NativeWorkGraph> work_graphs_;
#endif
  std::unordered_map<std::uint64_t, BufferRecord> buffers_;
  detail::QueueWindow overlap_;
  DeviceDiagnostics diagnostics_;
  std::atomic<std::uint64_t> timeline_signals_{}, timeline_waits_{};
  mutable std::atomic<std::uint64_t> timeline_queries_{}, timeline_last_good_{};
  mutable std::atomic<bool> timeline_failure_{};
  ComPtr<IDXGIAdapter1> memory_adapter_;
  Relocation relocation_;
  detail::OwnedCommandQueue owned_commands_;

  friend class D3D12CommandList;
};

D3D12CommandList::D3D12CommandList(D3D12Device &device, QueueType queue)
    : device_(device), queue_type_(queue),
      native_compute_(device.capabilities_.native_queue_handoffs_enabled &&
                      queue == QueueType::Compute),
      timestamp_frequency_(queue == QueueType::Copy ? 0
                           : native_compute_        ? device.compute_timestamp_frequency_
                                                    : device.timestamp_frequency_) {
  const auto type = queue == QueueType::Copy ? D3D12_COMMAND_LIST_TYPE_COPY
                    : native_compute_        ? D3D12_COMMAND_LIST_TYPE_COMPUTE
                                             : D3D12_COMMAND_LIST_TYPE_DIRECT;
  Check(device_.device_->CreateCommandAllocator(type, IID_PPV_ARGS(&allocator_)),
        "CreateCommandAllocator");
  Check(
      device_.device_->CreateCommandList(0, type, allocator_.Get(), nullptr, IID_PPV_ARGS(&list_)),
      "CreateCommandList");
#if defined(__ID3D12GraphicsCommandList7_INTERFACE_DEFINED__)
  if (device_.capabilities_.features[static_cast<std::size_t>(GraphicsFeature::EnhancedBarriers)]
          .enabled &&
      !native_compute_ && queue != QueueType::Copy)
    Check(list_.As(&enhanced_list_), "QueryInterface(command list7 enhanced barriers)");
#endif
  if (device_.capabilities_.gpu_timing_enabled && timestamp_frequency_) {
    D3D12_QUERY_HEAP_DESC query{};
    query.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
    query.Count = 2;
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_READBACK;
    heap.CreationNodeMask = heap.VisibleNodeMask = 1;
    D3D12_RESOURCE_DESC storage{};
    storage.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    storage.Width = 2 * sizeof(std::uint64_t);
    storage.Height = storage.DepthOrArraySize = storage.MipLevels = 1;
    storage.SampleDesc.Count = 1;
    storage.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    try {
      timestamp_charge_ = device_.ChargeAuxiliary(storage);
    } catch (const GpuBudgetExceeded &) {
      return;
    } // Optional timestamps must not block recording.
    if (SUCCEEDED(device_.device_->CreateQueryHeap(&query, IID_PPV_ARGS(&timestamp_heap_))) &&
        SUCCEEDED(device_.device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &storage,
                                                           D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                           IID_PPV_ARGS(&timestamp_readback_)))) {
      list_->EndQuery(timestamp_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0);
    } else {
      timestamp_heap_.Reset();
      timestamp_readback_.Reset();
      timestamp_charge_.reset();
    }
  }
}

std::optional<double>
D3D12CommandList::GpuMilliseconds(std::chrono::steady_clock::time_point submitted,
                                  double &start) const noexcept {
  if (!timestamp_heap_ || !timestamp_readback_ || !timestamp_frequency_ ||
      device_.fence_->GetCompletedValue() == UINT64_MAX)
    return {};
  void *mapped{};
  const D3D12_RANGE range{0, 2 * sizeof(std::uint64_t)};
  if (FAILED(timestamp_readback_->Map(0, &range, &mapped)))
    return {};
  std::array<std::uint64_t, 2> values{};
  if (mapped)
    std::memcpy(values.data(), mapped, sizeof(values));
  const D3D12_RANGE written{0, 0};
  timestamp_readback_->Unmap(0, &written);
  if (!mapped)
    return {};
  if (device_.capabilities_.independent_queues_enabled) {
    auto *queue = native_compute_ ? device_.compute_queue_.Get() : device_.queue_.Get();
    UINT64 gpu{}, cpu{};
    LARGE_INTEGER frequency{};
    if (queue && SUCCEEDED(queue->GetClockCalibration(&gpu, &cpu)) &&
        QueryPerformanceFrequency(&frequency) && frequency.QuadPart > 0)
      start = detail::CalibratedStart(values[0], gpu, cpu, timestamp_frequency_,
                                      static_cast<UINT64>(frequency.QuadPart))
                  .value_or(-1);
  }
  return detail::TimestampMilliseconds(values[0], values[1], 64,
                                       1000000000.0 / static_cast<double>(timestamp_frequency_),
                                       detail::CompletionWallMilliseconds(submitted));
}

ID3D12Resource *D3D12CommandList::PrepareBuffer(BufferHandle buffer, D3D12_RESOURCE_STATES state) {
  std::lock_guard lock{device_.mutex_};
  const auto &record = device_.ValidateBufferLocked(buffer);
  auto &snapshot =
      buffer_snapshots_
          .try_emplace(Key(buffer), BufferSnapshot{buffer, record.revision, record.gpu_state,
                                                   record.upload_dirty})
          .first->second;
  device_.Require(snapshot.revision == record.revision,
                  "D3D12 buffer changed during command recording");
  snapshot.writes |= state == D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
  const auto transition = [&](D3D12_RESOURCE_STATES target) {
    if (snapshot.state == target)
      return;
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource = record.gpu_resource.Get();
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    barrier.Transition.StateBefore = snapshot.state;
    barrier.Transition.StateAfter = target;
#if defined(__ID3D12GraphicsCommandList7_INTERFACE_DEFINED__)
    if (enhanced_list_) {
      detail::EmitEnhancedBufferBarrier(*enhanced_list_.Get(), record.gpu_resource.Get(),
                                        snapshot.state, target);
      ++enhanced_buffer_barriers_;
    } else
#endif
      list_->ResourceBarrier(1, &barrier);
    snapshot.state = target;
  };
  if (snapshot.upload_pending) {
    if (record.slice && !record.last_use)
      D3D12Device::Activate(*list_.Get(), record.gpu_resource.Get());
    transition(D3D12_RESOURCE_STATE_COPY_DEST);
    list_->CopyResource(record.gpu_resource.Get(), record.resource.Get());
    snapshot.upload_pending = false;
  }
  transition(state);
  return record.gpu_resource.Get();
}

D3D12CommandList::TextureSnapshot &D3D12CommandList::SnapshotTexture(TextureHandle handle) {
  std::lock_guard lock{device_.mutex_};
  const auto &texture = device_.ValidateTextureLocked(handle);
  const auto key = Key(handle);
  auto entry = texture_snapshots_.find(key);
  if (entry == texture_snapshots_.end()) {
    entry =
        texture_snapshots_
            .emplace(key, TextureSnapshot{handle, texture.revision, texture.logical_state,
                                          texture.descriptor.format, texture.descriptor.width,
                                          texture.descriptor.height, texture.resource, texture.rtv,
                                          texture.heap.Get() != nullptr || bool(texture.slice),
                                          texture_snapshots_.size()})
            .first;
    D3D12Device::InitializeTexture(*list_.Get(), texture);
  }
  device_.Require(entry->second.revision == texture.revision,
                  "D3D12 texture changed during command recording");
  return entry->second;
}

void D3D12CommandList::Transition(const Barrier &barrier) {
  {
    std::lock_guard lock{device_.mutex_};
    if (device_.ValidateTextureLocked(barrier.texture).srv)
      throw std::logic_error("immutable sampled texture");
  }
  if (native_compute_ || queue_type_ == QueueType::Copy)
    throw std::logic_error("native compute lists admit buffer compute only");
  if (submitted_ || closed_)
    throw std::logic_error("cannot record a submitted command list");
  if (rendering_)
    throw std::logic_error("D3D12 barriers cannot occur inside rendering");
  if (!IsValidTextureBarrier(barrier))
    throw std::invalid_argument("invalid D3D12 texture barrier");
  auto &texture = SnapshotTexture(barrier.texture);
  if (texture.state != barrier.before) {
    std::lock_guard lock{device_.mutex_};
    device_.Require(false, "D3D12 barrier before-state mismatch");
  }
  if (barrier.before == barrier.after)
    return;
  texture.state = barrier.after;
  auto *resource = texture.resource.Get();
  if (texture.placed && barrier.before == ResourceState::Undefined) {
    D3D12_RESOURCE_BARRIER alias{};
    alias.Type = D3D12_RESOURCE_BARRIER_TYPE_ALIASING;
    alias.Aliasing.pResourceAfter = resource;
    list_->ResourceBarrier(1, &alias);
    ++barriers_;
  }
  D3D12_RESOURCE_BARRIER native{};
  native.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
  native.Transition.pResource = resource;
  native.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
  native.Transition.StateBefore = ToState(barrier.before);
  native.Transition.StateAfter = ToState(barrier.after);
#if defined(__ID3D12GraphicsCommandList7_INTERFACE_DEFINED__)
  if (enhanced_list_ && !texture.placed) {
    detail::EmitEnhancedTextureBarrier(*enhanced_list_.Get(), resource, barrier.before,
                                       barrier.after);
    ++enhanced_texture_barriers_;
  } else
#endif
    list_->ResourceBarrier(1, &native);
  ++barriers_;
}

void D3D12CommandList::CopyBuffer(BufferHandle source, std::uint64_t from, BufferHandle destination,
                                  std::uint64_t to, std::uint64_t size) {
  if (queue_type_ != QueueType::Copy || submitted_ || closed_ || source == destination || !size)
    throw std::logic_error("invalid D3D12 buffer copy");
  const auto src = device_.ValidateBuffer(source).descriptor.size;
  const auto dst = device_.ValidateBuffer(destination).descriptor.size;
  if (from > src || size > src - from || to > dst || size > dst - to)
    throw std::out_of_range("D3D12 copy range");
  auto *input = PrepareBuffer(source, D3D12_RESOURCE_STATE_COPY_SOURCE);
  auto *output = PrepareBuffer(destination, D3D12_RESOURCE_STATE_COPY_DEST);
  buffer_snapshots_.at(Key(destination)).writes = true;
  list_->CopyBufferRegion(output, to, input, from, size);
}

void D3D12CommandList::TransitionBuffer(const BufferBarrier &barrier) {
  if (submitted_ || closed_ || rendering_)
    throw std::logic_error("buffer barriers require an open command list outside rendering");
  if (!IsValidBufferBarrier(barrier))
    throw std::invalid_argument("invalid buffer barrier");
  if (queue_type_ == QueueType::Copy) {
    (void)PrepareBuffer(barrier.buffer, barrier.after == BufferAccess::StorageReadWrite
                                            ? D3D12_RESOURCE_STATE_COPY_DEST
                                            : D3D12_RESOURCE_STATE_COPY_SOURCE);
    ++barriers_;
    return;
  }
  const auto state =
      barrier.after == BufferAccess::IndirectRead       ? D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT
      : barrier.after == BufferAccess::StorageReadWrite ? D3D12_RESOURCE_STATE_UNORDERED_ACCESS
      : native_compute_ ? D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE
                        : D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE |
                              D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
  auto *resource = PrepareBuffer(barrier.buffer, state);
  // PrepareBuffer handles uploads and actual native state transitions. A same-state UAV
  // dependency still needs ordering, including conservative Undefined -> UAV declarations.
  if (barrier.after == BufferAccess::StorageReadWrite) {
    D3D12_RESOURCE_BARRIER native{};
    native.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    native.UAV.pResource = resource;
#if defined(__ID3D12GraphicsCommandList7_INTERFACE_DEFINED__)
    if (enhanced_list_) {
      detail::EmitEnhancedBufferBarrier(*enhanced_list_.Get(), resource,
                                        D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                                        D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
      ++enhanced_buffer_barriers_;
    } else
#endif
      list_->ResourceBarrier(1, &native);
  }
  ++barriers_;
}

void D3D12CommandList::BeginRendering(const RenderingInfo &info) {
  if (native_compute_ || queue_type_ == QueueType::Copy)
    throw std::logic_error("native compute command lists cannot render");
  if (submitted_ || closed_ || rendering_ || info.width == 0 || info.height == 0)
    throw std::logic_error("invalid D3D12 BeginRendering");
  auto &target = SnapshotTexture(info.color_target);
  if (target.state != ResourceState::RenderTarget || info.width > target.width ||
      info.height > target.height)
    throw std::logic_error("invalid D3D12 render target state/extent");
  render_target_ = info.color_target;
  list_->OMSetRenderTargets(1, &target.rtv, FALSE, nullptr);
  const float clear[] = {0.0F, 0.0F, 0.0F, 1.0F};
  list_->ClearRenderTargetView(target.rtv, clear, 0, nullptr);
  D3D12_VIEWPORT viewport{
      0.0F, 0.0F, static_cast<float>(info.width), static_cast<float>(info.height), 0.0F, 1.0F};
  D3D12_RECT scissor{0, 0, static_cast<LONG>(info.width), static_cast<LONG>(info.height)};
  list_->RSSetViewports(1, &viewport);
  list_->RSSetScissorRects(1, &scissor);
  list_->SetGraphicsRootSignature(device_.RootSignature());
  list_->SetGraphicsRootConstantBufferView(4, device_.ConstantsAddress());
  rendering_ = true;
  pipeline_bound_ = false;
}

void D3D12CommandList::BindTexture(std::uint32_t binding, TextureHandle handle) {
  if (binding || !rendering_ || !pipeline_bound_ || !needs_mips_ || submitted_ || closed_)
    throw std::logic_error("expected mip texture at fragment slot zero");
  if (SnapshotTexture(handle).state != ResourceState::ShaderRead)
    throw std::logic_error("invalid sampled state");
  std::lock_guard lock{device_.mutex_};
  const auto &record = device_.ValidateTextureLocked(handle);
  if (!record.srv)
    throw std::invalid_argument("expected a sampled mip chain");
  ID3D12DescriptorHeap *heap = record.srv.Get();
  list_->SetDescriptorHeaps(1, &heap);
  list_->SetGraphicsRootDescriptorTable(5, heap->GetGPUDescriptorHandleForHeapStart());
  bound_mips_ = true;
}
void D3D12CommandList::BindPipeline(PipelineHandle pipeline) {
  if (queue_type_ == QueueType::Copy)
    throw std::logic_error("operation unavailable on Copy");
  if (submitted_ || closed_)
    throw std::logic_error("cannot bind a pipeline on a submitted D3D12 command list");
  const auto &record = device_.ValidatePipeline(pipeline);
#if NEXORA_D3D12_WORK_GRAPHS
  bound_work_graph_ = 0;
#endif
  pipeline_type_ = record.type;
  compute_shader_ = record.compute_shader;
  topology_ = record.topology;
  needs_mips_ = record.sample_mips;
  bound_mips_ = false;
  graphics_shader_ = record.graphics_shader;
  if ((pipeline_type_ == PipelineType::Graphics) != rendering_)
    throw std::logic_error("D3D12 pipeline type does not match command-list rendering state");
  if (pipeline_type_ == PipelineType::Graphics &&
      record.format != SnapshotTexture(render_target_).format)
    throw std::logic_error("D3D12 pipeline format does not match render target");
#if defined(__ID3D12GraphicsCommandList5_INTERFACE_DEFINED__)
  if (pipeline_type_ == PipelineType::Graphics) {
    if (record.shading_rate != ShadingRate::Full && !shading_list_)
      Check(list_.As(&shading_list_), "QueryInterface(command list5 shading rate)");
    if (shading_list_) {
      const D3D12_SHADING_RATE_COMBINER combiners[]{D3D12_SHADING_RATE_COMBINER_PASSTHROUGH,
                                                    record.shading_rate == ShadingRate::Image
                                                        ? D3D12_SHADING_RATE_COMBINER_OVERRIDE
                                                        : D3D12_SHADING_RATE_COMBINER_PASSTHROUGH};
      if (device_.Capabilities().shading_rate_image_tile_size)
        shading_list_->RSSetShadingRateImage(nullptr);
      shading_list_->RSSetShadingRate(record.shading_rate == ShadingRate::Coarse2x2
                                          ? D3D12_SHADING_RATE_2X2
                                          : D3D12_SHADING_RATE_1X1,
                                      combiners);
    }
    shading_rate_ = record.shading_rate;
  }
#endif
#if defined(__ID3D12GraphicsCommandList6_INTERFACE_DEFINED__) &&                                   \
    defined(__ID3D12Device2_INTERFACE_DEFINED__)
  if (record.graphics_shader == GraphicsShaderVariant::MeshTriangle && !mesh_list_)
    Check(list_.As(&mesh_list_), "QueryInterface(command list6 mesh)");
#endif
  bound_rate_image_ = 0; // Every new pipeline selection requires an explicit image binding.
  mesh_input_ = {};      // Mesh inputs must be explicitly bound after selecting this pipeline.
  list_->SetPipelineState(record.pipeline.Get());
  if (pipeline_type_ == PipelineType::Compute) {
    list_->SetComputeRootSignature(device_.RootSignature());
    for (std::uint32_t index = 0; index < storage_buffers_.size(); ++index) {
      if (!storage_bound_[index])
        continue;
      if (index == 0)
        list_->SetComputeRootShaderResourceView(index, storage_buffers_[index]);
      else
        list_->SetComputeRootUnorderedAccessView(index, storage_buffers_[index]);
    }
  }
  pipeline_bound_ = true;
}

#if NEXORA_D3D12_VRS_IMAGE
void D3D12CommandList::BindShadingRateImage(ShadingRateImageHandle image) {
  if (submitted_ || closed_ || !rendering_ || !pipeline_bound_ ||
      pipeline_type_ != PipelineType::Graphics || shading_rate_ != ShadingRate::Image)
    throw std::logic_error("rate-image binding requires the selected image graphics pipeline");
  const auto &target = SnapshotTexture(render_target_);
  std::lock_guard lock{device_.mutex_};
  device_.Require(device_.rate_image_pool_.Contains(image) &&
                      device_.rate_images_.contains(Key(image)),
                  "binding stale shading-rate image");
  const auto &native = device_.rate_images_.at(Key(image));
  if (native.descriptor.raster_width != target.width ||
      native.descriptor.raster_height != target.height)
    throw std::logic_error("rate-image raster extent does not match the target");
  std::size_t index = 0;
  while (index < rate_image_snapshot_count_ && rate_image_snapshots_[index].handle != image)
    ++index;
  if (index == rate_image_snapshot_count_) {
    if (index == rate_image_snapshots_.size())
      throw std::logic_error("rate-image snapshot capacity exceeded");
    rate_image_snapshots_[index] = {image, native};
    ++rate_image_snapshot_count_;
  }
  if (!shading_list_)
    Check(list_.As(&shading_list_), "Query rate-image command list5");
  shading_list_->RSSetShadingRateImage(rate_image_snapshots_[index].image.texture.Get());
  bound_rate_image_ = Key(image);
}
#endif

void D3D12CommandList::BindStorageBuffer(std::uint32_t binding, BufferHandle buffer) {
  if (queue_type_ == QueueType::Copy)
    throw std::logic_error("operation unavailable on Copy");
  if (rendering_) {
    if (submitted_ || closed_ || !pipeline_bound_ ||
        graphics_shader_ != GraphicsShaderVariant::MeshTriangle || binding != 0)
      throw std::logic_error("graphics storage input requires the bound mesh pipeline and slot0");
    const auto &record = device_.ValidateBuffer(buffer);
    if (record.descriptor.size < 5 * sizeof(std::uint32_t))
      throw std::logic_error("mesh statistics input requires at least five words");
    auto *resource = PrepareBuffer(buffer, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    list_->SetGraphicsRootShaderResourceView(0, resource->GetGPUVirtualAddress());
    mesh_input_ = buffer;
    return;
  }
  if (submitted_ || closed_ || binding >= storage_buffers_.size())
    throw std::logic_error("invalid D3D12 storage-buffer binding");
  const auto state = binding == 0 ? D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE
                                  : D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
  auto *resource = PrepareBuffer(buffer, state);
  storage_buffers_[binding] = resource->GetGPUVirtualAddress();
  storage_bound_[binding] = true;
  storage_handles_[binding] = buffer;
  if (pipeline_bound_ && pipeline_type_ == PipelineType::Compute) {
    if (binding == 0)
      list_->SetComputeRootShaderResourceView(binding, storage_buffers_[binding]);
    else
      list_->SetComputeRootUnorderedAccessView(binding, storage_buffers_[binding]);
  }
}

void D3D12CommandList::BindIndirectBuffer(BufferHandle buffer, std::uint64_t offset,
                                          std::uint32_t stride) {
  if (queue_type_ == QueueType::Copy)
    throw std::logic_error("operation unavailable on Copy");
  if (submitted_ || closed_ || stride != GPUDrivenIndirectCommandStride ||
      offset % alignof(std::uint32_t) != 0)
    throw std::logic_error("invalid D3D12 indirect-buffer binding");
  auto &record = device_.ValidateBuffer(buffer);
  if (offset > record.descriptor.size || record.descriptor.size - offset < DrawIndirectArgumentSize)
    throw std::logic_error("D3D12 indirect-buffer binding exceeds allocation");
  indirect_buffer_ = PrepareBuffer(buffer, D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);
  indirect_offset_ = offset;
  indirect_size_ = record.descriptor.size;
  indirect_stride_ = stride;
}

void D3D12CommandList::Draw(std::uint32_t vertex_count, std::uint32_t instance_count) {
  if (needs_mips_ && !bound_mips_)
    throw std::logic_error("missing mip texture");
  if (submitted_ || closed_ || !rendering_ || !pipeline_bound_ ||
      !IsBuiltinGeometryDrawValid(topology_, graphics_shader_, vertex_count) || instance_count == 0)
    throw std::logic_error("invalid D3D12 draw");
  RequireRateImage();
  list_->IASetPrimitiveTopology(topology_ == PrimitiveTopology::PatchList
                                    ? D3D_PRIMITIVE_TOPOLOGY_3_CONTROL_POINT_PATCHLIST
                                    : D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  list_->DrawInstanced(vertex_count, instance_count, 0, 0);
  ++draws_;
  if (shading_rate_ == ShadingRate::Coarse2x2)
    ++coarse_shading_draws_;
  if (shading_rate_ == ShadingRate::Image)
    ++rate_image_draws_;
}

void D3D12CommandList::Dispatch(std::uint32_t group_count_x, std::uint32_t group_count_y,
                                std::uint32_t group_count_z) {
  if (submitted_ || closed_ || rendering_ || !pipeline_bound_ ||
      pipeline_type_ != PipelineType::Compute || group_count_x == 0 || group_count_y == 0 ||
      group_count_z == 0)
    throw std::logic_error("invalid D3D12 dispatch");
  for (std::size_t index = 0; index < storage_bound_.size(); ++index) {
    if (!storage_bound_[index])
      throw std::logic_error("D3D12 dispatch requires all storage bindings");
    (void)device_.ValidateBuffer(storage_handles_[index]);
  }
  if ((compute_shader_ >= ComputeShaderVariant::LongVector69 &&
       compute_shader_ <= ComputeShaderVariant::GroupShared610) ||
      IsModernComputeReference(compute_shader_)) {
    if (group_count_x != 1 || group_count_y != 1 || group_count_z != 1 ||
        storage_handles_[0] == storage_handles_[1] ||
        device_.ValidateBuffer(storage_handles_[0]).descriptor.size < 128 ||
        device_.ValidateBuffer(storage_handles_[1]).descriptor.size < 32)
      throw std::logic_error(
          "modern compute recipe requires one group and distinct 128/32-byte buffers");
  }
  if (compute_shader_ == ComputeShaderVariant::LinearBlendSkinning &&
      (group_count_x > skinning::MaximumVertices || group_count_y != 1 || group_count_z != 1 ||
       !skinning::DistinctBindings(storage_handles_) ||
       device_.ValidateBuffer(storage_handles_[0]).descriptor.size < skinning::InputBytes ||
       device_.ValidateBuffer(storage_handles_[1]).descriptor.size < skinning::OutputBytes))
    throw std::logic_error("skinning requires bounded X dispatch and distinct fixed ABI buffers");
  if (compute_shader_ == ComputeShaderVariant::CompressedPoseSampling &&
      (group_count_x > pose_sampling::MaximumJoints || group_count_y != 1 || group_count_z != 1 ||
       !skinning::DistinctBindings(storage_handles_) ||
       device_.ValidateBuffer(storage_handles_[0]).descriptor.size < pose_sampling::InputBytes ||
       device_.ValidateBuffer(storage_handles_[1]).descriptor.size < pose_sampling::OutputBytes))
    throw std::logic_error(
        "pose sampling requires bounded X dispatch and distinct fixed ABI buffers");
  if (compute_shader_ == ComputeShaderVariant::PoseHierarchyPalette &&
      (group_count_x > skinning::MaximumVertices || group_count_y != 1 || group_count_z != 1 ||
       !skinning::DistinctBindings(storage_handles_) ||
       device_.ValidateBuffer(storage_handles_[0]).descriptor.size < pose_palette::InputBytes ||
       device_.ValidateBuffer(storage_handles_[1]).descriptor.size < skinning::InputBytes ||
       device_.ValidateBuffer(storage_handles_[2]).descriptor.size < pose_sampling::OutputBytes))
    throw std::logic_error(
        "pose palette requires bounded X dispatch and distinct fixed ABI buffers");
  if ((compute_shader_ == ComputeShaderVariant::PoseMaskedBlend ||
       compute_shader_ == ComputeShaderVariant::PoseMaskedAdditive) &&
      (group_count_x > pose_sampling::MaximumJoints || group_count_y != 1 || group_count_z != 1 ||
       !skinning::DistinctBindings(storage_handles_) ||
       device_.ValidateBuffer(storage_handles_[0]).descriptor.size < pose_sampling::OutputBytes ||
       device_.ValidateBuffer(storage_handles_[1]).descriptor.size < pose_sampling::OutputBytes ||
       device_.ValidateBuffer(storage_handles_[2]).descriptor.size < pose_sampling::OutputBytes ||
       device_.ValidateBuffer(storage_handles_[3]).descriptor.size <
           (compute_shader_ == ComputeShaderVariant::PoseMaskedAdditive
                ? std::uint64_t{NEXORA_POSE_ADDITIVE_INPUT_WORDS} * 4
                : pose_blend::InputBytes)))
    throw std::logic_error(
        "pose blend requires bounded X dispatch and four distinct fixed ABI buffers");
  list_->Dispatch(group_count_x, group_count_y, group_count_z);
  ++dispatches_;
}

void D3D12CommandList::DrawIndirect(std::uint32_t draw_count) {
  if (needs_mips_ && !bound_mips_)
    throw std::logic_error("missing mip texture");
  if (!SupportsBuiltinIndirectDraw(topology_, graphics_shader_) || submitted_ || closed_ ||
      !rendering_ || !pipeline_bound_ || pipeline_type_ != PipelineType::Graphics ||
      !indirect_buffer_ || indirect_stride_ != GPUDrivenIndirectCommandStride || draw_count == 0)
    throw std::logic_error("invalid D3D12 indirect draw");
  if (!IndirectDrawRangeFits(indirect_size_, indirect_offset_, indirect_stride_, draw_count))
    throw std::logic_error("D3D12 indirect draw reads past the bound indirect buffer");
  RequireRateImage();
  list_->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  list_->ExecuteIndirect(device_.draw_indirect_signature_.Get(), draw_count, indirect_buffer_,
                         indirect_offset_, nullptr, 0);
  ++draws_;
  ++indirect_draws_;
  if (shading_rate_ == ShadingRate::Coarse2x2)
    ++coarse_shading_draws_;
  if (shading_rate_ == ShadingRate::Image)
    ++rate_image_draws_;
}

#if NEXORA_D3D12_WORK_GRAPHS
void D3D12CommandList::BindWorkGraph(WorkGraphHandle graph) {
  if (queue_type_ == QueueType::Copy)
    throw std::logic_error("operation unavailable on Copy");
  if (submitted_ || closed_ || rendering_)
    throw std::logic_error("invalid Work Graph binding scope");
  std::lock_guard lock{device_.mutex_};
  device_.Require(device_.work_graph_pool_.Contains(graph) &&
                      device_.work_graphs_.contains(Key(graph)),
                  "binding stale Work Graph program");
  std::size_t index = 0;
  while (index < work_graph_snapshot_count_ && work_graph_snapshots_[index].handle != graph)
    ++index;
  if (index == work_graph_snapshot_count_) {
    if (index == work_graph_snapshots_.size())
      throw std::logic_error("Work Graph list program capacity exceeded");
    work_graph_snapshots_[index] = {graph, device_.work_graphs_.at(Key(graph))};
    ++work_graph_snapshot_count_;
  }
  bound_work_graph_ = index + 1;
  pipeline_bound_ = false;
  storage_bound_[1] = false; // Require explicit output binding for this program selection.
}
void D3D12CommandList::DispatchWorkGraph(WorkGraphInput input) {
  if (queue_type_ == QueueType::Copy)
    throw std::logic_error("operation unavailable on Copy");
  if (submitted_ || closed_ || rendering_ || !bound_work_graph_ || !storage_bound_[1] ||
      !IsWorkGraphInputValid(input) || work_graph_dispatches_ == work_graph_backing_.size())
    throw std::logic_error("invalid or out-of-capacity Work Graph dispatch");
  const auto output = storage_handles_[1];
  if (device_.ValidateBuffer(output).descriptor.size <
      WorkGraphMaximumRecords * WorkGraphVisibleRecordWords * sizeof(std::uint32_t))
    throw std::logic_error("Work Graph output requires eight five-word visible records");
  auto *resource = PrepareBuffer(output, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
  if (!graph_list_)
    Check(list_.As(&graph_list_), "QueryInterface(command list10 Work Graph)");
  const auto &program = work_graph_snapshots_[bound_work_graph_ - 1].program;
  ComPtr<ID3D12Resource> backing;
  if (program.backing_bytes) {
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    heap.CreationNodeMask = 1;
    heap.VisibleNodeMask = 1;
    D3D12_RESOURCE_DESC description{};
    description.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    description.Width = program.backing_bytes;
    description.Height = 1;
    description.DepthOrArraySize = 1;
    description.MipLevels = 1;
    description.SampleDesc = {1, 0};
    description.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    description.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    auto charge = device_.ChargeAuxiliary(description);
    Check(device_.device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &description,
                                                   D3D12_RESOURCE_STATE_UNORDERED_ACCESS, nullptr,
                                                   IID_PPV_ARGS(&backing)),
          "CreateCommittedResource(Work Graph private backing)");
    graph_charges_[static_cast<std::size_t>(work_graph_dispatches_)] = std::move(charge);
  }
  // Each dispatch owns a fresh context and INITIALIZE, including rebinds in this same list.
  auto &owned = work_graph_backing_[static_cast<std::size_t>(work_graph_dispatches_)];
  owned = std::move(backing);
  list_->SetComputeRootSignature(program.root.Get());
  list_->SetComputeRootUnorderedAccessView(0, resource->GetGPUVirtualAddress());
  detail::RecordNativeWorkGraph(*graph_list_.Get(), program, owned.Get(), input);
  ++work_graph_dispatches_;
}
#endif

#if NEXORA_D3D12_RAY_TRACING
void D3D12CommandList::TraceRays(RayProgramHandle program_handle, RaySceneHandle scene_handle,
                                 BufferHandle input, BufferHandle output, std::uint32_t count) {
  if (queue_type_ == QueueType::Copy)
    throw std::logic_error("operation unavailable on Copy");
  if (submitted_ || closed_ || rendering_ || !count || count > RayMaximumInputs ||
      input == output || ray_snapshot_count_ == ray_snapshots_.size())
    throw std::logic_error("invalid bounded ray dispatch");
  RaySnapshot snapshot;
  {
    std::lock_guard lock{device_.mutex_};
    device_.Require(device_.ray_program_pool_.Contains(program_handle) &&
                        device_.ray_programs_.contains(Key(program_handle)) &&
                        device_.ray_scene_pool_.Contains(scene_handle) &&
                        device_.ray_scenes_.contains(Key(scene_handle)),
                    "binding stale ray program or scene");
    snapshot = {program_handle, scene_handle, device_.ray_programs_.at(Key(program_handle)),
                device_.ray_scenes_.at(Key(scene_handle))};
  }
  if ((snapshot.program.mode == RayTracingMode::ReorderedOpacityPipeline) !=
      snapshot.scene.opacity_micromaps)
    throw std::logic_error("ray program opacity permission does not match the immutable scene");
  if (device_.ValidateBuffer(input).descriptor.size <
          static_cast<std::uint64_t>(count) * sizeof(RayInput) ||
      device_.ValidateBuffer(output).descriptor.size <
          static_cast<std::uint64_t>(count) * sizeof(RayHit))
    throw std::logic_error("ray buffers are smaller than the admitted count");
  auto *native_input = PrepareBuffer(input, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
  auto *native_output = PrepareBuffer(output, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
  if (!ray_list_)
    Check(list_.As(&ray_list_), "QueryInterface(ray command list4)");
  auto &owned = ray_snapshots_[ray_snapshot_count_];
  owned = std::move(snapshot);
  detail::RecordNativeRays(*ray_list_.Get(), owned.program, owned.scene, *native_input,
                           *native_output, count);
  ++ray_snapshot_count_;
  if (owned.program.mode != RayTracingMode::InlineQuery)
    ++ray_dispatches_;
  else
    ++inline_ray_dispatches_;
  if (owned.program.mode >= RayTracingMode::ReorderedPipeline)
    ++ser_ray_dispatches_;
  if (owned.program.mode == RayTracingMode::ReorderedOpacityPipeline)
    ++opacity_ray_dispatches_;
  pipeline_bound_ = false;
  mesh_input_ = {};
#if NEXORA_D3D12_WORK_GRAPHS
  bound_work_graph_ = 0;
#endif
}
#endif

#if NEXORA_D3D12_SAMPLER_FEEDBACK
void D3D12CommandList::DispatchSamplerFeedback(SamplerFeedbackProgramHandle program,
                                               BufferHandle input, BufferHandle output,
                                               std::uint32_t count) {
  if (queue_type_ == QueueType::Copy)
    throw std::logic_error("operation unavailable on Copy");
  if (submitted_ || closed_ || rendering_ || count > SamplerFeedbackMaximumRequests ||
      input == output || feedback_snapshot_count_ == feedback_snapshots_.size())
    throw std::logic_error("invalid or out-of-capacity sampler feedback dispatch");
  detail::NativeFeedbackProgram selected;
  {
    std::lock_guard lock{device_.mutex_};
    device_.Require(device_.feedback_program_pool_.Contains(program) &&
                        device_.feedback_programs_.contains(Key(program)),
                    "binding stale sampler feedback program");
    selected = device_.feedback_programs_.at(Key(program));
  }
  if (device_.ValidateBuffer(input).descriptor.size <
          static_cast<std::uint64_t>(std::max(1U, count)) * sizeof(SamplerFeedbackRequest) ||
      device_.ValidateBuffer(output).descriptor.size <
          SamplerFeedbackMapExtent * SamplerFeedbackMapExtent * sizeof(std::uint32_t))
    throw std::logic_error("sampler feedback buffers are smaller than the admitted shape");
  auto *requests = PrepareBuffer(input, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
  auto *packed = PrepareBuffer(output, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
  auto context = detail::CreateNativeFeedbackContext(device_.pages_,
                                                     *device_.feedback_device_.Get(), selected);
  if (!feedback_list_)
    Check(list_.As(&feedback_list_), "QueryInterface(sampler feedback list1)");
  auto &snapshot = feedback_snapshots_[feedback_snapshot_count_];
  snapshot = {program, std::move(selected), std::move(context)};
  detail::RecordNativeFeedback(*feedback_list_.Get(), snapshot.program, snapshot.context, *requests,
                               *packed, count);
  ++feedback_snapshot_count_;
  pipeline_bound_ = false;
  mesh_input_ = {};
#if NEXORA_D3D12_WORK_GRAPHS
  bound_work_graph_ = 0;
#endif
}
#endif

void D3D12CommandList::DispatchMesh(std::uint32_t x, std::uint32_t y, std::uint32_t z) {
  if (submitted_ || closed_ || !rendering_ || !pipeline_bound_ ||
      graphics_shader_ != GraphicsShaderVariant::MeshTriangle || !mesh_input_.IsValid() || x != 1 ||
      y != 1 || z != 1)
    throw std::logic_error(
        "built-in mesh dispatch requires one group and a bound statistics input");
  RequireRateImage();
  (void)PrepareBuffer(mesh_input_, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
#if defined(__ID3D12GraphicsCommandList6_INTERFACE_DEFINED__) &&                                   \
    defined(__ID3D12Device2_INTERFACE_DEFINED__)
  if (!mesh_list_)
    throw std::logic_error("native mesh command interface is unavailable");
  mesh_list_->DispatchMesh(x, y, z);
  ++mesh_dispatches_;
  ++draws_;
  if (shading_rate_ == ShadingRate::Coarse2x2)
    ++coarse_shading_draws_;
  if (shading_rate_ == ShadingRate::Image)
    ++rate_image_draws_;
#else
  throw std::logic_error("native mesh dispatch requires a newer D3D12 SDK");
#endif
}

void D3D12CommandList::EndRendering() {
  if (submitted_ || closed_ || !rendering_)
    throw std::logic_error("D3D12 EndRendering without BeginRendering");
  rendering_ = false;
}

void D3D12CommandList::Close() {
  if (closed_)
    return;
  if (timestamp_heap_) {
    list_->EndQuery(timestamp_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 1);
    list_->ResolveQueryData(timestamp_heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, 2,
                            timestamp_readback_.Get(), 0);
  }
  Check(list_->Close(), "ID3D12GraphicsCommandList::Close");
  closed_ = true;
}
void D3D12Device::TransferTexture(TextureHandle texture, std::span<std::byte> data,
                                  std::span<const std::byte> pixels, std::uint32_t pitch, bool hdr,
                                  bool deferred, const SampledUpload *chain) {
  const bool patch = chain && chain->patch;
  const bool copy = deferred && copy_queue_;
  const auto type = copy ? D3D12_COMMAND_LIST_TYPE_COPY : D3D12_COMMAND_LIST_TYPE_DIRECT;
  ComPtr<ID3D12CommandAllocator> finish_allocator;
  ComPtr<ID3D12GraphicsCommandList> finish, prepare;
  const bool upload = !pixels.empty();
  if (!deferred)
    WaitIdle();
  detail::GpuPages::Lease readback_charge;
  ComPtr<ID3D12Resource> readback;
  ComPtr<ID3D12CommandAllocator> allocator;
  ComPtr<ID3D12GraphicsCommandList> list;
  std::array<D3D12_PLACED_SUBRESOURCE_FOOTPRINT, 32> footprints{};
  auto &footprint = footprints[0];
  const auto count = chain ? chain->count : 1;
  const auto copies = chain ? chain->CopyCount() : 1;
  static_assert(SampledUpload::MaxPatches <= 32);
  std::uint64_t fence_value{};
  std::uint64_t total{};
  std::uint32_t height{};
  std::uint64_t row_bytes{};
  bool accepted = false;
  try {
    {
      std::lock_guard lock{mutex_};
      auto &record = ValidateTextureLocked(texture);
      Require(bool(record.srv) == bool(chain), "immutable sampled texture");
      if (patch)
        RequireRetired(record.last_use);
      Require(((!upload || hdr) && record.descriptor.format == TextureFormat::Rgba16Float) ||
                  (!hdr && (record.descriptor.format == TextureFormat::Rgba8Unorm ||
                            record.descriptor.format == TextureFormat::Bgra8Unorm)),
              "D3D12 texture readback requires a color format");
      row_bytes = static_cast<std::uint64_t>(record.descriptor.width) *
                  (record.descriptor.format == TextureFormat::Rgba16Float ? 8 : 4);
      height = record.descriptor.height;
      if (upload) {
        if (!chain)
          Require(!record.heap && !record.last_use &&
                      record.logical_state == ResourceState::ShaderRead && pitch == row_bytes &&
                      pixels.size() == row_bytes * height,
                  "expected tightly packed color for a fresh shader-read texture");
      } else
        Require(data.size() == row_bytes * height, "invalid texture readback size");
      Require(record.logical_state != ResourceState::Undefined,
              "reading a D3D12 texture with undefined contents");
      const auto description = record.resource->GetDesc();
      device_->GetCopyableFootprints(&description, record.base, count, 0, footprints.data(),
                                     nullptr, nullptr, &total);
      if (patch) {
        total = 0;
        const auto format = footprint.Footprint.Format;
        for (unsigned i = 0; i < copies; ++i) {
          const auto layout = chain->Patch(i);
          const auto &box = chain->patches[i].region;
          auto &tile = footprints[i];
          tile.Offset = (total + 511u) & ~UINT64{511};
          tile.Footprint = {format, box.width, box.height, 1, (layout.pitch + 255u) & ~255u};
          total = tile.Offset + UINT64(tile.Footprint.RowPitch) * layout.rows;
        }
      }
      D3D12_HEAP_PROPERTIES heap{};
      heap.Type = upload ? D3D12_HEAP_TYPE_UPLOAD : D3D12_HEAP_TYPE_READBACK;
      heap.CreationNodeMask = heap.VisibleNodeMask = 1;
      D3D12_RESOURCE_DESC storage{};
      storage.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
      storage.Width = total;
      storage.Height = 1;
      storage.DepthOrArraySize = storage.MipLevels = 1;
      storage.SampleDesc.Count = 1;
      storage.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
      readback_charge = ChargeAuxiliary(storage);
      Check(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &storage,
                                             upload ? D3D12_RESOURCE_STATE_GENERIC_READ
                                                    : D3D12_RESOURCE_STATE_COPY_DEST,
                                             nullptr, IID_PPV_ARGS(&readback)),
            "CreateCommittedResource(texture staging)");
      if (upload) {
        void *mapped{};
        const D3D12_RANGE empty{};
        Check(readback->Map(0, &empty, &mapped), "Map(texture upload)");
        if (patch) {
          for (unsigned i = 0; i < copies; ++i)
            detail::StagePatch(static_cast<std::byte *>(mapped) + footprints[i].Offset,
                               footprints[i].Footprint.RowPitch, chain->Patch(i),
                               record.descriptor.format);
        } else if (chain) {
          for (UINT i = 0; i < count; ++i) {
            const auto &level = chain->levels[i];
            detail::StageColor(static_cast<std::byte *>(mapped) + footprints[i].Offset,
                               footprints[i].Footprint.RowPitch, level.bytes, level.pitch,
                               record.descriptor.format);
          }
        } else
          detail::StageColor(static_cast<std::byte *>(mapped) + footprint.Offset,
                             footprint.Footprint.RowPitch, pixels, pitch, record.descriptor.format);
        readback->Unmap(0, nullptr);
      }
      Check(device_->CreateCommandAllocator(type, IID_PPV_ARGS(&allocator)),
            "CreateCommandAllocator(texture readback)");
      Check(device_->CreateCommandList(0, type, allocator.Get(), nullptr, IID_PPV_ARGS(&list)),
            "CreateCommandList(texture readback)");
#if defined(__ID3D12GraphicsCommandList7_INTERFACE_DEFINED__)
      ComPtr<ID3D12GraphicsCommandList7> enhanced;
      if (capabilities_.features[static_cast<std::size_t>(GraphicsFeature::EnhancedBarriers)]
              .enabled)
        Check(list.As(&enhanced), "QueryInterface(texture readback enhanced barriers)");
#endif
      if (copy) {
        Check(device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                                              IID_PPV_ARGS(&finish_allocator)),
              "upload transition allocator");
        if (patch) {
          // A COPY queue cannot transition from PIXEL_SHADER_RESOURCE. Record
          // both direct lists on one allocator, closing the first before reuse.
          Check(device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT,
                                           finish_allocator.Get(), nullptr, IID_PPV_ARGS(&prepare)),
                "sparse prepare list");
          if (chain->Recycling())
            Activate(*prepare.Get(), record.resource.Get());
          D3D12_RESOURCE_BARRIER b{};
          b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
          b.Transition = {record.resource.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                          ToState(record.logical_state), D3D12_RESOURCE_STATE_COMMON};
          prepare->ResourceBarrier(1, &b);
          Check(prepare->Close(), "close sparse prepare");
        }
      } else if (patch && chain->Recycling())
        Activate(*list.Get(), record.resource.Get());
      InitializeTexture(*list.Get(), record);
      // Undefined logical contents still have the COMMON layout assigned at resource creation.
      const auto original = record.logical_state == ResourceState::Undefined
                                ? ResourceState::Present
                                : record.logical_state;
      const auto transition = [&](ResourceState before, ResourceState after) {
        if (before == after)
          return;
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource = record.resource.Get();
        barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        barrier.Transition.StateBefore = ToState(before);
        barrier.Transition.StateAfter = ToState(after);
#if defined(__ID3D12GraphicsCommandList7_INTERFACE_DEFINED__)
        if (enhanced && !record.slice && !chain)
          detail::EmitEnhancedTextureBarrier(*enhanced.Get(), record.resource.Get(), before, after);
        else
#endif
          list->ResourceBarrier(1, &barrier);
      };
      const auto transfer = upload ? ResourceState::CopyDestination : ResourceState::CopySource;
      if (!copy)
        transition(original, transfer);
      D3D12_TEXTURE_COPY_LOCATION destination{};
      destination.pResource = readback.Get();
      destination.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
      destination.PlacedFootprint = footprint;
      D3D12_TEXTURE_COPY_LOCATION source{};
      source.pResource = record.resource.Get();
      source.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
      if (upload) {
        for (UINT i = 0; i < copies; ++i) {
          destination.PlacedFootprint = footprints[i];
          source.SubresourceIndex = record.base + (patch ? 0 : i);
          const auto area = patch ? chain->patches[i].region : record.coverage;
          if (patch)
            list->CopyTextureRegion(&source, area.x, area.y, 0, &destination, nullptr);
          else if (!i && !area.Full()) {
            const D3D12_BOX box{area.x, area.y, 0, area.x + area.width, area.y + area.height, 1};
            list->CopyTextureRegion(&source, area.x, area.y, 0, &destination, &box);
          } else
            list->CopyTextureRegion(&source, 0, 0, 0, &destination, nullptr);
        }
      } else
        list->CopyTextureRegion(&destination, 0, 0, 0, &source, nullptr);
      if (copy) {
        // COPY implicitly promotes COMMON to COPY_DEST and decays back at execution end.
        Check(device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, finish_allocator.Get(),
                                         nullptr, IID_PPV_ARGS(&finish)),
              "upload finish list");
        D3D12_RESOURCE_BARRIER b{};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition = {record.resource.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                        D3D12_RESOURCE_STATE_COMMON, ToState(original)};
        finish->ResourceBarrier(1, &b);
        Check(finish->Close(), "close upload transition");
      } else
        transition(transfer, original);
      Require(next_fence_ < UINT64_MAX - (prepare ? 2 : 1), "texture transfer fence exhausted");
      Check(list->Close(), "Close(texture readback)");
      ID3D12CommandList *native_list = list.Get();
      auto *uploadQueue = copy ? copy_queue_.Get() : PrepareNativeQueueLocked(QueueType::Graphics);
      if (patch) {
        auto *mappingQueue = prepare ? queue_.Get() : uploadQueue;
        D3D12_TILE_SHAPE shape{};
        device_->GetResourceTiling(record.resource.Get(), nullptr, nullptr, &shape, nullptr, 0,
                                   nullptr);
        Require(record.tiles && shape.WidthInTexels && shape.HeightInTexels,
                "invalid sparse patch");
        // Validate all pages and resolve extension blocks before the first
        // queue mutation. A mapping call addresses exactly one physical heap.
        constexpr auto batch = SampledUpload::MaxPatches;
        std::array<D3D12_TILED_RESOURCE_COORDINATE, batch> previous{}, starts{};
        std::array<UINT, batch> offsets{}, sizes{};
        std::array<ID3D12Heap *, batch> heaps{};
        UINT releases{};
        const auto coordinate = [&](SampledRegion box) {
          return D3D12_TILED_RESOURCE_COORDINATE{box.x / shape.WidthInTexels,
                                                 box.y / shape.HeightInTexels, 0, record.base};
        };
        for (UINT i = 0; i < copies; ++i) {
          const auto &item = chain->patches[i];
          Require(item.page && item.page <= record.pageCapacity, "invalid tile page");
          starts[i] = coordinate(item.region);
          const UINT page = item.page - 1;
          heaps[i] = record.tiles.Get();
          offsets[i] = record.tileCount + page;
          sizes[i] = 1;
          for (const auto &block : record.extensions) {
            if (page < block.first)
              break;
            heaps[i] = block.heap.Get();
            offsets[i] = page - block.first;
          }
          if (!item.release.Full())
            previous[releases++] = coordinate(item.release);
        }
        if (releases) {
          const D3D12_TILE_RANGE_FLAGS flag = D3D12_TILE_RANGE_FLAG_NULL;
          mappingQueue->UpdateTileMappings(record.resource.Get(), releases, previous.data(),
                                           nullptr, nullptr, 1, &flag, nullptr, &releases,
                                           D3D12_TILE_MAPPING_FLAG_NONE);
        }
        for (UINT first = 0; first < copies;) {
          auto end = first + 1;
          while (end < copies && heaps[first] == heaps[end])
            ++end;
          mappingQueue->UpdateTileMappings(record.resource.Get(), end - first,
                                           starts.data() + first, nullptr, heaps[first],
                                           end - first, nullptr, offsets.data() + first,
                                           sizes.data() + first, D3D12_TILE_MAPPING_FLAG_NONE);
          first = end;
        }
      } else if (record.tiles) {
        const bool partial = !record.coverage.Full();
        const UINT detail = partial ? record.region.NumTiles : 0;
        const D3D12_TILED_RESOURCE_COORDINATE starts[] = {{0, 0, 0, record.firstTileMip},
                                                          {0, 0, 0, record.firstTileMip + 1}};
        const UINT offset = 0;
        D3D12_TILED_RESOURCE_COORDINATE origins[] = {partial ? record.start : starts[0], starts[1]};
        const D3D12_TILE_REGION_SIZE tail{record.tileCount - detail, FALSE, 0, 0, 0};
        const D3D12_TILE_REGION_SIZE regions[] = {partial ? record.region : tail, tail};
        uploadQueue->UpdateTileMappings(record.resource.Get(), partial && tail.NumTiles ? 2 : 1,
                                        origins, regions, record.tiles.Get(), 1, nullptr, &offset,
                                        &record.tileCount, D3D12_TILE_MAPPING_FLAG_NONE);
      }
      // Use a distinct private graphics signal for the pre-copy handoff.
      // Reusing the final value could publish a completed upload before COPY.
      const auto ready = prepare ? ++next_fence_ : 0;
      accepted = true;
      record.initialize = false;
      ++record.revision;
      fence_value = ++next_fence_;
      if (deferred) {
        transfers_[upload_slot_] = {std::move(readback_charge),
                                    std::move(readback),
                                    std::move(allocator),
                                    std::move(list),
                                    fence_value,
                                    std::move(finish_allocator),
                                    std::move(finish),
                                    std::move(prepare)};
        upload_records_[upload_slot_] = &record;
        if (chain && chain->SparseRequested()) {
          if (record.tiles) {
            ++diagnostics_.sparse_mip_uploads;
            if (copy)
              ++diagnostics_.sparse_copy_queue_uploads;
          } else
            ++diagnostics_.dense_mip_fallbacks;
        }
        try {
          if (ready) {
            ID3D12CommandList *prepareList = transfers_[upload_slot_].prepare.Get();
            queue_->ExecuteCommandLists(1, &prepareList);
            Check(queue_->Signal(lane_fences_[0].Get(), ready), "signal sparse mappings");
            Check(uploadQueue->Wait(lane_fences_[0].Get(), ready), "wait for sparse mappings");
          }
          uploadQueue->ExecuteCommandLists(1, &native_list);
          if (copy) {
            Check(copy_queue_->Signal(lane_fences_[2].Get(), fence_value), "signal texture copy");
            Check(queue_->Wait(lane_fences_[2].Get(), fence_value), "wait for texture copy");
            ID3D12CommandList *transitionList = transfers_[upload_slot_].finish.Get();
            queue_->ExecuteCommandLists(1, &transitionList);
            ++diagnostics_.native_copy_queue_submissions;
          }
          SignalNativeLocked(QueueType::Graphics, fence_value);
        } catch (...) {
          timeline_failure_.store(true);
          throw DeviceLostError("failed to signal submitted texture upload");
        }
        return;
      }
      uploadQueue->ExecuteCommandLists(1, &native_list);
      SignalNativeLocked(QueueType::Graphics, fence_value);
    }
    WaitForFence(fence_value);
  } catch (...) {
    if (accepted && !deferred)
      WaitIdle();
    throw;
  }
  if (upload)
    return;
  void *mapped{};
  const D3D12_RANGE range{0, static_cast<SIZE_T>(total)};
  Check(readback->Map(0, &range, &mapped), "Map(texture readback)");
  for (std::uint32_t row = 0; row < height; ++row)
    std::memcpy(data.data() + static_cast<std::size_t>(row * row_bytes),
                static_cast<const std::byte *>(mapped) + footprint.Offset +
                    static_cast<std::uint64_t>(row) * footprint.Footprint.RowPitch,
                static_cast<std::size_t>(row_bytes));
  const D3D12_RANGE written{0, 0};
  readback->Unmap(0, &written);
  std::lock_guard lock{mutex_};
  ++diagnostics_.readbacks;
}

void D3D12Device::ReadBufferForTesting(BufferHandle buffer, std::uint64_t offset,
                                       std::span<std::byte> data) {
  WaitIdle();
  detail::GpuPages::Lease readback_charge;
  ComPtr<ID3D12Resource> readback;
  ComPtr<ID3D12CommandAllocator> allocator;
  ComPtr<ID3D12GraphicsCommandList> list;
  std::uint64_t fence_value{};
  {
    std::lock_guard lock{mutex_};
    auto &record = ValidateBufferLocked(buffer);
    Require(offset <= record.descriptor.size && data.size() <= record.descriptor.size - offset,
            "D3D12 buffer readback exceeds allocation");
    if (data.empty())
      return;

    D3D12_HEAP_PROPERTIES readback_heap{};
    readback_heap.Type = D3D12_HEAP_TYPE_READBACK;
    readback_heap.CreationNodeMask = 1;
    readback_heap.VisibleNodeMask = 1;
    D3D12_RESOURCE_DESC readback_description{};
    readback_description.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    readback_description.Width = data.size();
    readback_description.Height = 1;
    readback_description.DepthOrArraySize = 1;
    readback_description.MipLevels = 1;
    readback_description.SampleDesc.Count = 1;
    readback_description.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    readback_charge = ChargeAuxiliary(readback_description);
    Check(device_->CreateCommittedResource(&readback_heap, D3D12_HEAP_FLAG_NONE,
                                           &readback_description, D3D12_RESOURCE_STATE_COPY_DEST,
                                           nullptr, IID_PPV_ARGS(&readback)),
          "CreateCommittedResource(readback)");
    Check(device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)),
          "CreateCommandAllocator(readback)");
    Check(device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr,
                                     IID_PPV_ARGS(&list)),
          "CreateCommandList(readback)");

    const auto transition = [&](D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
      if (before == after)
        return;
      D3D12_RESOURCE_BARRIER barrier{};
      barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
      barrier.Transition.pResource = record.gpu_resource.Get();
      barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
      barrier.Transition.StateBefore = before;
      barrier.Transition.StateAfter = after;
      list->ResourceBarrier(1, &barrier);
    };

    // Build the readback privately as well: a Close/allocation failure must not consume
    // pending upload data. Resource state is committed only after ExecuteCommandLists.
    auto state = record.gpu_state;
    if (record.upload_dirty) {
      if (record.slice && !record.last_use)
        Activate(*list.Get(), record.gpu_resource.Get());
      transition(state, D3D12_RESOURCE_STATE_COPY_DEST);
      state = D3D12_RESOURCE_STATE_COPY_DEST;
      list->CopyResource(record.gpu_resource.Get(), record.resource.Get());
    }
    transition(state, D3D12_RESOURCE_STATE_COPY_SOURCE);
    list->CopyBufferRegion(readback.Get(), 0, record.gpu_resource.Get(), offset, data.size());
    Check(list->Close(), "ID3D12GraphicsCommandList::Close(readback)");
    ID3D12CommandList *native_list = list.Get();
    PrepareNativeQueueLocked(QueueType::Graphics)->ExecuteCommandLists(1, &native_list);
    record.gpu_state = D3D12_RESOURCE_STATE_COMMON;
    record.upload_dirty = false;
    ++record.revision;
    fence_value = ++next_fence_;
    if (record.slice) {
      record.last_use = fence_value;
      record.lane = 0;
    }
    SignalNativeLocked(QueueType::Graphics, fence_value);
  }
  WaitForFence(fence_value);
  void *mapped{};
  D3D12_RANGE read_range{0, data.size()};
  Check(readback->Map(0, &read_range, &mapped), "Map(readback)");
  std::memcpy(data.data(), mapped, data.size());
  readback->Unmap(0, nullptr);
  std::lock_guard lock{mutex_};
  ++diagnostics_.readbacks;
}
} // namespace

std::unique_ptr<Device> CreateDirect3D12Device(const DeviceCreationOptions &options) {
  return std::make_unique<D3D12Device>(options);
}
} // namespace nexora::rhi
