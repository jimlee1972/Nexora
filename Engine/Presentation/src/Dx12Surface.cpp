#if !defined(_WIN32)
#error "Dx12Surface.cpp is only built on Windows"
#endif
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include "AtlasUpload.h"
#include "GpuTiming.h"
#include "NativeSubmissionCounters.h"
#include "Nexora/Presentation/Surface.h"
#include "Nexora/Presentation/TwoDBloom.h"
#include "PbrMaterialUpload.h"
#include "SceneGeometryResidency.h"
#include "SceneGeometryUploadKey.h"
#include "SceneInstanceUpload.h"
#include "ScenePbrHlslShaders.h"
#include "SceneSkinHlsl.h"
#include "SceneTextureMipmaps.h"
#include "SceneToneHlslShaders.h"
#include "SceneUiComposition.h"
#include "SceneViewAdmission.h"
#include "SparseAtlas.h"
#include "SpriteMaskNativeShaders.h"
#include "StagedUploadAllocation.h"
#include "SurfaceMemory.h"
#include "TexturePages.h"
#include "ToneParametersUpload.h"
#include "ToneVertexUpload.h"
#include "TwoDEffectsProfiling.h"
#include "TwoDLinearHlslShaders.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <windows.h>
#include <wrl/client.h>
#ifdef NEXORA_HAS_NVPERF
#include "Dx12NvPerf.h"
#endif
#if defined(NEXORA_HAS_NVIDIA_GPM) || defined(NEXORA_HAS_INTEL_IGCL)
#include "Dx12DeviceCounters.h"
#endif
#ifdef NEXORA_HAS_AMD_GPA
#include "Dx12Performance.h"
#endif

namespace Nexora::Presentation {
std::unique_ptr<ISurface> CreateVulkanSurface(const SurfaceDescriptor &, Window::IWindowSystem &);
namespace {
using Microsoft::WRL::ComPtr;
constexpr UINT kMaximumFrames = 3;
struct Dx12MeshAllocation final {
  ComPtr<ID3D12Resource> buffer;
  explicit operator bool() const noexcept { return buffer.Get() != nullptr; }
};
class Dx12Surface final : public detail::BudgetedSurface {
  std::uint64_t capacity_{};
  // ID3D12Object retains its private interface until the last COM reference goes away.
  class Charge final : public IUnknown {
    std::atomic<ULONG> references_{1};
    std::shared_ptr<void> lease_;

  public:
    explicit Charge(std::shared_ptr<void> lease) : lease_(std::move(lease)) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **out) override {
      if (!out)
        return E_POINTER;
      *out = nullptr;
      if (!IsEqualIID(iid, __uuidof(IUnknown)))
        return E_NOINTERFACE;
      *out = static_cast<IUnknown *>(this);
      AddRef();
      return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++references_; }
    ULONG STDMETHODCALLTYPE Release() override {
      auto count = --references_;
      if (!count)
        delete this;
      return count;
    }
  };
  HRESULT CreateResource(const D3D12_HEAP_PROPERTIES *heap, D3D12_HEAP_FLAGS flags,
                         const D3D12_RESOURCE_DESC *desc, D3D12_RESOURCE_STATES state,
                         const D3D12_CLEAR_VALUE *clear, REFIID iid, void **out,
                         std::source_location site = std::source_location::current()) {
    if (!gpuMemory_.Enabled())
      return device_->CreateCommittedResource(heap, flags, desc, state, clear, iid, out);
    *out = nullptr;
    detail::SurfaceMemory::Lease lease;
    const auto bytes = device_->GetResourceAllocationInfo(0, 1, desc).SizeInBytes;
    if (bytes == UINT64_MAX ||
        !gpuMemory_.Reserve(bytes, lease, heap->Type == D3D12_HEAP_TYPE_DEFAULT, site))
      return E_OUTOFMEMORY;
    ComPtr<ID3D12Resource> resource;
    auto result =
        device_->CreateCommittedResource(heap, flags, desc, state, clear, IID_PPV_ARGS(&resource));
    if (FAILED(result))
      return result;
    result = Hold(resource.Get(), std::move(lease));
    return FAILED(result) ? result : resource->QueryInterface(iid, out);
  }
  static HRESULT Hold(ID3D12Resource *resource, std::shared_ptr<void> owner) {
    static constexpr GUID key{
        0x910432db, 0x72cf, 0x4cf8, {0x84, 0x27, 0x30, 0x54, 0xb3, 0x91, 0x28, 0x61}};
    ComPtr<IUnknown> token;
    token.Attach(new (std::nothrow) Charge(std::move(owner)));
    return token ? resource->SetPrivateDataInterface(key, token.Get()) : E_OUTOFMEMORY;
  }
  void RefreshBudget() {
    if (!gpuMemory_.Automatic())
      return;
    DXGI_QUERY_VIDEO_MEMORY_INFO info{};
    if (memoryAdapter_ &&
        SUCCEEDED(memoryAdapter_->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info)))
      gpuMemory_.Refresh(info.Budget, info.CurrentUsage, true);
    else
      gpuMemory_.Refresh(capacity_, 0, false);
  }

#include "TwoDLinearDx12.inl"
public:
  bool PrepareSceneSkinning() override {
    if (!OnThread() || srgbUiOutput_ || !device_ || !scenePipeline_)
      return false;
    if (skinAttempted_)
      return skinPipeline_.Get() != nullptr;
    skinAttempted_ = true;
    D3D12_ROOT_PARAMETER params[5]{};
    for (UINT i = 0; i < 3; ++i) {
      params[i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
      params[i].Descriptor.ShaderRegister = i;
    }
    params[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
    params[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[4].Constants.Num32BitValues = 1;
    D3D12_ROOT_SIGNATURE_DESC root{};
    root.NumParameters = 5;
    root.pParameters = params;
    ComPtr<ID3DBlob> signature, shader;
    if (FAILED(D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1, &signature,
                                           nullptr)) ||
        FAILED(device_->CreateRootSignature(0, signature->GetBufferPointer(),
                                            signature->GetBufferSize(),
                                            IID_PPV_ARGS(&skinRoot_))) ||
        FAILED(D3DCompile(detail::skinHlsl, sizeof(detail::skinHlsl), "SceneSkin", nullptr, nullptr,
                          "main", "cs_5_0", D3DCOMPILE_ENABLE_STRICTNESS, 0, &shader, nullptr)))
      return false;
    D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
    desc.pRootSignature = skinRoot_.Get();
    desc.CS = {shader->GetBufferPointer(), shader->GetBufferSize()};
    if (FAILED(device_->CreateComputePipelineState(&desc, IID_PPV_ARGS(&skinPipeline_))))
      return false;
    InitializeSkinQueue();
    return true;
  }
  bool SupportsSceneGeometryResidency() const noexcept override { return !srgbUiOutput_; }
  bool SupportsBoundedSceneViews() const noexcept override { return !srgbUiOutput_; }
  Dx12Surface(const SurfaceDescriptor &d, Window::IWindowSystem &windows)
      : renderThread_(std::this_thread::get_id()),
        window_(static_cast<HWND>(windows.NativeHandle(d.window))), width_(d.width),
        height_(d.height), frames_(d.framesInFlight), mode_(d.presentMode),
        gpuTimingEnabled_(d.enableGpuTiming), srgbUiOutput_(d.srgbUiOutput) {
    diagnostics_.uiTargetEncodesSrgb = srgbUiOutput_;
    if (!window_ || frames_ < 2 || frames_ > kMaximumFrames || d.colorSpace != ColorSpace::Srgb)
      return;
    UINT flags = 0;
    if (SUCCEEDED(CreateDXGIFactory2(flags, IID_PPV_ARGS(&factory_)))) {
      BOOL tearing = FALSE;
      allowTearing_ = SUCCEEDED(factory_->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING,
                                                              &tearing, sizeof(tearing))) &&
                      tearing;
    }
    ComPtr<IDXGIAdapter1> adapter;
    for (UINT i = 0; factory_ && factory_->EnumAdapters1(i, &adapter) != DXGI_ERROR_NOT_FOUND;
         ++i) {
      DXGI_ADAPTER_DESC1 desc{};
      adapter->GetDesc1(&desc);
      if (!(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) &&
          SUCCEEDED(
              D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device_))))
        break;
      adapter.Reset();
    }
    if (!device_ && factory_) {
      diagnostics_.softwareRasterizer = true;
      factory_->EnumWarpAdapter(IID_PPV_ARGS(&adapter));
      D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device_));
    }
    if (device_ && adapter) {
      adapter.As(&memoryAdapter_);
      DXGI_ADAPTER_DESC1 desc{};
      if (SUCCEEDED(adapter->GetDesc1(&desc))) {
        capacity_ = desc.DedicatedVideoMemory ? desc.DedicatedVideoMemory : desc.SharedSystemMemory;
        auto &identity = diagnostics_.device;
        if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, desc.Description, -1,
                                 identity.name.data(), static_cast<int>(identity.name.size()),
                                 nullptr, nullptr))
          identity.name.fill(0);
        identity.vendorId = desc.VendorId;
        identity.deviceId = desc.DeviceId;
        identity.deviceIdsAvailable = true;
        diagnostics_.softwareRasterizer = (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0;
        LARGE_INTEGER version{};
        if (SUCCEEDED(adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &version))) {
          identity.driverVersion = static_cast<std::uint64_t>(version.QuadPart);
          identity.driverVersionFormat = DriverVersionFormat::DxgiUmd;
        }
      }
    }
    if (!device_ || !gpuMemory_.Configure(d.gpuMemory))
      return;
    D3D12_FEATURE_DATA_D3D12_OPTIONS options{};
    sparseAtlases_.Configure(d.gpuMemory.sparseAtlases,
                             d.gpuMemory.sparseAtlases &&
                                 SUCCEEDED(device_->CheckFeatureSupport(
                                     D3D12_FEATURE_D3D12_OPTIONS, &options, sizeof(options))) &&
                                 options.TiledResourcesTier >= D3D12_TILED_RESOURCES_TIER_2);
    if (gpuMemory_.Automatic()) {
      const auto luid = device_->GetAdapterLuid();
      gpuMemory_.Join(nexora::rhi::SharedGpuBudget(nexora::rhi::GpuAdapterKey::Luid(&luid)));
    }
    RefreshBudget();
    const auto beforeDevice = gpuMemory_.Usage();
    if (!gpuMemory_.Images(width_, height_, frames_))
      return;
    D3D12_COMMAND_QUEUE_DESC q{};
    if (!device_ || FAILED(device_->CreateCommandQueue(&q, IID_PPV_ARGS(&queue_))))
      return;
    if (FAILED(device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_))))
      return;
    q.Type = D3D12_COMMAND_LIST_TYPE_COPY;
    if (SUCCEEDED(device_->CreateCommandQueue(&q, IID_PPV_ARGS(&copyQueue_))) &&
        SUCCEEDED(device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&copyFence_)))) {
      for (auto &allocator : copyAllocators_)
        if (FAILED(device_->CreateCommandAllocator(q.Type, IID_PPV_ARGS(&allocator))))
          copyQueue_.Reset();
      if (copyQueue_ &&
          (FAILED(device_->CreateCommandList(0, q.Type, copyAllocators_[0].Get(), nullptr,
                                             IID_PPV_ARGS(&copyCommands_))) ||
           FAILED(copyCommands_->Close())))
        copyQueue_.Reset();
    } else
      copyQueue_.Reset();
    event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!event_)
      return;
    D3D12_DESCRIPTOR_HEAP_DESC hd{};
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    hd.NumDescriptors = frames_;
    if (FAILED(device_->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&heap_))))
      return;
    increment_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    D3D12_DESCRIPTOR_HEAP_DESC dsvHeapDesc{};
    dsvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
    dsvHeapDesc.NumDescriptors = frames_ * 2;
    if (FAILED(device_->CreateDescriptorHeap(&dsvHeapDesc, IID_PPV_ARGS(&dsvHeap_))))
      return;
    dsvIncrement_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
    for (UINT i = 0; i < frames_; ++i)
      if (FAILED(device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                                                 IID_PPV_ARGS(&allocators_[i]))))
        return;
    if (FAILED(device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocators_[0].Get(),
                                          nullptr, IID_PPV_ARGS(&commands_))))
      return;
    commands_->Close();
    if (sparseAtlases_.Supported())
      CreateQueryStorage(D3D12_QUERY_HEAP_TYPE_OCCLUSION, frames_ * Visibility::Limit,
                         visibilityHeap_, visibilityData_);
    if (gpuTimingEnabled_)
      InitializeGpuTiming();
    gpuMemory_.Calibrate(false, beforeDevice, [&] { RefreshBudget(); });
    if (!CreateSwapchain(width_, height_))
      return;
    RefreshBudget();
    const auto beforePipelines = gpuMemory_.Usage();
    valid_ = CreateUiResources() && CreateSceneResources();
    if (valid_)
      gpuMemory_.Calibrate(true, beforePipelines, [&] { RefreshBudget(); });
    if (valid_)
      diagnostics_.negotiatedPresentMode = mode_;
  }
  ~Dx12Surface() override { DrainAndDestroy(); }
  std::thread::id RenderThread() const noexcept override { return renderThread_; }
  SurfaceStatus NotifyWindowExtent(uint32_t w, uint32_t h) noexcept override {
    pendingWidth_.store(w);
    pendingHeight_.store(h);
    dirty_.store(true);
    return (!w || !h) ? SurfaceStatus::ZeroExtent : SurfaceStatus::Ready;
  }
  SurfaceStatus Acquire() override {
    if (!OnThread())
      return SurfaceStatus::WrongThread;
    if (!valid_)
      return gpuMemory_.Usage().refusals ? SurfaceStatus::BudgetExceeded
                                         : SurfaceStatus::Unsupported;
    if (destroyed_)
      return SurfaceStatus::SurfaceLost;
    if (acquired_)
      return SurfaceStatus::InvalidDescriptor;
    RefreshBudget();
    if (const auto recovery = gpuMemory_.Recover([&] {
          const auto completed = fence_->GetCompletedValue();
          if (completed == UINT64_MAX)
            return SurfaceStatus::DeviceLost;
          if (completed < *std::max_element(fenceValues_.begin(), fenceValues_.end()))
            return SurfaceStatus::BudgetExceeded;
          ResetTwoDLinearFrames();
          meshResidency_.Clear(diagnostics_.sceneGeometryResidency);
          for (UINT i = 0; i < frames_; ++i) {
            ResetSceneTargets(i);
            retired_[i].clear();
            spriteMasks_[i].clear();
            uiUploads_[i].Reset();
            uiUploadCapacity_[i] = 0;
            for (auto &upload : sceneUploads_[i]) {
              upload.allocation.Reset();
              upload.output.Reset();
              upload.skinned = false;
              upload.geometry.Clear(diagnostics_.sceneGeometryUploadCache);
              upload.capacity = 0;
            }
          }
          return SurfaceStatus::Ready;
        });
        recovery != SurfaceStatus::Ready)
      return recovery;
    if (auto s = ApplyResize(); s != SurfaceStatus::Ready)
      return s;
    if (!gpuMemory_.AdmitFrame())
      return SurfaceStatus::BudgetExceeded;
    // Presentation readiness and GPU completion protect different parts of the frame.
    // Admit VSync CPU work before it can accumulate behind queued presents/resource drains.
    // A never-shown swapchain must be allowed to draw its first frame before
    // becoming visible. There is no compositor presentation to wait for yet.
    if (frameReady_ && (diagnostics_.acquiredFrames != 0 || IsWindowVisible(window_))) {
      for (;;) {
        const auto wait = WaitForSingleObject(frameReady_, 100);
        if (wait == WAIT_OBJECT_0)
          break;
        if (FAILED(device_->GetDeviceRemovedReason()))
          return SurfaceStatus::DeviceLost;
        if (wait != WAIT_TIMEOUT)
          return SurfaceStatus::SurfaceLost;
      }
      ++diagnostics_.fenceWaits;
    }
    frame_ = swapchain_->GetCurrentBackBufferIndex();
    if (fenceValues_[frame_] && fence_->GetCompletedValue() < fenceValues_[frame_]) {
      if (FAILED(fence_->SetEventOnCompletion(fenceValues_[frame_], event_)) ||
          WaitForSingleObject(event_, INFINITE) != WAIT_OBJECT_0)
        return SurfaceStatus::DeviceLost;
      ++diagnostics_.fenceWaits;
    }
    if (fence_->GetCompletedValue() == UINT64_MAX)
      return SurfaceStatus::DeviceLost;
    CollectGpuTiming(frame_);
    visibility_[frame_] = {};
    CollectTwoDEffects(twoDLinearFrames_[frame_]);
    twoDLinearRecorded_ = false;
    const auto meshTime = meshResidency_.BeginFrame(
        gpuMemory_.Enabled(),
        [&]() {
          const auto done = fence_->GetCompletedValue();
          return done != UINT64_MAX &&
                 std::all_of(fenceValues_.begin(), fenceValues_.begin() + frames_,
                             [&](auto v) { return v <= done; });
        },
        WriteMesh);
    retired_[frame_].clear();
    spriteMasks_[frame_].clear();
    spriteMaskDescriptorUse_[frame_] = 0;
    freeUiDescriptors_.insert(freeUiDescriptors_.end(), retiredUiDescriptors_[frame_].begin(),
                              retiredUiDescriptors_[frame_].end());
    retiredUiDescriptors_[frame_].clear();
    copying_ = false;
    sparseCopy_ = preparingSparse_ = false;
    computing_ = false;
    skinTimed_[frame_] = false;
    if (FAILED(allocators_[frame_]->Reset()) ||
        FAILED(commands_->Reset(allocators_[frame_].Get(), nullptr)))
      return SurfaceStatus::DeviceLost;
    if (gpuQueries_ && gpuReadback_)
      commands_->EndQuery(gpuQueries_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 2 * frame_);
#ifdef NEXORA_HAS_AMD_GPA
    performance_.Begin(frame_, commands_.Get());
#endif
    if (captureId_ && timingSequence_ != UINT64_MAX) {
      const auto label =
          detail::CaptureLabel(SurfaceBackend::Dx12, captureId_, timingSequence_ + 1, pixAttached_);
      submissionCounters_.Begin(frame_, timingSequence_ + 1, commands_.Get());
      // Legacy ANSI event metadata, readable without a PIX runtime dependency.
      commands_->BeginEvent(1, label.data(), static_cast<UINT>(std::strlen(label.data()) + 1));
    }
    graphicsStats_.Begin(commands_.Get(), frame_);
    CompactTextures(meshTime);
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition = {buffers_[frame_].Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                    D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET};
    commands_->ResourceBarrier(1, &b);
    auto rtv = heap_->GetCPUDescriptorHandleForHeapStart();
    rtv.ptr += SIZE_T(frame_) * increment_;
    constexpr float color[] = {0.04f, 0.08f, 0.16f, 1};
    commands_->ClearRenderTargetView(rtv, color, 0, nullptr);
    if (dsvHeap_) {
      auto dsv = dsvHeap_->GetCPUDescriptorHandleForHeapStart();
      dsv.ptr += SIZE_T(frame_) * dsvIncrement_;
      commands_->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
    }
    ++diagnostics_.acquiredFrames;
    sceneUi_.Begin(diagnostics_.acquiredFrames);
    acquired_ = true;
    sceneDrawn_ = sceneOffscreen_ = sceneComposited_ = uiDrawn_ = compositeDrawn_ = false;
    sceneViews_.Reset();
    sceneViewSlot_ = 0;
    return SurfaceStatus::Ready;
  }
  SurfaceStatus RecordPixels(std::span<const std::byte> pixels, std::uint32_t width,
                             std::uint32_t height) override {
    if (!OnThread())
      return SurfaceStatus::WrongThread;
    if (!acquired_ || sceneDrawn_ || uiDrawn_ || compositeDrawn_ || width != width_ ||
        height != height_ || pixels.size() != static_cast<std::size_t>(width) * height * 4U)
      return SurfaceStatus::InvalidDescriptor;
    const UINT rowPitch = width * 4U;
    const UINT alignedPitch = (rowPitch + D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1) &
                              ~(D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1);
    D3D12_HEAP_PROPERTIES uploadHeap{};
    uploadHeap.Type = D3D12_HEAP_TYPE_UPLOAD;
    uploadHeap.CreationNodeMask = 1;
    uploadHeap.VisibleNodeMask = 1;
    D3D12_RESOURCE_DESC stagingDesc{};
    stagingDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    stagingDesc.Width = static_cast<UINT64>(alignedPitch) * height;
    stagingDesc.Height = 1;
    stagingDesc.DepthOrArraySize = 1;
    stagingDesc.MipLevels = 1;
    stagingDesc.SampleDesc.Count = 1;
    stagingDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> staging;
    if (FAILED(CreateResource(&uploadHeap, D3D12_HEAP_FLAG_NONE, &stagingDesc,
                              D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&staging))))
      return SurfaceStatus::DeviceLost;
    void *mapped = nullptr;
    D3D12_RANGE noRead{0, 0};
    if (FAILED(staging->Map(0, &noRead, &mapped)))
      return SurfaceStatus::DeviceLost;
    for (std::uint32_t row = 0; row < height; ++row)
      std::memcpy(static_cast<std::byte *>(mapped) + static_cast<std::size_t>(row) * alignedPitch,
                  pixels.data() + static_cast<std::size_t>(row) * rowPitch, rowPitch);
    staging->Unmap(0, nullptr);
    D3D12_RESOURCE_BARRIER toCopyDest{};
    toCopyDest.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    toCopyDest.Transition = {buffers_[frame_].Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                             D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_DEST};
    commands_->ResourceBarrier(1, &toCopyDest);
    D3D12_TEXTURE_COPY_LOCATION destination{};
    destination.pResource = buffers_[frame_].Get();
    destination.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    D3D12_TEXTURE_COPY_LOCATION source{};
    source.pResource = staging.Get();
    source.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    source.PlacedFootprint.Footprint = {DXGI_FORMAT_R8G8B8A8_UNORM, width, height, 1, alignedPitch};
    commands_->CopyTextureRegion(&destination, 0, 0, 0, &source, nullptr);
    D3D12_RESOURCE_BARRIER toRenderTarget{};
    toRenderTarget.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    toRenderTarget.Transition = {buffers_[frame_].Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                                 D3D12_RESOURCE_STATE_COPY_DEST,
                                 D3D12_RESOURCE_STATE_RENDER_TARGET};
    commands_->ResourceBarrier(1, &toRenderTarget);
    retired_[frame_].push_back(staging);
    compositeDrawn_ = true;
    return SurfaceStatus::Ready;
  }
  SurfaceStatus Present() override {
    if (!OnThread())
      return SurfaceStatus::WrongThread;
    if (!acquired_)
      return SurfaceStatus::OutOfDate;
    if (sceneOffscreen_ && !sceneComposited_)
      return SurfaceStatus::InvalidDescriptor;
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition = {buffers_[frame_].Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                    D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT};
    commands_->ResourceBarrier(1, &b);
    FinishMaps(visibility_[frame_]);
    graphicsStats_.End(commands_.Get(), frame_);
    if (captureId_ && timingSequence_ != UINT64_MAX)
      commands_->EndEvent();
    submissionCounters_.End(frame_, commands_.Get());
#ifdef NEXORA_HAS_AMD_GPA
    performance_.EndList();
#endif
    if (visibility_[frame_].count) {
      const auto first = frame_ * Visibility::Limit;
      commands_->ResolveQueryData(visibilityHeap_.Get(), D3D12_QUERY_TYPE_BINARY_OCCLUSION, first,
                                  visibility_[frame_].count, visibilityData_.Get(),
                                  first * sizeof(std::uint64_t));
    }
    if (gpuQueries_ && gpuReadback_) {
      commands_->EndQuery(gpuQueries_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 2 * frame_ + 1);
      commands_->ResolveQueryData(gpuQueries_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 2 * frame_, 2,
                                  gpuReadback_.Get(), 2 * frame_ * sizeof(std::uint64_t));
    }
    if (FAILED(commands_->Close()))
      return SurfaceStatus::DeviceLost;
    if (gpuTimingEnabled_)
      timingSubmittedAt_[frame_] = std::chrono::steady_clock::now();
    ID3D12CommandList *l[] = {commands_.Get()};
    if (sparseCopy_) {
      // Queue all sparse mappings and transitions ahead of the copy wait.
      // The later graphics slot fence covers both lists and their allocators.
      if (preparingSparse_) {
        if (FAILED(sparsePrepare_->Close()))
          return SurfaceStatus::DeviceLost;
        ID3D12CommandList *batch = sparsePrepare_.Get();
        queue_->ExecuteCommandLists(1, &batch);
      }
      if (FAILED(queue_->Signal(fence_.Get(), ++fenceValue_)) ||
          FAILED(copyQueue_->Wait(fence_.Get(), fenceValue_)))
        return SurfaceStatus::DeviceLost;
    }
    computeTimed_[frame_] = computing_;
    if (computing_) {
      if (computeQueries_) {
        const auto first = 2 * frame_;
        computeCommands_->EndQuery(computeQueries_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, first + 1);
        computeCommands_->ResolveQueryData(computeQueries_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, first,
                                           2, computeReadback_.Get(),
                                           first * sizeof(std::uint64_t));
      }
      computeStats_.End(computeCommands_.Get(), frame_);
      if (FAILED(computeCommands_->Close()))
        return SurfaceStatus::DeviceLost;
      ID3D12CommandList *batch = computeCommands_.Get();
      computeQueue_->ExecuteCommandLists(1, &batch);
      // The slot fence on graphics also covers this submission. Earlier graphics
      // lists can overlap this frame's deformation without a host-side wait.
      if (FAILED(computeQueue_->Signal(computeFence_.Get(), ++computeValue_)) ||
          FAILED(queue_->Wait(computeFence_.Get(), computeValue_)))
        return SurfaceStatus::DeviceLost;
    }
    copyTimed_[frame_] = copying_;
    if (copying_) {
      if (copyQueries_) {
        copyCommands_->EndQuery(copyQueries_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 2 * frame_ + 1);
        copyCommands_->ResolveQueryData(copyQueries_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 2 * frame_,
                                        2, copyReadback_.Get(), 2 * frame_ * sizeof(std::uint64_t));
      }
      if (FAILED(copyCommands_->Close()))
        return SurfaceStatus::DeviceLost;
      ID3D12CommandList *copy = copyCommands_.Get();
      copyQueue_->ExecuteCommandLists(1, &copy);
      if (FAILED(copyQueue_->Signal(copyFence_.Get(), ++copyValue_)) ||
          FAILED(queue_->Wait(copyFence_.Get(), copyValue_)))
        return SurfaceStatus::DeviceLost;
    }
#ifdef NEXORA_HAS_NVPERF
    nvPerf_.Begin(timingSequence_ + 1);
#endif
    queue_->ExecuteCommandLists(1, l);
#ifdef NEXORA_HAS_NVPERF
    nvPerf_.End();
#endif
#ifdef NEXORA_HAS_AMD_GPA
    performance_.Submitted(frame_);
#endif
    auto hr = swapchain_->Present(
        mode_ == PresentMode::VSync ? 1 : 0,
        mode_ == PresentMode::Immediate && allowTearing_ ? DXGI_PRESENT_ALLOW_TEARING : 0);
    diagnostics_.lastPlatformResult = hr;
    acquired_ = false;
    // Every submitted list is fenced even when DXGI reports occlusion or a presentation error.
    fenceValues_[frame_] = ++fenceValue_;
    if (FAILED(queue_->Signal(fence_.Get(), fenceValue_)))
      return SurfaceStatus::DeviceLost;
    visibility_[frame_].submitted = true;
    timingSequences_[frame_] =
        !gpuTimingEnabled_ || timingSequence_ == UINT64_MAX ? 0 : ++timingSequence_;
    diagnostics_.lastSubmission = gpuTimingEnabled_ ? timingSequence_ : 0;
    // Finish the initial hidden draw before the application reveals the HWND.
    // DXGI may report OCCLUDED for a hidden swapchain even though its GPU list
    // was submitted. Do not retry a hidden VSync Acquire waiting for scanout.
    if (diagnostics_.acquiredFrames == 1 && !IsWindowVisible(window_) && SUCCEEDED(hr)) {
      if (fence_->GetCompletedValue() < fenceValue_) {
        if (FAILED(fence_->SetEventOnCompletion(fenceValue_, event_)) ||
            WaitForSingleObject(event_, INFINITE) != WAIT_OBJECT_0)
          return SurfaceStatus::DeviceLost;
        ++diagnostics_.fenceWaits;
      }
    }
    if (hr == DXGI_STATUS_OCCLUDED)
      return SurfaceStatus::Occluded;
    if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET)
      return SurfaceStatus::DeviceLost;
    if (FAILED(hr))
      return SurfaceStatus::SurfaceLost;
    ++diagnostics_.presentedFrames;
    return SurfaceStatus::Ready;
  }
  std::optional<SceneTextureReference> SceneTexture() const noexcept override {
    if (!OnThread() || !acquired_ || !sceneOffscreen_ || sceneHdr_ || sceneComposited_ || uiDrawn_)
      return {};
    return sceneUi_.Reference();
  }
  SurfaceStatus RecordUi(const UiDrawData &drawData) override {
    if (!OnThread())
      return SurfaceStatus::WrongThread;
    if (!acquired_ || uiDrawn_ || compositeDrawn_ || drawData.vertices.empty() ||
        drawData.indices.empty())
      return SurfaceStatus::InvalidDescriptor;
    if (!ValidateSpriteInstances(drawData))
      return SurfaceStatus::InvalidDescriptor;
    const auto scenePlan = sceneUi_.Validate(drawData, width_, height_);
    if (!scenePlan.valid || ((sceneOffscreen_ && !sceneComposited_) && !scenePlan.sampled) ||
        (scenePlan.sampled && (!sceneOffscreen_ || sceneHdr_ || sceneComposited_)))
      return SurfaceStatus::InvalidDescriptor;
    if (!twoDLinearRecorded_)
      ResetTwoDLinearFrame(twoDLinearFrames_[frame_]);
    for (const auto &upload : drawData.textureUploads) {
      const auto previous = uiTextures_.find(upload.textureId);
      if (previous != uiTextures_.end() && previous->second.immutable &&
          (!upload.immutable || previous->second.width != upload.width ||
           previous->second.height != upload.height || previous->second.nearest != upload.nearest))
        return SurfaceStatus::InvalidDescriptor;
    }
    if (!PrepareSparseAtlases({drawData, {}}))
      return SurfaceStatus::DeviceLost;
    for (const auto &upload : drawData.textureUploads)
      if (!UploadUiTexture(upload))
        return SurfaceStatus::DeviceLost;
    if (!SpriteMaskTexturesAvailable(drawData.commands))
      return SurfaceStatus::InvalidDescriptor;
    auto *maskPass = CreateSpriteMaskPass(drawData.commands);
    if (!maskPass)
      return SurfaceStatus::DeviceLost;
    const auto vertices = std::as_bytes(drawData.vertices);
    const auto instances = std::as_bytes(drawData.spriteInstances);
    const auto instanceOffset = (vertices.size() + drawData.indices.size() + 3U) & ~std::size_t(3);
    const auto required = instanceOffset + instances.size();
    if (!EnsureUiUpload(required))
      return SurfaceStatus::DeviceLost;
    void *mapped = nullptr;
    D3D12_RANGE noRead{0, 0};
    if (FAILED(uiUploads_[frame_]->Map(0, &noRead, &mapped)))
      return SurfaceStatus::DeviceLost;
    std::memcpy(mapped, vertices.data(), vertices.size());
    std::memcpy(static_cast<std::byte *>(mapped) + vertices.size(), drawData.indices.data(),
                drawData.indices.size());
    if (!instances.empty())
      std::memcpy(static_cast<std::byte *>(mapped) + instanceOffset, instances.data(),
                  instances.size());
    uiUploads_[frame_]->Unmap(0, nullptr);
    diagnostics_.spriteInstanceUploadBytes += instances.size();
    for (std::size_t view = 0; view < scenePlan.views.size(); ++view)
      if (scenePlan.views[view]) {
        auto &color = view ? secondarySceneColors_[frame_] : sceneColors_[frame_];
        auto &state = view ? secondarySceneTargetStates_[frame_] : sceneTargetStates_[frame_];
        TransitionSceneTarget(color.Get(), state.colorState,
                              D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
      }
    auto rtv = heap_->GetCPUDescriptorHandleForHeapStart();
    rtv.ptr += SIZE_T(frame_) * increment_;
    commands_->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
    commands_->SetGraphicsRootSignature(uiRootSignature_.Get());
    commands_->SetPipelineState(uiPipeline_.Get());
    ID3D12DescriptorHeap *heaps[] = {uiDescriptors_.Get()};
    commands_->SetDescriptorHeaps(1, heaps);
    const float transform[4] = {2.0F / static_cast<float>(width_),
                                -2.0F / static_cast<float>(height_), -1.0F, 1.0F};
    commands_->SetGraphicsRoot32BitConstants(0, 4, transform, 0);
    const D3D12_VIEWPORT viewport{0, 0, static_cast<float>(width_), static_cast<float>(height_),
                                  0, 1};
    commands_->RSSetViewports(1, &viewport);
    const D3D12_VERTEX_BUFFER_VIEW vertexView{uiUploads_[frame_]->GetGPUVirtualAddress(),
                                              static_cast<UINT>(vertices.size()), sizeof(UiVertex)};
    const D3D12_INDEX_BUFFER_VIEW indexView{
        uiUploads_[frame_]->GetGPUVirtualAddress() + vertices.size(),
        static_cast<UINT>(drawData.indices.size()),
        drawData.indices32Bit ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R16_UINT};
    commands_->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    commands_->IASetVertexBuffers(0, 1, &vertexView);
    commands_->IASetIndexBuffer(&indexView);
    for (const auto &command : drawData.commands) {
      const auto texture = uiTextures_.find(command.textureId);
      const bool sceneTexture = command.sceneTexture != SceneTextureReference{};
      if (!sceneTexture && texture == uiTextures_.end()) {
        ++diagnostics_.nativeUiRejectedTextures;
        continue;
      }
      const bool nearest = !sceneTexture && texture->second.nearest;
      commands_->SetGraphicsRootSignature(nearest ? uiNearestRootSignature_.Get()
                                                  : uiRootSignature_.Get());
      commands_->SetPipelineState(
          command.instanceCount ? (nearest ? spriteNearestPipeline_.Get() : spritePipeline_.Get())
                                : (nearest ? uiNearestPipeline_.Get() : uiPipeline_.Get()));
      BindSpriteMask(*maskPass, command.spriteMask.get(), 2, 3);
      commands_->SetGraphicsRoot32BitConstants(0, 4, transform, 0);
      commands_->SetGraphicsRoot32BitConstants(0, 4, command.sampleBounds.data(), 4);
      auto descriptor = uiDescriptors_->GetGPUDescriptorHandleForHeapStart();
      const auto sceneDescriptor = command.sceneTexture.view ? 4 * kMaximumFrames + frame_ : frame_;
      descriptor.ptr +=
          (sceneTexture ? UINT64(sceneDescriptor) : UINT64(texture->second.descriptor)) *
          uiDescriptorIncrement_;
      commands_->SetGraphicsRootDescriptorTable(1, descriptor);
      const D3D12_RECT scissor{command.clipX, command.clipY,
                               command.clipX + static_cast<LONG>(command.clipWidth),
                               command.clipY + static_cast<LONG>(command.clipHeight)};
      commands_->RSSetScissorRects(1, &scissor);
      const bool tracked = BeginVisibility(drawData, command);
      if (command.instanceCount) {
        const D3D12_VERTEX_BUFFER_VIEW instanceView{
            uiUploads_[frame_]->GetGPUVirtualAddress() + instanceOffset,
            static_cast<UINT>(instances.size()), sizeof(SpriteGpuInstance)};
        commands_->IASetVertexBuffers(0, 1, &instanceView);
        commands_->DrawInstanced(6, command.instanceCount, 0, command.firstInstance);
        ++diagnostics_.spriteInstancedDrawCalls;
        diagnostics_.spriteGpuInstances += command.instanceCount;
      } else {
        commands_->IASetVertexBuffers(0, 1, &vertexView);
        commands_->DrawIndexedInstanced(command.elementCount, 1, command.indexOffset,
                                        command.vertexOffset, 0);
      }
      if (tracked)
        EndVisibility();
      ProbeTile(drawData, command, false, nearest, tracked);
      ++diagnostics_.nativeUiDrawCalls;
    }
    uiDrawn_ = true;
    if (scenePlan.sampled) {
      sceneUi_.Complete();
      sceneComposited_ = true;
      sceneViews_.SampledOffscreen(scenePlan.bounds);
      ++diagnostics_.sceneComposites;
    }
    return SurfaceStatus::Ready;
  }
  SurfaceStatus RecordScene(const SceneDrawData &drawData) override {
    if (!OnThread())
      return SurfaceStatus::WrongThread;
    if (srgbUiOutput_)
      return SurfaceStatus::Unsupported;
    if (!acquired_ || compositeDrawn_ || !scenePipeline_ || drawData.vertices.empty() ||
        drawData.indices.empty())
      return SurfaceStatus::InvalidDescriptor;
    if (drawData.sampledByUi && (!drawData.offscreen || drawData.hdr))
      return SurfaceStatus::InvalidDescriptor;
    const auto viewport = ResolveSceneViewport(drawData.viewport, width_, height_);
    if (!viewport || !sceneViews_.CanSubmit(drawData, width_, height_, uiDrawn_) ||
        (uiDrawn_ &&
         (drawData.offscreen || (drawData.viewport.x == 0 && drawData.viewport.y == 0 &&
                                 drawData.viewport.width == 0 && drawData.viewport.height == 0))) ||
        (drawData.offscreen && (drawData.viewport.x != 0 || drawData.viewport.y != 0 ||
                                drawData.viewport.width != 0 || drawData.viewport.height != 0)))
      return SurfaceStatus::InvalidDescriptor;
    sceneViewSlot_ = sceneViews_.Count();
    if (drawData.vertices.size() > 65535 || drawData.indices.size() > 1048576 ||
        drawData.indices.size() % 3 != 0 || drawData.instances.size() > 4096 ||
        !ValidateSceneMeshBatches(drawData.batches, drawData.indices.size(),
                                  std::max<std::size_t>(drawData.instances.size(), 1)))
      return SurfaceStatus::InvalidDescriptor;
    for (const auto index : drawData.indices)
      if (index >= drawData.vertices.size())
        return SurfaceStatus::InvalidDescriptor;
    const auto packedInstances = PackSceneInstances(drawData.instances);
    if (!packedInstances)
      return SurfaceStatus::InvalidDescriptor;
    if (!ValidateSceneMaterials(drawData.materials, drawData.batches) || !ValidatePbrData(drawData))
      return SurfaceStatus::InvalidDescriptor;
    if (!ValidateEnvironmentResidency(drawData, [&](std::uint64_t id) {
          const auto found = linearSceneTextures_.find(id);
          return found == linearSceneTextures_.end() ? 0U : found->second.mipLevels;
        }))
      return SurfaceStatus::InvalidDescriptor;
    for (const auto &upload : drawData.linearTextureUploads)
      if (sceneTextures_.contains(upload.textureId))
        return SurfaceStatus::InvalidDescriptor;
    for (const auto &upload : drawData.textureUploads)
      if (linearSceneTextures_.contains(upload.textureId))
        return SurfaceStatus::InvalidDescriptor;
    if (drawData.textureUploads.size() > 16)
      return SurfaceStatus::InvalidDescriptor;
    for (const auto &upload : drawData.textureUploads)
      if (upload.textureId == 0 || upload.textureId >= UINT64_MAX - 1 || upload.width == 0 ||
          upload.height == 0 || upload.width > 1024 || upload.height > 1024 ||
          upload.rowPitch != upload.width * 4U ||
          upload.pixels.size() != static_cast<std::size_t>(upload.rowPitch) * upload.height)
        return SurfaceStatus::InvalidDescriptor;
    if (drawData.textureId >= UINT64_MAX - 1)
      return SurfaceStatus::InvalidDescriptor;
    const auto textureId = drawData.textureId ? drawData.textureId : UINT64_MAX;
    if (drawData.textureId && !sceneTextures_.contains(textureId) &&
        std::none_of(drawData.textureUploads.begin(), drawData.textureUploads.end(),
                     [textureId](const auto &upload) { return upload.textureId == textureId; }))
      return SurfaceStatus::InvalidDescriptor;
    for (const auto &material : drawData.materials)
      if (material.textureId && !sceneTextures_.contains(material.textureId) &&
          std::none_of(
              drawData.textureUploads.begin(), drawData.textureUploads.end(),
              [&material](const auto &upload) { return upload.textureId == material.textureId; }))
        return SurfaceStatus::InvalidDescriptor;
    if (drawData.pbr) {
      D3D12_FEATURE_DATA_FORMAT_SUPPORT support{};
      support.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
      const auto required = D3D12_FORMAT_SUPPORT1_TEXTURE2D | D3D12_FORMAT_SUPPORT1_SHADER_SAMPLE |
                            D3D12_FORMAT_SUPPORT1_MIP |
                            (drawData.hdr ? D3D12_FORMAT_SUPPORT1_RENDER_TARGET : 0);
      if (FAILED(device_->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &support,
                                              sizeof(support))) ||
          (support.Support1 & required) != required)
        return SurfaceStatus::Unsupported;
      if (!scenePbrPipeline_ || (drawData.hdr && (!sceneHdrPipeline_ || !tonePipeline_)))
        return SurfaceStatus::Unsupported;
      for (const auto &material : drawData.materials)
        for (const auto id :
             {material.normalTextureId, material.ormTextureId, material.emissionTextureId})
          if (id && !sceneTextures_.contains(id) &&
              std::none_of(drawData.textureUploads.begin(), drawData.textureUploads.end(),
                           [id](const auto &upload) { return upload.textureId == id; }))
            return SurfaceStatus::InvalidDescriptor;
    }
    const bool needsWhite =
        drawData.pbr || textureId == UINT64_MAX ||
        std::any_of(drawData.materials.begin(), drawData.materials.end(),
                    [](const auto &material) { return material.textureId == 0; });
    // PBR validation already checks every UV component.
    if (!drawData.pbr)
      for (const auto &vertex : drawData.vertices)
        for (const auto value : vertex.uv)
          if (!std::isfinite(value))
            return SurfaceStatus::InvalidDescriptor;
    const SceneInstance identity{};
    const auto instances = drawData.instances.empty() ? std::span<const SceneInstance>(&identity, 1)
                                                      : drawData.instances;
    const auto instanceBytes =
        std::as_bytes(std::span<const SceneInstanceUpload>(*packedInstances));
    const auto vertexBytes = std::as_bytes(drawData.vertices);
    const auto indexBytes = std::as_bytes(drawData.indices);
    const bool residentGeometry = detail::PrepareMeshResidencyBindings(
        drawData, meshBindings_, diagnostics_.sceneGeometryResidency,
        [this](const auto &view) { return RetainMesh(view); });
    const auto instanceOffset =
        residentGeometry ? 0 : (vertexBytes.size() + indexBytes.size() + 3) & ~std::size_t{3};
    struct SceneConstants final {
      float mvp[16];
      float lightDirection[3];
      float _pad0{};
      float lightColor[3];
      float _pad1{};
      float baseColor[4];
    } constants{};
    std::memcpy(constants.mvp, drawData.model_view_projection, sizeof(constants.mvp));
    std::memcpy(constants.lightDirection, drawData.light_direction,
                sizeof(constants.lightDirection));
    std::memcpy(constants.lightColor, drawData.light_color, sizeof(constants.lightColor));
    std::memcpy(constants.baseColor, drawData.base_color, sizeof(constants.baseColor));
    // Constants live first, at offset 0 -- a committed resource's base GPU VA is always far more
    // aligned than the 256 bytes a root CBV requires, so offset 0 is always valid there. Vertex and
    // index data start after the bounded material palette (aligned constants per material),
    // so neither section can ever overlap regardless of how large the mesh grows.
    const std::size_t materialStride = drawData.pbr ? 768 : 256;
    const std::size_t shadowOffset =
        std::max<std::size_t>(drawData.materials.size(), 1) * materialStride;
    const std::size_t kGeometryOffset = shadowOffset + (drawData.shadow ? 256 : 0);
    const auto toneOffset = kGeometryOffset + instanceOffset + instanceBytes.size();
    const auto baseBytes = toneOffset + (drawData.hdr ? sizeof(toneVertices) : 0);
    const auto weightOffset = (baseBytes + 255) & ~std::size_t{255};
    const auto paletteOffset =
        (weightOffset + drawData.skinWeights.size_bytes() + 255) & ~std::size_t{255};
    const bool skin = !drawData.skinPalette.empty();
    const auto required = skin ? paletteOffset + drawData.skinPalette.size_bytes() : baseBytes;
    const bool reuseGeometry =
        !residentGeometry && ActiveSceneUpload().allocation.Get() &&
        ActiveSceneUpload().capacity >= required &&
        ActiveSceneUpload().geometry.Matches(vertexBytes, indexBytes, kGeometryOffset);
    detail::SceneGeometryUploadKey::Candidate geometryCandidate;
    if (!residentGeometry && !reuseGeometry) {
      geometryCandidate =
          detail::SceneGeometryUploadKey::Capture(vertexBytes, indexBytes, kGeometryOffset);
      if (!geometryCandidate)
        return SurfaceStatus::DeviceLost;
    }
    toneOffsets_[frame_] = toneOffset;
    if (!EnsureSceneUpload(required))
      return SurfaceStatus::DeviceLost;
    void *mapped = nullptr;
    D3D12_RANGE noRead{0, 0};
    if (FAILED(ActiveSceneUpload().allocation->Map(0, &noRead, &mapped)))
      return SurfaceStatus::DeviceLost;
    for (std::size_t slot = 0; slot < std::max<std::size_t>(drawData.materials.size(), 1); ++slot) {
      const auto material = ResolveSceneMaterial(drawData, slot);
      std::copy(material.baseColor.begin(), material.baseColor.end(), constants.baseColor);
      std::memcpy(static_cast<std::byte *>(mapped) + slot * materialStride, &constants,
                  sizeof(constants));
      if (drawData.pbr) {
        const auto parameters = PackPbrMaterial(drawData, material, true, true, width_, height_);
        std::memcpy(static_cast<std::byte *>(mapped) + slot * materialStride + 256,
                    parameters.data(), sizeof(parameters));
      }
    }
    if (drawData.shadow) {
      std::array<float, 28> shadowConstants{};
      std::copy(drawData.shadow->lightViewProjection.begin(),
                drawData.shadow->lightViewProjection.end(), shadowConstants.begin());
      std::memcpy(static_cast<std::byte *>(mapped) + shadowOffset, shadowConstants.data(),
                  sizeof(shadowConstants));
    }
    if (!residentGeometry && !reuseGeometry)
      std::memcpy(static_cast<std::byte *>(mapped) + kGeometryOffset,
                  geometryCandidate.payload.get(), geometryCandidate.bytes);
    std::memcpy(static_cast<std::byte *>(mapped) + kGeometryOffset + instanceOffset,
                instanceBytes.data(), instanceBytes.size());
    if (drawData.hdr)
      std::memcpy(static_cast<std::byte *>(mapped) + toneOffset, toneVertices.data(),
                  sizeof(toneVertices));
    if (skin) {
      std::memcpy(static_cast<std::byte *>(mapped) + weightOffset, drawData.skinWeights.data(),
                  drawData.skinWeights.size_bytes());
      std::memcpy(static_cast<std::byte *>(mapped) + paletteOffset, drawData.skinPalette.data(),
                  drawData.skinPalette.size_bytes());
    }
    ActiveSceneUpload().allocation->Unmap(0, nullptr);
    if (residentGeometry)
      ActiveSceneUpload().geometry.Clear(diagnostics_.sceneGeometryUploadCache);
    else if (reuseGeometry)
      detail::SceneGeometryUploadKey::RecordHit(diagnostics_.sceneGeometryUploadCache);
    else
      ActiveSceneUpload().geometry.Commit(std::move(geometryCandidate),
                                          diagnostics_.sceneGeometryUploadCache);
    std::size_t additional = needsWhite && !sceneTextures_.contains(UINT64_MAX) ? 1 : 0;
    if (drawData.pbr && !sceneTextures_.contains(UINT64_MAX - 1))
      ++additional;
    for (std::size_t i = 0; i < drawData.textureUploads.size(); ++i) {
      const auto id = drawData.textureUploads[i].textureId;
      for (std::size_t j = 0; j < i; ++j)
        if (drawData.textureUploads[j].textureId == id)
          return SurfaceStatus::InvalidDescriptor;
      additional += sceneTextures_.contains(id) ? 0 : 1;
    }
    if (sceneTextures_.size() + additional > 64)
      return SurfaceStatus::Unsupported;
    std::size_t additionalLinear =
        drawData.pbr && !linearSceneTextures_.contains(UINT64_MAX) ? 1 : 0;
    for (const auto &upload : drawData.linearTextureUploads)
      additionalLinear += linearSceneTextures_.contains(upload.textureId) ? 0 : 1;
    if (linearSceneTextures_.size() + additionalLinear > 16)
      return SurfaceStatus::Unsupported;
    for (const auto &upload : drawData.linearTextureUploads)
      if (!linearSceneTextures_.contains(upload.textureId) &&
          !UploadUiTexture(
              {upload.textureId, upload.width, upload.height, upload.width * 8, upload.pixels},
              true, upload.mipLevels, true))
        return SurfaceStatus::DeviceLost;
    const std::array<std::byte, 8> blackEnvironment{};
    if (drawData.pbr && !linearSceneTextures_.contains(UINT64_MAX) &&
        !UploadUiTexture({UINT64_MAX, 1, 1, 8, blackEnvironment}, true, 1, true))
      return SurfaceStatus::DeviceLost;
    for (const auto &upload : drawData.textureUploads)
      if (!sceneTextures_.contains(upload.textureId)) {
        const auto mips =
            BuildSceneTextureMipmaps(upload, ResolveSceneMipSemantic(drawData, upload.textureId));
        if (!UploadUiTexture(mips.Upload(upload), true, mips.levels))
          return SurfaceStatus::DeviceLost;
      }
    const std::array<std::byte, 4> white{std::byte{255}, std::byte{255}, std::byte{255},
                                         std::byte{255}};
    if (needsWhite && !sceneTextures_.contains(UINT64_MAX) &&
        !UploadUiTexture({UINT64_MAX, 1, 1, 4, white}, true))
      return SurfaceStatus::DeviceLost;
    const std::array<std::byte, 4> flatNormal{std::byte{128}, std::byte{128}, std::byte{255},
                                              std::byte{255}};
    if (drawData.pbr && !sceneTextures_.contains(UINT64_MAX - 1) &&
        !UploadUiTexture({UINT64_MAX - 1, 1, 1, 4, flatNormal}, true))
      return SurfaceStatus::DeviceLost;
    const bool refraction = HasSceneRefraction(drawData);
    const bool reflection = drawData.planarReflection.has_value();
    const auto shadowResolution = drawData.shadow ? drawData.shadow->resolution : 0U;
    const bool secondarySample = drawData.sampledByUi && sceneViewSlot_ == 1;
    auto &sceneColor = secondarySample ? secondarySceneColors_[frame_] : sceneColors_[frame_];
    auto &targets =
        secondarySample ? secondarySceneTargetStates_[frame_] : sceneTargetStates_[frame_];
    // Acquire already waited this swapchain slot's fence. Retain only complete compatible
    // offscreen resources; all views and material bindings still describe this submission.
    const bool reuseTargets =
        drawData.offscreen && targets.reusable && targets.hdr == drawData.hdr &&
        targets.width == width_ && targets.height == height_ &&
        targets.shadowResolution == shadowResolution && targets.hasReflection == reflection &&
        targets.hasRefraction == refraction;
    // A sampled offscreen target is still read by the recorded UI commands. A later disjoint
    // direct view must retain it until this frame's fence, even though it needs no offscreen RTV.
    if (!reuseTargets && !sceneUi_.Sampled()) {
      if (secondarySample)
        ResetSecondarySceneTarget(frame_);
      else
        ResetSceneTargets(frame_);
    }
    // A sampled offscreen view is already complete and is not changed by this later direct view.
    // Keep its cache metadata as well as its owned resources until the frame fence.
    if (!sceneUi_.Sampled())
      targets.reusable = false;
    D3D12_CPU_DESCRIPTOR_HANDLE reflectionRtv{};
    const auto base = ActiveSceneUpload().allocation->GetGPUVirtualAddress();
    const auto geometryBase = base + kGeometryOffset;
    auto rtv = heap_->GetCPUDescriptorHandleForHeapStart();
    rtv.ptr += SIZE_T(frame_) * increment_;
    if (drawData.offscreen) {
      auto descriptor = buffers_[frame_]->GetDesc();
      descriptor.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
      if (drawData.hdr)
        descriptor.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
      D3D12_HEAP_PROPERTIES heap{};
      heap.Type = D3D12_HEAP_TYPE_DEFAULT;
      heap.CreationNodeMask = heap.VisibleNodeMask = 1;
      D3D12_CLEAR_VALUE clear{};
      clear.Format = descriptor.Format;
      clear.Color[0] = 0.025F;
      clear.Color[1] = 0.045F;
      clear.Color[2] = 0.09F;
      clear.Color[3] = drawData.hdr ? 65504.0F : 1.0F;
      if (!reuseTargets && FAILED(CreateResource(&heap, D3D12_HEAP_FLAG_NONE, &descriptor,
                                                 D3D12_RESOURCE_STATE_RENDER_TARGET, &clear,
                                                 IID_PPV_ARGS(&sceneColor))))
        return SurfaceStatus::DeviceLost;
      if (reuseTargets)
        TransitionSceneTarget(sceneColor.Get(), targets.colorState,
                              D3D12_RESOURCE_STATE_RENDER_TARGET);
      rtv = sceneRtvHeap_->GetCPUDescriptorHandleForHeapStart();
      rtv.ptr += SIZE_T((secondarySample ? 3 * frames_ : 0) + frame_) * increment_;
      device_->CreateRenderTargetView(sceneColor.Get(), nullptr, rtv);
      if (drawData.hdr || drawData.sampledByUi) {
        auto handle = uiDescriptors_->GetCPUDescriptorHandleForHeapStart();
        handle.ptr +=
            SIZE_T((secondarySample ? 4 * kMaximumFrames : 0) + frame_) * uiDescriptorIncrement_;
        D3D12_SHADER_RESOURCE_VIEW_DESC view{};
        view.Format = descriptor.Format;
        view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        view.Texture2D.MipLevels = 1;
        device_->CreateShaderResourceView(sceneColor.Get(), &view, handle);
      }
      if (refraction) {
        descriptor.Flags = D3D12_RESOURCE_FLAG_NONE;
        if (!reuseTargets &&
            FAILED(CreateResource(&heap, D3D12_HEAP_FLAG_NONE, &descriptor,
                                  D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr,
                                  IID_PPV_ARGS(&refractionColors_[frame_]))))
          return SurfaceStatus::DeviceLost;
        auto snapshotHandle = uiDescriptors_->GetCPUDescriptorHandleForHeapStart();
        snapshotHandle.ptr += SIZE_T(2 * kMaximumFrames + frame_) * uiDescriptorIncrement_;
        D3D12_SHADER_RESOURCE_VIEW_DESC snapshotView{};
        snapshotView.Format = descriptor.Format;
        snapshotView.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        snapshotView.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        snapshotView.Texture2D.MipLevels = 1;
        device_->CreateShaderResourceView(refractionColors_[frame_].Get(), &snapshotView,
                                          snapshotHandle);
      }
      if (reflection) {
        descriptor.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        if (!reuseTargets && FAILED(CreateResource(&heap, D3D12_HEAP_FLAG_NONE, &descriptor,
                                                   D3D12_RESOURCE_STATE_RENDER_TARGET, &clear,
                                                   IID_PPV_ARGS(&reflectionColors_[frame_]))))
          return SurfaceStatus::DeviceLost;
        if (reuseTargets)
          TransitionSceneTarget(reflectionColors_[frame_].Get(), targets.reflectionState,
                                D3D12_RESOURCE_STATE_RENDER_TARGET);
        reflectionRtv = sceneRtvHeap_->GetCPUDescriptorHandleForHeapStart();
        reflectionRtv.ptr += SIZE_T(2 * frames_ + frame_) * increment_;
        device_->CreateRenderTargetView(reflectionColors_[frame_].Get(), nullptr, reflectionRtv);
        auto reflectionSrv = uiDescriptors_->GetCPUDescriptorHandleForHeapStart();
        reflectionSrv.ptr += SIZE_T(3 * kMaximumFrames + frame_) * uiDescriptorIncrement_;
        D3D12_SHADER_RESOURCE_VIEW_DESC reflectionView{};
        reflectionView.Format = descriptor.Format;
        reflectionView.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        reflectionView.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        reflectionView.Texture2D.MipLevels = 1;
        device_->CreateShaderResourceView(reflectionColors_[frame_].Get(), &reflectionView,
                                          reflectionSrv);
        commands_->ClearRenderTargetView(reflectionRtv, clear.Color, 0, nullptr);
      }
      commands_->ClearRenderTargetView(rtv, clear.Color, 0, nullptr);
    }
    ActiveSceneUpload().skinned = skin;
    if (skin && !DispatchSkin(geometryBase, base + weightOffset, base + paletteOffset,
                              static_cast<UINT>(drawData.vertices.size())))
      return SurfaceStatus::DeviceLost;
    if (drawData.shadow && !RecordShadow(drawData, geometryBase, base + shadowOffset,
                                         vertexBytes.size(), indexBytes.size(), instanceOffset,
                                         instances.size(), base, materialStride, reuseTargets))
      return SurfaceStatus::DeviceLost;
    auto dsv = dsvHeap_->GetCPUDescriptorHandleForHeapStart();
    dsv.ptr += SIZE_T(frame_) * dsvIncrement_;
    commands_->OMSetRenderTargets(1, &rtv, FALSE, &dsv);
    commands_->SetGraphicsRootSignature(drawData.pbr ? scenePbrRootSignature_.Get()
                                                     : sceneRootSignature_.Get());
    commands_->SetPipelineState(
        drawData.hdr ? sceneHdrPipeline_.Get()
                     : (drawData.pbr ? scenePbrPipeline_.Get() : scenePipeline_.Get()));
    ID3D12DescriptorHeap *heaps[]{uiDescriptors_.Get()};
    commands_->SetDescriptorHeaps(1, heaps);
    const D3D12_VIEWPORT nativeViewport{static_cast<float>(viewport->x),
                                        static_cast<float>(viewport->y),
                                        static_cast<float>(viewport->width),
                                        static_cast<float>(viewport->height),
                                        0,
                                        1};
    commands_->RSSetViewports(1, &nativeViewport);
    const D3D12_RECT scissor{static_cast<LONG>(viewport->x), static_cast<LONG>(viewport->y),
                             static_cast<LONG>(viewport->x + viewport->width),
                             static_cast<LONG>(viewport->y + viewport->height)};
    commands_->RSSetScissorRects(1, &scissor);
    commands_->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    const SceneMeshBatch whole{0, static_cast<std::uint32_t>(drawData.indices.size()), 0,
                               static_cast<std::uint32_t>(instances.size()), 0};
    const auto batches =
        drawData.batches.empty() ? std::span<const SceneMeshBatch>(&whole, 1) : drawData.batches;
    for (unsigned scenePass = 0; scenePass < (reflection ? 2U : 1U); ++scenePass) {
      const bool mirrorPass = reflection && scenePass == 0;
      if (scenePass == 1) {
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition = {
            reflectionColors_[frame_].Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
            D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
        commands_->ResourceBarrier(1, &barrier);
        targets.reflectionState = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
      }
      const auto sceneRtv = mirrorPass ? reflectionRtv : rtv;
      commands_->OMSetRenderTargets(1, &sceneRtv, FALSE, &dsv);
      commands_->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, 1, 0, 0, nullptr);
      for (unsigned phase = 0; phase < 2; ++phase) {
        if (phase == 1 && refraction) {
          std::array<D3D12_RESOURCE_BARRIER, 2> snapshotBarriers{};
          for (auto &barrier : snapshotBarriers)
            barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
          auto *source = mirrorPass ? reflectionColors_[frame_].Get() : sceneColor.Get();
          snapshotBarriers[0].Transition = {source, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                                            D3D12_RESOURCE_STATE_RENDER_TARGET,
                                            D3D12_RESOURCE_STATE_COPY_SOURCE};
          snapshotBarriers[1].Transition = {
              refractionColors_[frame_].Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
              D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST};
          commands_->ResourceBarrier(2, snapshotBarriers.data());
          commands_->CopyResource(refractionColors_[frame_].Get(), source);
          for (auto &barrier : snapshotBarriers)
            std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
          commands_->ResourceBarrier(2, snapshotBarriers.data());
        }
        std::optional<std::uint32_t> boundMaterial;
        for (const auto &batch : batches) {
          const auto material = ResolveSceneMaterial(drawData, batch.materialIndex);
          const bool transparent = material.opacity < 1;
          if (material.opacity == 0 || transparent != (phase == 1) ||
              (material.reflectionRole == SceneReflectionRole::ReflectedGeometry) != mirrorPass)
            continue;
          if (boundMaterial != batch.materialIndex) {
            commands_->SetPipelineState(
                transparent ? sceneHdrBlendPipeline_.Get()
                            : (drawData.hdr ? sceneHdrPipeline_.Get()
                                            : (drawData.pbr ? scenePbrPipeline_.Get()
                                                            : scenePipeline_.Get())));
            const bool refractive =
                material.refractionIndex > 1 && material.refractionThickness > 0;
            const float backgroundCoverage = refractive ? 0 : 1 - material.opacity;
            const float coverage[]{backgroundCoverage * material.transparencyTint[0],
                                   backgroundCoverage * material.transparencyTint[1],
                                   backgroundCoverage * material.transparencyTint[2], 1};
            commands_->OMSetBlendFactor(coverage);

            const auto id = material.textureId ? material.textureId : UINT64_MAX;
            auto handle = uiDescriptors_->GetGPUDescriptorHandleForHeapStart();
            handle.ptr += UINT64(sceneTextures_.at(id).descriptor) * uiDescriptorIncrement_;
            commands_->SetGraphicsRootConstantBufferView(0, base + batch.materialIndex *
                                                                       materialStride);
            if (drawData.pbr) {
              commands_->SetGraphicsRootConstantBufferView(
                  1, base + batch.materialIndex * materialStride + 256);
              const std::array ids{
                  id, material.normalTextureId ? material.normalTextureId : UINT64_MAX - 1,
                  material.ormTextureId ? material.ormTextureId : UINT64_MAX,
                  material.emissionTextureId ? material.emissionTextureId : UINT64_MAX};
              for (UINT map = 0; map < ids.size(); ++map) {
                auto mapHandle = uiDescriptors_->GetGPUDescriptorHandleForHeapStart();
                const auto &texture = sceneTextures_.at(ids[map]);
                const auto descriptor =
                    (map == 0 || map == 3) ? texture.srgbDescriptor : texture.descriptor;
                mapHandle.ptr += UINT64(descriptor) * uiDescriptorIncrement_;
                commands_->SetGraphicsRootDescriptorTable(map + 2, mapHandle);
              }
              const std::array environmentIds{
                  drawData.environment ? drawData.environment->diffuseTextureId : UINT64_MAX,
                  drawData.environment ? drawData.environment->specularTextureId : UINT64_MAX,
                  drawData.environment ? drawData.environment->brdfTextureId : UINT64_MAX};
              for (UINT map = 0; map < 3; ++map) {
                auto environmentHandle = uiDescriptors_->GetGPUDescriptorHandleForHeapStart();
                environmentHandle.ptr +=
                    UINT64(linearSceneTextures_.at(environmentIds[map]).descriptor) *
                    uiDescriptorIncrement_;
                commands_->SetGraphicsRootDescriptorTable(map + 6, environmentHandle);
              }
            } else {
              commands_->SetGraphicsRootDescriptorTable(1, handle);
            }
            if (drawData.pbr) {
              auto shadowHandle = uiDescriptors_->GetGPUDescriptorHandleForHeapStart();
              const auto shadowDescriptor = drawData.shadow
                                                ? kMaximumFrames + frame_
                                                : linearSceneTextures_.at(UINT64_MAX).descriptor;
              shadowHandle.ptr += UINT64(shadowDescriptor) * uiDescriptorIncrement_;
              commands_->SetGraphicsRootDescriptorTable(9, shadowHandle);
              auto snapshotGpu = uiDescriptors_->GetGPUDescriptorHandleForHeapStart();
              const auto snapshotSlot =
                  reflection && material.reflectionRole == SceneReflectionRole::Receiver
                      ? 3 * kMaximumFrames + frame_
                      : (refraction ? 2 * kMaximumFrames + frame_
                                    : linearSceneTextures_.at(UINT64_MAX).descriptor);
              snapshotGpu.ptr += UINT64(snapshotSlot) * uiDescriptorIncrement_;
              commands_->SetGraphicsRootDescriptorTable(10, snapshotGpu);
            }
            boundMaterial = batch.materialIndex;
          }
          const auto firstIndex = BindSceneMesh(
              batch, static_cast<std::size_t>(&batch - batches.data()), geometryBase,
              vertexBytes.size(), indexBytes.size(), instanceOffset, instances.size());
          commands_->DrawIndexedInstanced(batch.indexCount, batch.instanceCount, firstIndex, 0,
                                          batch.firstInstance);
        }
      }
    }
    if (drawData.shadow) {
      ++diagnostics_.sceneShadowPasses;
    }
    if (drawData.sampledByUi && !sceneUi_.Publish(sceneViewSlot_))
      return SurfaceStatus::Unsupported;
    static_cast<void>(sceneViews_.Commit(drawData, width_, height_, uiDrawn_));
    sceneDrawn_ = true;
    if (!sceneUi_.Sampled()) {
      targets.reusable = drawData.offscreen;
      targets.hdr = drawData.hdr;
      targets.width = width_;
      targets.height = height_;
      targets.shadowResolution = shadowResolution;
      targets.hasReflection = reflection;
      targets.hasRefraction = refraction;
    }
    sceneOffscreen_ = drawData.offscreen;
    sceneHdr_ = drawData.hdr;
    sceneExposure_ = drawData.exposure;
    sceneBloom_ = drawData.bloom.value_or(SceneBloom{0, 1, 12});
    sceneColorGrade_ = drawData.colorGrade.value_or(SceneColorGrade{});
    sceneDepthOfField_ = drawData.depthOfField.value_or(SceneDepthOfField{10, 0, 12});
    sceneAntiAliasing_ = drawData.postProcessAntiAliasing;
    sceneOcclusion_ = drawData.screenSpaceOcclusion.value_or(SceneScreenSpaceOcclusion{0});
    diagnostics_.sceneOffscreenDrawCalls += drawData.offscreen ? 1 : 0;
    ++diagnostics_.sceneDrawCalls;
    diagnostics_.sceneInstances += instances.size();
    return SurfaceStatus::Ready;
  }
  SurfaceStatus RecordComposite() override {
    if (!OnThread())
      return SurfaceStatus::WrongThread;
    if (!acquired_ || !sceneDrawn_ || !sceneOffscreen_ || sceneComposited_ || uiDrawn_ ||
        compositeDrawn_)
      return SurfaceStatus::InvalidDescriptor;
    if (sceneHdr_) {
      D3D12_RESOURCE_BARRIER transition{};
      transition.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
      transition.Transition = {sceneColors_[frame_].Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                               D3D12_RESOURCE_STATE_RENDER_TARGET,
                               D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
      commands_->ResourceBarrier(1, &transition);
      sceneTargetStates_[frame_].colorState = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
      auto rtv = heap_->GetCPUDescriptorHandleForHeapStart();
      rtv.ptr += SIZE_T(frame_) * increment_;
      commands_->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
      commands_->SetGraphicsRootSignature(toneRootSignature_.Get());
      commands_->SetPipelineState(tonePipeline_.Get());
      ID3D12DescriptorHeap *heaps[]{uiDescriptors_.Get()};
      commands_->SetDescriptorHeaps(1, heaps);
      const auto settings =
          PackToneParameters(sceneExposure_, true, sceneBloom_, sceneColorGrade_, width_, height_,
                             sceneDepthOfField_, sceneAntiAliasing_, sceneOcclusion_);
      commands_->SetGraphicsRoot32BitConstants(0, static_cast<UINT>(settings.size()),
                                               settings.data(), 0);
      auto handle = uiDescriptors_->GetGPUDescriptorHandleForHeapStart();
      handle.ptr += UINT64(frame_) * uiDescriptorIncrement_;
      commands_->SetGraphicsRootDescriptorTable(1, handle);
      const D3D12_VIEWPORT viewport{0, 0, static_cast<float>(width_), static_cast<float>(height_),
                                    0, 1};
      const D3D12_RECT scissor{0, 0, static_cast<LONG>(width_), static_cast<LONG>(height_)};
      commands_->RSSetViewports(1, &viewport);
      commands_->RSSetScissorRects(1, &scissor);
      commands_->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      const D3D12_VERTEX_BUFFER_VIEW vertices{
          ActiveSceneUpload().allocation->GetGPUVirtualAddress() + toneOffsets_[frame_],
          sizeof(toneVertices), 4 * sizeof(float)};
      commands_->IASetVertexBuffers(0, 1, &vertices);
      commands_->DrawInstanced(3, 1, 0, 0);
      sceneComposited_ = true;
      ++diagnostics_.sceneComposites;
      return SurfaceStatus::Ready;
    }
    D3D12_RESOURCE_BARRIER barriers[2]{};
    for (auto &barrier : barriers)
      barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barriers[0].Transition = {sceneColors_[frame_].Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                              D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE};
    barriers[1].Transition = {buffers_[frame_].Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                              D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_DEST};
    commands_->ResourceBarrier(2, barriers);
    sceneTargetStates_[frame_].colorState = D3D12_RESOURCE_STATE_COPY_SOURCE;
    commands_->CopyResource(buffers_[frame_].Get(), sceneColors_[frame_].Get());
    barriers[1].Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
    barriers[1].Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    commands_->ResourceBarrier(1, &barriers[1]);
    sceneComposited_ = true;
    ++diagnostics_.sceneComposites;
    return SurfaceStatus::Ready;
  }
  std::span<const SurfaceGpuTiming> CompletedGpuSlots() const noexcept override {
    return completedGpuSlots_.samples;
  }
  SurfaceDiagnostics Diagnostics() const noexcept override {
    auto result = diagnostics_;
    result.backend = SurfaceBackend::Dx12;
    result.gpuMemory = gpuMemory_.Usage();
    result.gpuMemory.creationRefused = !valid_ && !destroyed_ && result.gpuMemory.refusals != 0;
    DXGI_QUERY_VIDEO_MEMORY_INFO info{};
    if (gpuTimingEnabled_ && memoryAdapter_ &&
        SUCCEEDED(memoryAdapter_->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info)))
      result.localVideoBytes = info.CurrentUsage;
    result.twoDTextureCount = uiTextures_.size();
    result.sparseAtlases = sparseAtlases_.Diagnostics();
    return result;
  }
  SurfaceStatus ReleaseSceneTextures(std::span<const std::uint64_t> ids) override {
    return RemoveTextures(ids, false, true);
  }
  SurfaceStatus RetireSceneTextures(std::span<const std::uint64_t> ids) override {
    return RemoveTextures(ids, true, true);
  }
  SurfaceStatus ReleaseSpriteTextures(std::span<const std::uint64_t> ids) override {
    return RemoveTextures(ids, false, false);
  }
  SurfaceStatus RetireSpriteTextures(std::span<const std::uint64_t> ids) override {
    return RemoveTextures(ids, true, false);
  }
  SurfaceStatus RemoveTextures(std::span<const std::uint64_t> ids, bool defer, bool scene) {
    if (!OnThread())
      return SurfaceStatus::WrongThread;
    if (destroyed_)
      return SurfaceStatus::SurfaceLost;
    if (acquired_)
      return SurfaceStatus::InvalidDescriptor;
    if (ids.empty())
      return SurfaceStatus::Ready;
    if (scene) {
      if (ids.size() > 64)
        return SurfaceStatus::InvalidDescriptor;
      for (auto id : ids)
        if (!id || id >= UINT64_MAX - 1)
          return SurfaceStatus::InvalidDescriptor;
    } else
      for (auto id : ids) {
        const auto it = uiTextures_.find(id);
        if (!id || (it != uiTextures_.end() && !it->second.immutable))
          return SurfaceStatus::InvalidDescriptor;
      }
    const auto last = std::max_element(fenceValues_.begin(), fenceValues_.end());
    const auto slot = static_cast<std::size_t>(last - fenceValues_.begin());
    const auto completed = fence_->GetCompletedValue();
    if (completed == UINT64_MAX)
      return SurfaceStatus::DeviceLost;
    const bool pending = defer && *last > completed;
    if (pending) {
      retired_[slot].reserve(retired_[slot].size() + (scene ? 4 : 1) * ids.size());
      retiredUiDescriptors_[slot].reserve(retiredUiDescriptors_[slot].size() +
                                          (scene ? 4 : 1) * ids.size());
    } else {
      freeUiDescriptors_.reserve(freeUiDescriptors_.size() + (scene ? 4 : 1) * ids.size());
      if (!defer) {
        const auto value = ++fenceValue_;
        if (FAILED(queue_->Signal(fence_.Get(), value)) ||
            FAILED(fence_->SetEventOnCompletion(value, event_)) ||
            WaitForSingleObject(event_, INFINITE) != WAIT_OBJECT_0)
          return SurfaceStatus::DeviceLost;
      }
    }
    const auto retire = [&](auto &textures, auto id) {
      const auto it = textures.find(id);
      if (it == textures.end())
        return;
      if (pending)
        retired_[slot].push_back(it->second.resource);
      auto &descriptors = pending ? retiredUiDescriptors_[slot] : freeUiDescriptors_;
      descriptors.push_back(it->second.descriptor);
      if (it->second.srgbDescriptor != it->second.descriptor)
        descriptors.push_back(it->second.srgbDescriptor);
      textures.erase(it);
    };
    for (auto id : ids) {
      if (scene) {
        retire(sceneTextures_, id);
        retire(linearSceneTextures_, id);
      } else {
        retire(uiTextures_, id);
        sparseAtlases_.Remove(id);
      }
    }
    return SurfaceStatus::Ready;
  }
  SurfaceStatus DrainAndDestroy() override {
    if (destroyed_)
      return SurfaceStatus::Ready;
    if (!OnThread())
      return SurfaceStatus::WrongThread;
    // A failed submit may have executed an auxiliary list before its wait
    // was queued on graphics. Drain each live queue before releasing its data.
    const auto drain = [&](ID3D12CommandQueue *queue, ID3D12Fence *fence, UINT64 &value) {
      if (!queue || !fence || !event_ || FAILED(device_->GetDeviceRemovedReason()) ||
          FAILED(queue->Signal(fence, ++value)))
        return;
      if (SUCCEEDED(fence->SetEventOnCompletion(value, event_)) &&
          WaitForSingleObject(event_, INFINITE) == WAIT_OBJECT_0)
        return;
      while (fence->GetCompletedValue() < value && SUCCEEDED(device_->GetDeviceRemovedReason()))
        Sleep(1);
    };
    drain(computeQueue_.Get(), computeFence_.Get(), computeValue_);
    drain(copyQueue_.Get(), copyFence_.Get(), copyValue_);
    drain(queue_.Get(), fence_.Get(), fenceValue_);
    for (UINT slot = 0; slot < frames_; ++slot)
      CollectGpuTiming(slot);
#ifdef NEXORA_HAS_NVPERF
    nvPerf_.Collect(diagnostics_.gpuTiming);
#endif
    ResetTwoDLinearFrames();
    for (auto &pipeline : twoDLinearPipelines_)
      pipeline.Reset();
    for (auto &root : twoDLinearRoots_)
      root.Reset();
    twoDShadowPipeline_.Reset();
    meshResidency_.Clear(diagnostics_.sceneGeometryResidency);
    tilePipelines_ = {};
    tileShader_.Reset();
    mapShader_.Reset();
    mapPipelines_ = {};
    tileStorage_ = {};
    tileZeros_.Reset();
    visibilityHeap_.Reset();
    visibilityData_.Reset();
    visibility_ = {};
    submissionCounters_.Close();
#ifdef NEXORA_HAS_AMD_GPA
    performance_.Close();
#endif
#ifdef NEXORA_HAS_INTEL_IGCL
    intelCounters_.Close();
#endif
#ifdef NEXORA_HAS_NVIDIA_GPM
    nvidiaCounters_.Close();
#endif
#ifdef NEXORA_HAS_NVPERF
    nvPerf_.Close();
#endif
    graphicsStats_ = {};
    computeStats_ = {};
    gpuQueries_.Reset();
    gpuReadback_.Reset();
    copyQueries_.Reset();
    copyReadback_.Reset();
    computeQueries_.Reset();
    computeReadback_.Reset();
    computeCommands_.Reset();
    for (auto &allocator : computeAllocators_)
      allocator.Reset();
    computeQueue_.Reset();
    computeFence_.Reset();
    acquired_ = false;
    for (UINT slot = 0; slot < frames_; ++slot)
      ResetSceneTargets(slot);
    sceneRtvHeap_.Reset();
    for (auto &b : buffers_)
      b.Reset();
    for (auto &d : depthBuffers_)
      d.Reset();
    for (auto &upload : uiUploads_)
      upload.Reset();
    for (auto &frame : sceneUploads_)
      for (auto &upload : frame) {
        upload.allocation.Reset();
        upload.output.Reset();
        upload.skinned = false;
        upload.geometry.Clear(diagnostics_.sceneGeometryUploadCache);
        upload.capacity = 0;
      }
    for (auto &passes : spriteMasks_)
      passes.clear();
    uiTextures_.clear();
    sceneTextures_.clear();
    linearSceneTextures_.clear();
    for (auto &retired : retired_)
      retired.clear();
    for (auto &descriptors : retiredUiDescriptors_)
      descriptors.clear();
    freeUiDescriptors_.clear();
    uiNearestPipeline_.Reset();
    uiNearestRootSignature_.Reset();
    uiPipeline_.Reset();
    spritePipeline_.Reset();
    spriteNearestPipeline_.Reset();
    uiRootSignature_.Reset();
    uiDescriptors_.Reset();
    scenePipeline_.Reset();
    scenePbrPipeline_.Reset();
    sceneHdrPipeline_.Reset();
    sceneHdrBlendPipeline_.Reset();
    shadowPipeline_.Reset();
    tonePipeline_.Reset();
    toneRootSignature_.Reset();
    scenePbrRootSignature_.Reset();
    skinRoot_.Reset();
    skinPipeline_.Reset();
    skinAttempted_ = false;
    sceneRootSignature_.Reset();
    dsvHeap_.Reset();
    if (frameReady_) {
      CloseHandle(frameReady_);
      frameReady_ = nullptr;
    }
    swapchain_.Reset();
    sparseAtlases_.Clear();
    sparsePrepare_.Reset();
    for (auto &allocator : sparseAllocators_)
      allocator.Reset();
    gpuMemory_.Close();
    destroyed_ = true;
    if (event_) {
      CloseHandle(event_);
      event_ = nullptr;
    }
    return SurfaceStatus::Ready;
  }

#if defined(NEXORA_DX12_UI_TESTING)
  std::vector<std::byte> PresentUiPixelsForTesting() { return PresentRgba8(); }
#endif
  std::vector<std::byte> PresentRgba8() override {
    if (!OnThread() || !acquired_ || (sceneOffscreen_ && !sceneComposited_))
      return {};
    const auto sourceDesc = buffers_[frame_]->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout{};
    UINT64 size{};
    device_->GetCopyableFootprints(&sourceDesc, 0, 1, 0, &layout, nullptr, nullptr, &size);
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_READBACK;
    heap.CreationNodeMask = heap.VisibleNodeMask = 1;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = size;
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> staging;
    if (FAILED(CreateResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST,
                              nullptr, IID_PPV_ARGS(&staging))))
      return {};
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {buffers_[frame_].Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                          D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE};
    commands_->ResourceBarrier(1, &barrier);
    D3D12_TEXTURE_COPY_LOCATION source{}, target{};
    source.pResource = buffers_[frame_].Get();
    source.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    target.pResource = staging.Get();
    target.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    target.PlacedFootprint = layout;
    commands_->CopyTextureRegion(&target, 0, 0, 0, &source, nullptr);
    std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
    commands_->ResourceBarrier(1, &barrier);
    retired_[frame_].push_back(staging);
    if (Present() != SurfaceStatus::Ready ||
        FAILED(fence_->SetEventOnCompletion(fenceValues_[frame_], event_)) ||
        WaitForSingleObject(event_, INFINITE) != WAIT_OBJECT_0)
      return {};
    ++diagnostics_.fenceWaits;
    CollectGpuTiming(frame_);
    D3D12_RANGE range{0, SIZE_T(size)};
    void *mapped{};
    if (FAILED(staging->Map(0, &range, &mapped)))
      return {};
    std::vector<std::byte> pixels(std::size_t(width_) * height_ * 4);
    for (std::size_t y = 0; y < height_; ++y)
      std::memcpy(pixels.data() + y * width_ * 4,
                  static_cast<const std::byte *>(mapped) + layout.Offset +
                      y * layout.Footprint.RowPitch,
                  width_ * 4);
    const D3D12_RANGE written{0, 0};
    staging->Unmap(0, &written);
    return pixels;
  }

private:
  void InitializeSkinQueue() {
    D3D12_COMMAND_QUEUE_DESC desc{};
    desc.Type = D3D12_COMMAND_LIST_TYPE_COMPUTE;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12Fence> fence;
    std::array<ComPtr<ID3D12CommandAllocator>, kMaximumFrames> allocators;
    ComPtr<ID3D12GraphicsCommandList> commands;
    if (FAILED(device_->CreateCommandQueue(&desc, IID_PPV_ARGS(&queue))) ||
        FAILED(device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))))
      return;
    for (UINT slot = 0; slot < frames_; ++slot)
      if (FAILED(device_->CreateCommandAllocator(desc.Type, IID_PPV_ARGS(&allocators[slot]))))
        return;
    if (FAILED(device_->CreateCommandList(0, desc.Type, allocators[0].Get(), nullptr,
                                          IID_PPV_ARGS(&commands))) ||
        FAILED(commands->Close()))
      return;
    computeQueue_ = std::move(queue);
    computeFence_ = std::move(fence);
    computeAllocators_ = std::move(allocators);
    computeCommands_ = std::move(commands);
    if (gpuTimingEnabled_)
      CreateQueryStorage(D3D12_QUERY_HEAP_TYPE_PIPELINE_STATISTICS, frames_, computeStats_.heap,
                         computeStats_.data);
    if (!gpuTimingEnabled_ || FAILED(computeQueue_->GetTimestampFrequency(&computeFrequency_)) ||
        !computeFrequency_)
      return;
    CreateQueryStorage(D3D12_QUERY_HEAP_TYPE_TIMESTAMP, 4 * frames_, computeQueries_,
                       computeReadback_);
  }
  void CreateQueryStorage(D3D12_QUERY_HEAP_TYPE type, UINT count, ComPtr<ID3D12QueryHeap> &queries,
                          ComPtr<ID3D12Resource> &readback) {
    D3D12_QUERY_HEAP_DESC query{};
    query.Type = type;
    query.Count = count;
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC resource{};
    resource.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    resource.Width = count * (type == D3D12_QUERY_HEAP_TYPE_PIPELINE_STATISTICS
                                  ? sizeof(D3D12_QUERY_DATA_PIPELINE_STATISTICS)
                                  : sizeof(std::uint64_t));
    resource.Height = resource.DepthOrArraySize = resource.MipLevels = 1;
    resource.SampleDesc.Count = 1;
    resource.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if (FAILED(device_->CreateQueryHeap(&query, IID_PPV_ARGS(&queries))) ||
        FAILED(CreateResource(&heap, D3D12_HEAP_FLAG_NONE, &resource,
                              D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&readback)))) {
      queries.Reset();
      readback.Reset();
    }
  }
  struct StatisticsQueries {
    using Counters = D3D12_QUERY_DATA_PIPELINE_STATISTICS;
    ComPtr<ID3D12QueryHeap> heap;
    ComPtr<ID3D12Resource> data;
    void Begin(ID3D12GraphicsCommandList *list, UINT index) {
      if (heap)
        list->BeginQuery(heap.Get(), D3D12_QUERY_TYPE_PIPELINE_STATISTICS, index);
    }
    void End(ID3D12GraphicsCommandList *list, UINT index) {
      if (!heap)
        return;
      list->EndQuery(heap.Get(), D3D12_QUERY_TYPE_PIPELINE_STATISTICS, index);
      list->ResolveQueryData(heap.Get(), D3D12_QUERY_TYPE_PIPELINE_STATISTICS, index, 1, data.Get(),
                             index * sizeof(Counters));
    }
    std::optional<Counters> Read(UINT index) const noexcept {
      const SIZE_T offset = index * sizeof(Counters);
      const D3D12_RANGE range{offset, offset + sizeof(Counters)}, none{};
      void *mapped = nullptr;
      if (!data || FAILED(data->Map(0, &range, &mapped)))
        return {};
      Counters values{};
      std::memcpy(&values, static_cast<const std::byte *>(mapped) + offset, sizeof(values));
      data->Unmap(0, &none);
      return values;
    }
  } graphicsStats_, computeStats_;
  void InitializeGpuTiming() {
    pixAttached_ = GetModuleHandleW(L"WinPixGpuCapturer.dll") != nullptr;
    if (pixAttached_ || diagnostics_.device.vendorId == 0x8086)
      captureId_ = detail::CaptureId();
    if (!pixAttached_) {
      if (diagnostics_.device.vendorId == 0x8086)
        submissionCounters_.Open(SurfaceBackend::Dx12, device_.Get(), queue_.Get());
      [[maybe_unused]] bool rangeActive = false;
#ifdef NEXORA_HAS_NVPERF
      if (diagnostics_.device.vendorId == 0x10de) {
        nvPerf_.Open(device_.Get(), queue_.Get());
        rangeActive = nvPerf_.Active();
      }
#endif
#ifdef NEXORA_HAS_INTEL_IGCL
      if (diagnostics_.device.vendorId == 0x8086)
        intelCounters_.Open(device_->GetAdapterLuid());
#endif
#ifdef NEXORA_HAS_NVIDIA_GPM
      if (diagnostics_.device.vendorId == 0x10de && !rangeActive)
        nvidiaCounters_.Open(factory_.Get(), diagnostics_.device.deviceId);
#endif
#ifdef NEXORA_HAS_AMD_GPA
      if (diagnostics_.device.vendorId == 0x1002)
        performance_.Open(device_.Get());
#endif
    }
    CreateQueryStorage(D3D12_QUERY_HEAP_TYPE_PIPELINE_STATISTICS, frames_, graphicsStats_.heap,
                       graphicsStats_.data);
    if (FAILED(queue_->GetTimestampFrequency(&timestampFrequency_)) || !timestampFrequency_)
      return;
    diagnostics_.gpuTiming.source = GpuTimingSource::Dx12Timestamps;
    CreateQueryStorage(D3D12_QUERY_HEAP_TYPE_TIMESTAMP, 4 * frames_, gpuQueries_, gpuReadback_);
    D3D12_FEATURE_DATA_D3D12_OPTIONS3 options{};
    if (!gpuQueries_ || !copyQueue_ ||
        FAILED(device_->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS3, &options,
                                            sizeof(options))) ||
        !options.CopyQueueTimestampQueriesSupported ||
        FAILED(copyQueue_->GetTimestampFrequency(&copyFrequency_)) || !copyFrequency_)
      return;
    CreateQueryStorage(D3D12_QUERY_HEAP_TYPE_COPY_QUEUE_TIMESTAMP, 2 * frames_, copyQueries_,
                       copyReadback_);
  }
  void CollectGpuTiming(UINT slot) noexcept {
    if (!fence_ || !fenceValues_[slot])
      return;
    const auto completed = fence_->GetCompletedValue();
    if (completed == UINT64_MAX || completed < fenceValues_[slot])
      return;
    ReadVisibility(slot);
    if (!timingSequences_[slot])
      return;
    struct Interval {
      std::optional<double> start, ms;
    };
    const auto read = [&](ID3D12Resource *buffer, UINT pair, UINT64 frequency,
                          ID3D12CommandQueue *clock = nullptr) -> Interval {
      if (!buffer || !frequency)
        return {};
      const SIZE_T offset = 2 * pair * sizeof(std::uint64_t);
      const D3D12_RANGE range{offset, offset + 2 * sizeof(std::uint64_t)};
      void *mapped = nullptr;
      if (FAILED(buffer->Map(0, &range, &mapped)))
        return {};
      std::array<std::uint64_t, 2> values{};
      std::memcpy(values.data(), static_cast<const std::byte *>(mapped) + offset, sizeof(values));
      const D3D12_RANGE written{0, 0};
      buffer->Unmap(0, &written);
      Interval interval;
      interval.ms = detail::TimestampMilliseconds(
          values[0], values[1], 64, 1000000000.0 / static_cast<double>(frequency),
          detail::CompletionWallMilliseconds(timingSubmittedAt_[slot]));
      UINT64 gpu{}, cpu{};
      LARGE_INTEGER hz{};
      if (interval.ms && clock && SUCCEEDED(clock->GetClockCalibration(&gpu, &cpu)) &&
          QueryPerformanceFrequency(&hz) && hz.QuadPart > 0)
        interval.start = detail::CalibratedStart(values[0], gpu, cpu, frequency,
                                                 static_cast<UINT64>(hz.QuadPart));
      return interval;
    };
    const auto graphics = read(gpuReadback_.Get(), slot, timestampFrequency_, queue_.Get());
    const auto compute = computeTimed_[slot] ? read(computeReadback_.Get(), slot, computeFrequency_,
                                                    computeQueue_.Get())
                                             : Interval{};
    const auto copy = copyTimed_[slot]
                          ? read(copyReadback_.Get(), slot, copyFrequency_, copyQueue_.Get())
                          : Interval{};
#ifdef NEXORA_HAS_AMD_GPA
    SurfaceGpuTiming countersSample{};
    performance_.Read(slot, countersSample);
#endif
    auto &timing = completedGpuSlots_.Begin(slot, diagnostics_.gpuTiming);
    const auto deltas = submissionCounters_.Read(slot, timingSequences_[slot]);
    if (detail::CompleteGpuFrame(timing, timingSequences_[slot], timing.source, graphics.ms,
                                 skinTimed_[slot], {computeTimed_[slot], compute.ms},
                                 {copyTimed_[slot], copy.ms})) {
#ifdef NEXORA_HAS_AMD_GPA
      timing.shaderOccupancyPercent = countersSample.shaderOccupancyPercent;
      timing.localVideoMemoryBytes = countersSample.localVideoMemoryBytes;
      timing.localVideoMemoryOnly = countersSample.localVideoMemoryOnly;
      if (timing.localVideoMemoryOnly && timing.localVideoMemoryBytes && graphics.ms &&
          *graphics.ms > 0) {
        const double rate = *timing.localVideoMemoryBytes / *graphics.ms / 1e6;
        if (std::isfinite(rate))
          timing.memoryBandwidthGBps = rate;
      }
#endif
#ifdef NEXORA_HAS_INTEL_IGCL
      if (timing.completedSubmission > diagnostics_.gpuTiming.completedSubmission)
        intelCounters_.Collect(timing);
#endif
#ifdef NEXORA_HAS_NVIDIA_GPM
      if (timing.completedSubmission > diagnostics_.gpuTiming.completedSubmission)
        nvidiaCounters_.Collect(timing);
#endif
#ifdef NEXORA_HAS_NVPERF
      if (timing.completedSubmission > diagnostics_.gpuTiming.completedSubmission)
        nvPerf_.Collect(timing);
#endif
      detail::ApplySubmissionCounters(timing, deltas);
      timing.captureLabel = detail::CaptureLabel(SurfaceBackend::Dx12, captureId_,
                                                 timing.completedSubmission, pixAttached_);
      timing.tileProbeRecorded =
          visibility_[slot].replays || visibility_[slot].probeIndex < Visibility::Limit;
      timing.tileMapReplays = visibility_[slot].replays;
      timing.tileMapSkips = visibility_[slot].skipped;
      if (auto g = graphicsStats_.Read(slot)) {
        SurfacePipelineStatistics counters{g->VSInvocations, g->PSInvocations, g->CSInvocations};
        counters.clipperInvocations = g->CInvocations;
        counters.clipperPrimitivesOut = g->CPrimitives;
        if (computeTimed_[slot]) {
          if (auto c = computeStats_.Read(slot);
              c && c->CSInvocations <= UINT64_MAX - g->CSInvocations)
            counters.computeInvocations = g->CSInvocations + c->CSInvocations;
          else
            counters.computeInvocations.reset();
        }
        timing.pipelineStatistics = counters;
      }
      if (timing.skinDispatched)
        timing.skinMilliseconds =
            (computeTimed_[slot] ? read(computeReadback_.Get(), frames_ + slot, computeFrequency_)
                                 : read(gpuReadback_.Get(), frames_ + slot, timestampFrequency_))
                .ms;
      if (timing.copySubmitted)
        timing.copyOverlapMilliseconds = 0.0;
    }
    timing.computeOverlap =
        computeWindow_.Observe(graphics.start, graphics.ms, compute.start, compute.ms);
    timing.copyOverlap = copyWindow_.Observe(graphics.start, graphics.ms, copy.start, copy.ms);
    completedGpuSlots_.Publish(timing, diagnostics_.gpuTiming);
  }
  struct TextureHeap {
    detail::SurfaceMemory::Lease charge;
    ComPtr<ID3D12Heap> heap;
  };
  struct SparseHeap : TextureHeap {
    UINT first{};
    std::unique_ptr<SparseHeap> next;
  };
  using Pages = detail::TexturePages<TextureHeap>;
  Pages texturePages_;
  struct UiTexture final {
    ComPtr<ID3D12Resource> resource;
    UINT descriptor{};
    UINT srgbDescriptor{};
    std::uint32_t mipLevels{1};
    std::uint32_t width{}, height{};
    bool nearest{}, immutable{};
    Pages::Slice slice{};
    SparseHeap *sparseHeap{}; // Held by the reserved resource.
  };
#include "SpriteMaskDx12.inl"
  bool OnThread() const { return std::this_thread::get_id() == renderThread_; }
  bool CreateUiResources() {
    D3D12_DESCRIPTOR_HEAP_DESC descriptors{};
    descriptors.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    descriptors.NumDescriptors = kUiDescriptorHeapSize;
    descriptors.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    if (FAILED(device_->CreateDescriptorHeap(&descriptors, IID_PPV_ARGS(&uiDescriptors_))))
      return false;
    uiDescriptorIncrement_ =
        device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    D3D12_DESCRIPTOR_RANGE range{};
    range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    range.NumDescriptors = 1;
    range.BaseShaderRegister = 0;
    range.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;
    D3D12_ROOT_PARAMETER parameters[5]{};
    parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    parameters[0].Constants.ShaderRegister = 0;
    parameters[0].Constants.Num32BitValues = 4 + sizeof(Visibility::Constants) / 4;
    parameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    parameters[1].DescriptorTable.NumDescriptorRanges = 1;
    parameters[1].DescriptorTable.pDescriptorRanges = &range;
    parameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    parameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    parameters[2].Descriptor.ShaderRegister = 2;
    parameters[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_DESCRIPTOR_RANGE spriteMaskRange = range;
    spriteMaskRange.BaseShaderRegister = 8;
    spriteMaskRange.NumDescriptors = kMaximumSpriteMaskLayers;
    parameters[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    parameters[3].DescriptorTable = {1, &spriteMaskRange};
    parameters[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_STATIC_SAMPLER_DESC sampler{};
    sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.ShaderRegister = 0;
    sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    sampler.MaxLOD = D3D12_FLOAT32_MAX;
    D3D12_ROOT_SIGNATURE_DESC root{};
    parameters[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
    parameters[4].Descriptor.ShaderRegister = 3;
    parameters[4].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    root.NumParameters = 5;
    root.pParameters = parameters;
    D3D12_STATIC_SAMPLER_DESC samplers[3]{sampler, sampler, sampler};
    samplers[1].ShaderRegister = 4;
    samplers[2].ShaderRegister = 5;
    samplers[2].Filter = D3D12_FILTER_MIN_MAG_MIP_POINT;
    root.NumStaticSamplers = 3;
    root.pStaticSamplers = samplers;
    root.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
    ComPtr<ID3DBlob> signature, errors;
    if (FAILED(D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1, &signature,
                                           &errors)) ||
        FAILED(device_->CreateRootSignature(0, signature->GetBufferPointer(),
                                            signature->GetBufferSize(),
                                            IID_PPV_ARGS(&uiRootSignature_))))
      return false;
    sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_POINT;
    signature.Reset();
    if (FAILED(D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1, &signature,
                                           &errors)) ||
        FAILED(device_->CreateRootSignature(0, signature->GetBufferPointer(),
                                            signature->GetBufferSize(),
                                            IID_PPV_ARGS(&uiNearestRootSignature_))))
      return false;
    const std::string shader = std::string(sprite_mask_hlsl) + R"(
      cbuffer Transform : register(b0) { float2 scale; float2 translate; float4 sampleBounds; };
      struct VSInput { float2 position : POSITION; float2 uv : TEXCOORD0; float4 color : COLOR0; };
      struct PSInput { float4 position : SV_Position; float2 uv : TEXCOORD0; float4 color : COLOR0; };
      PSInput VSMain(VSInput input) { PSInput output; output.position = float4(input.position * scale + translate, 0, 1); output.uv = input.uv; output.color = input.color; return output; }
      struct SpriteInput { float2 origin : POSITION; float2 axisX : TEXCOORD0; float2 axisY : TEXCOORD1; float4 uv : TEXCOORD2; float4 color : COLOR0; };
      PSInput SpriteMain(SpriteInput input, uint id : SV_VertexID) {
        const float2 corners[6] = {float2(0,0),float2(1,0),float2(1,1),float2(0,0),float2(1,1),float2(0,1)};
        float2 corner = corners[id]; PSInput output;
        output.position = float4((input.origin + input.axisX * corner.x + input.axisY * corner.y) * scale + translate, 0, 1);
        output.uv = lerp(input.uv.xy, input.uv.zw, corner); output.color = input.color; return output;
      }
      Texture2D texture0 : register(t0); SamplerState sampler0 : register(s0);
      float4 PSMain(PSInput input) : SV_Target { float4 color = input.color * texture0.Sample(sampler0, clamp(input.uv, sampleBounds.xy, sampleBounds.zw)); color.a *= spriteMaskCoverage(input.position.xy); return color; }
    )";
    ComPtr<ID3DBlob> vertex, pixel;
    if (FAILED(D3DCompile(shader.data(), shader.size(), "NexoraEditorUi", nullptr, nullptr,
                          "VSMain", "vs_5_0", 0, 0, &vertex, &errors)) ||
        FAILED(D3DCompile(shader.data(), shader.size(), "NexoraEditorUi", nullptr, nullptr,
                          "PSMain", "ps_5_0", 0, 0, &pixel, &errors)))
      return false;
    const D3D12_INPUT_ELEMENT_DESC inputs[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(UiVertex, position),
         D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(UiVertex, uv),
         D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, offsetof(UiVertex, color),
         D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0}};
    D3D12_GRAPHICS_PIPELINE_STATE_DESC pipeline{};
    pipeline.pRootSignature = uiRootSignature_.Get();
    pipeline.VS = {vertex->GetBufferPointer(), vertex->GetBufferSize()};
    pipeline.PS = {pixel->GetBufferPointer(), pixel->GetBufferSize()};
    pipeline.BlendState.RenderTarget[0].BlendEnable = TRUE;
    pipeline.BlendState.RenderTarget[0].SrcBlend = D3D12_BLEND_SRC_ALPHA;
    pipeline.BlendState.RenderTarget[0].DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
    pipeline.BlendState.RenderTarget[0].BlendOp = D3D12_BLEND_OP_ADD;
    pipeline.BlendState.RenderTarget[0].SrcBlendAlpha = D3D12_BLEND_ONE;
    pipeline.BlendState.RenderTarget[0].DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
    pipeline.BlendState.RenderTarget[0].BlendOpAlpha = D3D12_BLEND_OP_ADD;
    pipeline.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    pipeline.SampleMask = UINT_MAX;
    pipeline.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    pipeline.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    pipeline.RasterizerState.DepthClipEnable = TRUE;
    pipeline.InputLayout = {inputs, static_cast<UINT>(std::size(inputs))};
    pipeline.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pipeline.NumRenderTargets = 1;
    pipeline.RTVFormats[0] =
        srgbUiOutput_ ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM;
    pipeline.SampleDesc.Count = 1;
    if (FAILED(device_->CreateGraphicsPipelineState(&pipeline, IID_PPV_ARGS(&uiPipeline_))))
      return false;
    CreateTilePipeline(pipeline, 0);
    pipeline.pRootSignature = uiNearestRootSignature_.Get();
    if (FAILED(device_->CreateGraphicsPipelineState(&pipeline, IID_PPV_ARGS(&uiNearestPipeline_))))
      return false;
    CreateTilePipeline(pipeline, 1);
    vertex.Reset();
    if (FAILED(D3DCompile(shader.data(), shader.size(), "NexoraSprite", nullptr, nullptr,
                          "SpriteMain", "vs_5_0", 0, 0, &vertex, &errors)))
      return false;
    const D3D12_INPUT_ELEMENT_DESC instanceInputs[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(SpriteGpuInstance, origin),
         D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(SpriteGpuInstance, axisX),
         D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1},
        {"TEXCOORD", 1, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(SpriteGpuInstance, axisY),
         D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1},
        {"TEXCOORD", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(SpriteGpuInstance, uv),
         D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1},
        {"COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, offsetof(SpriteGpuInstance, color),
         D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1}};
    pipeline.InputLayout = {instanceInputs, static_cast<UINT>(std::size(instanceInputs))};
    pipeline.VS = {vertex->GetBufferPointer(), vertex->GetBufferSize()};
    pipeline.pRootSignature = uiRootSignature_.Get();
    if (FAILED(device_->CreateGraphicsPipelineState(&pipeline, IID_PPV_ARGS(&spritePipeline_))))
      return false;
    CreateTilePipeline(pipeline, 2);
    pipeline.pRootSignature = uiNearestRootSignature_.Get();
    CreateTilePipeline(pipeline, 3);
    return SUCCEEDED(
        device_->CreateGraphicsPipelineState(&pipeline, IID_PPV_ARGS(&spriteNearestPipeline_)));
  }
  // A self-contained indexed/lit/depth-tested pipeline for the Rendering Room, independent of the
  // 2D CreateUiResources() pipeline above and of the offscreen rhi::Device (which this surface does
  // not use at all -- see Dx12Surface's own constructor for its own independent ID3D12Device).
  bool CreateSceneResources() {
    D3D12_DESCRIPTOR_RANGE range{};
    range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    range.NumDescriptors = 1;
    D3D12_ROOT_PARAMETER parameters[2]{};
    parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    parameters[0].Descriptor.ShaderRegister = 0;
    parameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    parameters[1].DescriptorTable = {1, &range};
    parameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_STATIC_SAMPLER_DESC sampler{};
    sampler.MaxAnisotropy = 1;
    sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    sampler.MaxLOD = D3D12_FLOAT32_MAX;
    sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_ROOT_SIGNATURE_DESC root{};
    root.NumParameters = 2;
    root.pParameters = parameters;
    root.NumStaticSamplers = 1;
    root.pStaticSamplers = &sampler;
    root.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
    ComPtr<ID3DBlob> signature, errors;
    if (FAILED(D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1, &signature,
                                           &errors)) ||
        FAILED(device_->CreateRootSignature(0, signature->GetBufferPointer(),
                                            signature->GetBufferSize(),
                                            IID_PPV_ARGS(&sceneRootSignature_))))
      return false;
    D3D12_DESCRIPTOR_HEAP_DESC sceneHeap{};
    sceneHeap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    sceneHeap.NumDescriptors = frames_ * 4;
    if (FAILED(device_->CreateDescriptorHeap(&sceneHeap, IID_PPV_ARGS(&sceneRtvHeap_))))
      return false;
    // Column-vector convention (row_major storage, mul(matrix, vector)) to match
    // Nexora::Math::Matrix4's documented "row-major storage, column vectors" layout -- uploaded
    // verbatim with no transpose. Faces are not culled: a convex opaque cube with depth testing
    // looks identical either way, so this sidesteps depending on the mesh's winding convention.
    constexpr char shader[] = R"(
      cbuffer SceneConstants : register(b0) {
        row_major float4x4 mvp;
        float3 lightDirection; float _pad0;
        float3 lightColor; float _pad1;
        float4 baseColor;
      };
      Texture2D materialTexture : register(t0);
      SamplerState materialSampler : register(s0);
      struct VSInput { float3 position : POSITION; float2 uv : TEXCOORD; float3 normal : NORMAL; float4 model0 : INSTANCE_MODEL0; float4 model1 : INSTANCE_MODEL1; float4 model2 : INSTANCE_MODEL2; float4 normal0 : INSTANCE_NORMAL0; float4 normal1 : INSTANCE_NORMAL1; float4 normal2 : INSTANCE_NORMAL2; float4 color : INSTANCE_COLOR; };
      struct PSInput { float4 position : SV_Position; float2 uv : TEXCOORD; float3 normal : NORMAL; float4 color : COLOR; };
      float3 SafeNormal(float3 value) {
        float magnitude = max(max(abs(value.x), abs(value.y)), abs(value.z));
        return magnitude > 0.0 ? normalize(value / magnitude) : float3(0, 0, 0);
      }
      PSInput VSMain(VSInput input) {
        PSInput output;
        float4 p = float4(input.position, 1.0);
        float3 world = float3(dot(input.model0, p), dot(input.model1, p), dot(input.model2, p));
        output.position = mul(mvp, float4(world, 1.0));
        float3 normal = SafeNormal(input.normal);
        output.normal = float3(dot(input.normal0.xyz, normal), dot(input.normal1.xyz, normal), dot(input.normal2.xyz, normal));
        output.color = input.color;
        output.uv = input.uv;
        return output;
      }
      float4 PSMain(PSInput input) : SV_Target {
        float3 n = SafeNormal(input.normal);
        float ndotl = saturate(dot(n, SafeNormal(-lightDirection)));
        float3 ambient = baseColor.rgb * 0.15;
        float3 lit = baseColor.rgb * lightColor * ndotl;
        return float4((ambient + lit) * input.color.rgb, baseColor.a * input.color.a) * materialTexture.Sample(materialSampler, input.uv);
      }
    )";
    ComPtr<ID3DBlob> vertex, pixel;
    if (FAILED(D3DCompile(shader, sizeof(shader), "NexoraRenderingRoom", nullptr, nullptr, "VSMain",
                          "vs_5_0", 0, 0, &vertex, &errors)) ||
        FAILED(D3DCompile(shader, sizeof(shader), "NexoraRenderingRoom", nullptr, nullptr, "PSMain",
                          "ps_5_0", 0, 0, &pixel, &errors)))
      return false;
    const D3D12_INPUT_ELEMENT_DESC inputs[] = {
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(SceneVertex, uv),
         D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(SceneVertex, position),
         D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(SceneVertex, normal),
         D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"INSTANCE_MODEL", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1,
         offsetof(SceneInstanceUpload, model) + 0, D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1},
        {"INSTANCE_MODEL", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1,
         offsetof(SceneInstanceUpload, model) + 16, D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA,
         1},
        {"INSTANCE_MODEL", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1,
         offsetof(SceneInstanceUpload, model) + 32, D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA,
         1},
        {"INSTANCE_NORMAL", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1,
         offsetof(SceneInstanceUpload, normal) + 0, D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA,
         1},
        {"INSTANCE_NORMAL", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1,
         offsetof(SceneInstanceUpload, normal) + 16, D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA,
         1},
        {"INSTANCE_NORMAL", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1,
         offsetof(SceneInstanceUpload, normal) + 32, D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA,
         1},
        {"INSTANCE_COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1,
         offsetof(SceneInstanceUpload, color), D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1}};
    D3D12_GRAPHICS_PIPELINE_STATE_DESC pipeline{};
    pipeline.pRootSignature = sceneRootSignature_.Get();
    pipeline.VS = {vertex->GetBufferPointer(), vertex->GetBufferSize()};
    pipeline.PS = {pixel->GetBufferPointer(), pixel->GetBufferSize()};
    pipeline.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    pipeline.SampleMask = UINT_MAX;
    pipeline.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    pipeline.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    pipeline.RasterizerState.DepthClipEnable = TRUE;
    pipeline.DepthStencilState.DepthEnable = TRUE;
    pipeline.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    pipeline.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS;
    pipeline.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    pipeline.InputLayout = {inputs, static_cast<UINT>(std::size(inputs))};
    pipeline.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pipeline.NumRenderTargets = 1;
    pipeline.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    pipeline.SampleDesc.Count = 1;
    if (FAILED(device_->CreateGraphicsPipelineState(&pipeline, IID_PPV_ARGS(&scenePipeline_))))
      return false;
    std::array<D3D12_DESCRIPTOR_RANGE, 9> pbrRanges{};
    std::array<D3D12_ROOT_PARAMETER, 11> pbrParameters{};
    for (UINT i = 0; i < 2; ++i) {
      pbrParameters[i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
      pbrParameters[i].Descriptor.ShaderRegister = i;
      pbrParameters[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    }
    std::array<D3D12_STATIC_SAMPLER_DESC, 9> pbrSamplers{};
    for (UINT i = 0; i < 9; ++i) {
      pbrRanges[i].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
      pbrRanges[i].NumDescriptors = 1;
      pbrRanges[i].BaseShaderRegister = i;
      pbrParameters[i + 2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
      pbrParameters[i + 2].DescriptorTable = {1, &pbrRanges[i]};
      pbrParameters[i + 2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
      pbrSamplers[i] = sampler;
      pbrSamplers[i].ShaderRegister = i;
      if (i == 4 || i == 5)
        pbrSamplers[i].AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
      if (i == 7) {
        pbrSamplers[i].Filter = D3D12_FILTER_MIN_MAG_MIP_POINT;
        pbrSamplers[i].AddressU = pbrSamplers[i].AddressV = pbrSamplers[i].AddressW =
            D3D12_TEXTURE_ADDRESS_MODE_BORDER;
        pbrSamplers[i].BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_WHITE;
      }
    }
    root.NumParameters = static_cast<UINT>(pbrParameters.size());
    root.pParameters = pbrParameters.data();
    root.NumStaticSamplers = static_cast<UINT>(pbrSamplers.size());
    root.pStaticSamplers = pbrSamplers.data();
    if (FAILED(D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1, &signature,
                                           &errors)) ||
        FAILED(device_->CreateRootSignature(0, signature->GetBufferPointer(),
                                            signature->GetBufferSize(),
                                            IID_PPV_ARGS(&scenePbrRootSignature_))))
      return false;
    if (FAILED(D3DCompile(scene_pbr_hlsl_vert, sizeof(scene_pbr_hlsl_vert), "NexoraSharedPbrVertex",
                          nullptr, nullptr, "pbrVertexMain", "vs_5_0", 0, 0, &vertex, &errors)) ||
        FAILED(D3DCompile(scene_pbr_hlsl_frag, sizeof(scene_pbr_hlsl_frag),
                          "NexoraSharedPbrFragment", nullptr, nullptr, "pbrFragmentMain", "ps_5_0",
                          0, 0, &pixel, &errors)))
      return false;
    std::array<D3D12_INPUT_ELEMENT_DESC, std::size(inputs) + 1> pbrInputs{};
    std::copy(std::begin(inputs), std::end(inputs), pbrInputs.begin());
    pbrInputs.back() = {"TANGENT",
                        0,
                        DXGI_FORMAT_R32G32B32A32_FLOAT,
                        0,
                        offsetof(SceneVertex, tangent),
                        D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,
                        0};
    pipeline.pRootSignature = scenePbrRootSignature_.Get();
    pipeline.VS = {vertex->GetBufferPointer(), vertex->GetBufferSize()};
    pipeline.PS = {pixel->GetBufferPointer(), pixel->GetBufferSize()};
    pipeline.InputLayout = {pbrInputs.data(), static_cast<UINT>(pbrInputs.size())};
    if (FAILED(device_->CreateGraphicsPipelineState(&pipeline, IID_PPV_ARGS(&scenePbrPipeline_))))
      return false;
    ComPtr<ID3DBlob> shadowPixel;
    if (FAILED(D3DCompile(scene_pbr_hlsl_shadow_frag, sizeof(scene_pbr_hlsl_shadow_frag),
                          "NexoraShadowDepth", nullptr, nullptr, "shadowFragmentMain", "ps_5_0", 0,
                          0, &shadowPixel, &errors)))
      return false;
    pipeline.pRootSignature = scenePbrRootSignature_.Get();
    pipeline.PS = {shadowPixel->GetBufferPointer(), shadowPixel->GetBufferSize()};
    pipeline.RTVFormats[0] = DXGI_FORMAT_R32_FLOAT;
    if (FAILED(device_->CreateGraphicsPipelineState(&pipeline, IID_PPV_ARGS(&shadowPipeline_))))
      return false;
    pipeline.pRootSignature = scenePbrRootSignature_.Get();
    pipeline.PS = {pixel->GetBufferPointer(), pixel->GetBufferSize()};
    pipeline.RTVFormats[0] = DXGI_FORMAT_R16G16B16A16_FLOAT;
    if (FAILED(device_->CreateGraphicsPipelineState(&pipeline, IID_PPV_ARGS(&sceneHdrPipeline_))))
      return false;
    auto &blend = pipeline.BlendState.RenderTarget[0];
    blend.BlendEnable = TRUE;
    blend.SrcBlend = D3D12_BLEND_ONE;
    blend.DestBlend = D3D12_BLEND_BLEND_FACTOR;
    blend.BlendOp = D3D12_BLEND_OP_ADD;
    blend.SrcBlendAlpha = D3D12_BLEND_ONE;
    blend.DestBlendAlpha = D3D12_BLEND_ONE;
    blend.BlendOpAlpha = D3D12_BLEND_OP_MIN;
    pipeline.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
    if (FAILED(
            device_->CreateGraphicsPipelineState(&pipeline, IID_PPV_ARGS(&sceneHdrBlendPipeline_))))
      return false;
    blend.BlendEnable = FALSE;
    D3D12_DESCRIPTOR_RANGE toneRange{};
    toneRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    toneRange.NumDescriptors = 1;
    D3D12_ROOT_PARAMETER toneParameters[2]{};
    toneParameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    toneParameters[0].Constants = {0, 0, sizeof(ToneParametersUpload) / sizeof(float)};
    toneParameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    toneParameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    toneParameters[1].DescriptorTable = {1, &toneRange};
    toneParameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    root.NumParameters = 2;
    root.pParameters = toneParameters;
    root.NumStaticSamplers = 1;
    root.pStaticSamplers = &sampler;
    if (FAILED(D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1, &signature,
                                           &errors)) ||
        FAILED(device_->CreateRootSignature(0, signature->GetBufferPointer(),
                                            signature->GetBufferSize(),
                                            IID_PPV_ARGS(&toneRootSignature_))))
      return false;
    if (FAILED(D3DCompile(scene_tonemap_hlsl_vert, sizeof(scene_tonemap_hlsl_vert),
                          "NexoraToneVertex", nullptr, nullptr, "toneVertexMain", "vs_5_0", 0, 0,
                          &vertex, &errors)) ||
        FAILED(D3DCompile(scene_tonemap_hlsl_frag, sizeof(scene_tonemap_hlsl_frag),
                          "NexoraToneFragment", nullptr, nullptr, "toneFragmentMain", "ps_5_0", 0,
                          0, &pixel, &errors))) {
      if (errors)
        std::fwrite(errors->GetBufferPointer(), 1,
                    std::min<std::size_t>(errors->GetBufferSize(), 4096), stderr);
      return false;
    }
    pipeline.pRootSignature = toneRootSignature_.Get();
    pipeline.VS = {vertex->GetBufferPointer(), vertex->GetBufferSize()};
    pipeline.PS = {pixel->GetBufferPointer(), pixel->GetBufferSize()};
    const D3D12_INPUT_ELEMENT_DESC toneInputs[]{{"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0,
                                                 D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
                                                {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0,
                                                 2 * sizeof(float),
                                                 D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0}};
    pipeline.InputLayout = {toneInputs, 2};
    pipeline.DepthStencilState.DepthEnable = FALSE;
    pipeline.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
    pipeline.DSVFormat = DXGI_FORMAT_UNKNOWN;
    pipeline.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    return SUCCEEDED(device_->CreateGraphicsPipelineState(&pipeline, IID_PPV_ARGS(&tonePipeline_)));
  }
  void ResetSecondarySceneTarget(UINT slot) {
    secondarySceneColors_[slot].Reset();
    secondarySceneTargetStates_[slot] = {};
  }
  void ResetSceneTargets(UINT slot) {
    ResetSecondarySceneTarget(slot);
    reflectionColors_[slot].Reset();
    refractionColors_[slot].Reset();
    sceneColors_[slot].Reset();
    shadowColors_[slot].Reset();
    shadowDepths_[slot].Reset();
    sceneTargetStates_[slot] = {};
  }
  void TransitionSceneTarget(ID3D12Resource *resource, D3D12_RESOURCE_STATES &state,
                             D3D12_RESOURCE_STATES next,
                             ID3D12GraphicsCommandList *recording = nullptr) {
    if (state == next)
      return;
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, state, next};
    (recording ? recording : commands_.Get())->ResourceBarrier(1, &barrier);
    state = next;
  }
  bool RecordShadow(const SceneDrawData &draw, D3D12_GPU_VIRTUAL_ADDRESS geometry,
                    D3D12_GPU_VIRTUAL_ADDRESS constants, std::size_t vertexSize,
                    std::size_t indexSize, std::size_t instanceOffset, std::size_t instanceCount,
                    D3D12_GPU_VIRTUAL_ADDRESS materials, std::size_t materialStride,
                    bool reuseTargets) {
    const auto resolution = draw.shadow->resolution;
    D3D12_RESOURCE_DESC descriptor{};
    descriptor.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    descriptor.Width = descriptor.Height = resolution;
    descriptor.DepthOrArraySize = descriptor.MipLevels = 1;
    descriptor.SampleDesc.Count = 1;
    descriptor.Format = DXGI_FORMAT_R32_FLOAT;
    descriptor.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    heap.CreationNodeMask = heap.VisibleNodeMask = 1;
    D3D12_CLEAR_VALUE clear{};
    clear.Format = DXGI_FORMAT_R32_FLOAT;
    clear.Color[0] = 1;
    if (!reuseTargets && FAILED(CreateResource(&heap, D3D12_HEAP_FLAG_NONE, &descriptor,
                                               D3D12_RESOURCE_STATE_RENDER_TARGET, &clear,
                                               IID_PPV_ARGS(&shadowColors_[frame_]))))
      return false;
    if (reuseTargets)
      TransitionSceneTarget(shadowColors_[frame_].Get(), sceneTargetStates_[frame_].shadowState,
                            D3D12_RESOURCE_STATE_RENDER_TARGET);
    descriptor.Format = DXGI_FORMAT_D32_FLOAT;
    descriptor.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
    clear.Format = DXGI_FORMAT_D32_FLOAT;
    clear.DepthStencil = {1, 0};
    if (!reuseTargets && FAILED(CreateResource(&heap, D3D12_HEAP_FLAG_NONE, &descriptor,
                                               D3D12_RESOURCE_STATE_DEPTH_WRITE, &clear,
                                               IID_PPV_ARGS(&shadowDepths_[frame_]))))
      return false;
    auto rtv = sceneRtvHeap_->GetCPUDescriptorHandleForHeapStart();
    rtv.ptr += SIZE_T(frames_ + frame_) * increment_;
    device_->CreateRenderTargetView(shadowColors_[frame_].Get(), nullptr, rtv);
    auto dsv = dsvHeap_->GetCPUDescriptorHandleForHeapStart();
    dsv.ptr += SIZE_T(frames_ + frame_) * dsvIncrement_;
    device_->CreateDepthStencilView(shadowDepths_[frame_].Get(), nullptr, dsv);
    auto srv = uiDescriptors_->GetCPUDescriptorHandleForHeapStart();
    srv.ptr += SIZE_T(kMaximumFrames + frame_) * uiDescriptorIncrement_;
    D3D12_SHADER_RESOURCE_VIEW_DESC view{};
    view.Format = DXGI_FORMAT_R32_FLOAT;
    view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    view.Texture2D.MipLevels = 1;
    device_->CreateShaderResourceView(shadowColors_[frame_].Get(), &view, srv);
    const float color[4]{1, 1, 1, 1};
    commands_->ClearRenderTargetView(rtv, color, 0, nullptr);
    commands_->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, 1, 0, 0, nullptr);
    commands_->OMSetRenderTargets(1, &rtv, FALSE, &dsv);
    commands_->SetGraphicsRootSignature(scenePbrRootSignature_.Get());
    commands_->SetPipelineState(shadowPipeline_.Get());
    commands_->SetGraphicsRootConstantBufferView(0, constants);
    const D3D12_VIEWPORT viewport{
        0, 0, static_cast<float>(resolution), static_cast<float>(resolution), 0, 1};
    const D3D12_RECT scissor{0, 0, static_cast<LONG>(resolution), static_cast<LONG>(resolution)};
    commands_->RSSetViewports(1, &viewport);
    commands_->RSSetScissorRects(1, &scissor);
    commands_->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    const SceneMeshBatch whole{0, static_cast<std::uint32_t>(draw.indices.size()), 0,
                               static_cast<std::uint32_t>(instanceCount), 0};
    const auto batches =
        draw.batches.empty() ? std::span<const SceneMeshBatch>(&whole, 1) : draw.batches;
    ID3D12DescriptorHeap *heaps[]{uiDescriptors_.Get()};
    commands_->SetDescriptorHeaps(1, heaps);
    std::optional<std::uint32_t> boundMaterial;
    for (const auto &batch : batches) {
      const auto material = ResolveSceneMaterial(draw, batch.materialIndex);
      if (!material.castsShadow)
        continue;
      diagnostics_.sceneShadowInstances += batch.instanceCount;
      if (boundMaterial != batch.materialIndex) {
        commands_->SetGraphicsRootConstantBufferView(
            1, materials + batch.materialIndex * materialStride + 256);
        auto handle = uiDescriptors_->GetGPUDescriptorHandleForHeapStart();
        const auto id = material.textureId ? material.textureId : UINT64_MAX;
        handle.ptr += UINT64(sceneTextures_.at(id).srgbDescriptor) * uiDescriptorIncrement_;
        commands_->SetGraphicsRootDescriptorTable(2, handle);
        boundMaterial = batch.materialIndex;
      }
      const auto firstIndex =
          BindSceneMesh(batch, static_cast<std::size_t>(&batch - batches.data()), geometry,
                        vertexSize, indexSize, instanceOffset, instanceCount);
      commands_->DrawIndexedInstanced(batch.indexCount, batch.instanceCount, firstIndex, 0,
                                      batch.firstInstance);
    }
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {shadowColors_[frame_].Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                          D3D12_RESOURCE_STATE_RENDER_TARGET,
                          D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
    commands_->ResourceBarrier(1, &barrier);
    sceneTargetStates_[frame_].shadowState = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    return true;
  }
  bool DispatchSkin(D3D12_GPU_VIRTUAL_ADDRESS vertices, D3D12_GPU_VIRTUAL_ADDRESS weights,
                    D3D12_GPU_VIRTUAL_ADDRESS palette, UINT count) {
    static_assert(sizeof(SceneVertex) == 48 && offsetof(SceneVertex, tangent) == 32);
    static_assert(sizeof(SceneSkinJoint) == 128 && sizeof(SceneSkinWeights) == 32);
    auto &slot = ActiveSceneUpload();
    const auto bytes = sizeof(SceneVertex) * count;
    if (!slot.output || slot.output->GetDesc().Width < bytes) {
      D3D12_HEAP_PROPERTIES heap{};
      heap.Type = D3D12_HEAP_TYPE_DEFAULT;
      heap.CreationNodeMask = heap.VisibleNodeMask = 1;
      D3D12_RESOURCE_DESC desc{};
      desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
      desc.Width = bytes;
      desc.Height = desc.DepthOrArraySize = desc.MipLevels = 1;
      desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
      desc.SampleDesc.Count = 1;
      desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
      ComPtr<ID3D12Resource> output;
      if (FAILED(CreateResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                                D3D12_RESOURCE_STATE_UNORDERED_ACCESS, nullptr,
                                IID_PPV_ARGS(&output))))
        return false;
      slot.output = std::move(output);
      slot.outputState = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    }
    if (computeQueue_ && !computing_) {
      auto *allocator = computeAllocators_[frame_].Get();
      if (FAILED(allocator->Reset()) || FAILED(computeCommands_->Reset(allocator, nullptr)))
        return false;
      computing_ = true;
      computeStats_.Begin(computeCommands_.Get(), frame_);
      if (computeQueries_)
        computeCommands_->EndQuery(computeQueries_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 2 * frame_);
    }
    auto *recording = computing_ ? computeCommands_.Get() : commands_.Get();
    auto *queries = computing_ ? computeQueries_.Get() : gpuQueries_.Get();
    auto *readback = computing_ ? computeReadback_.Get() : gpuReadback_.Get();
    TransitionSceneTarget(slot.output.Get(), slot.outputState,
                          D3D12_RESOURCE_STATE_UNORDERED_ACCESS, recording);
    recording->SetComputeRootSignature(skinRoot_.Get());
    recording->SetPipelineState(skinPipeline_.Get());
    recording->SetComputeRootShaderResourceView(0, vertices);
    recording->SetComputeRootShaderResourceView(1, weights);
    recording->SetComputeRootShaderResourceView(2, palette);
    recording->SetComputeRootUnorderedAccessView(3, slot.output->GetGPUVirtualAddress());
    recording->SetComputeRoot32BitConstant(4, count, 0);
    const UINT first = 2 * (frames_ + frame_);
    if (queries && !skinTimed_[frame_])
      recording->EndQuery(queries, D3D12_QUERY_TYPE_TIMESTAMP, first);
    recording->Dispatch((count + 63) / 64, 1, 1);
    if (queries && !skinTimed_[frame_]) {
      recording->EndQuery(queries, D3D12_QUERY_TYPE_TIMESTAMP, first + 1);
      recording->ResolveQueryData(queries, D3D12_QUERY_TYPE_TIMESTAMP, first, 2, readback,
                                  first * sizeof(std::uint64_t));
    }
    skinTimed_[frame_] = true;
    // Release the UAV on compute. The dependent graphics list implicitly
    // promotes this buffer for vertex reads and it decays to COMMON on completion.
    TransitionSceneTarget(slot.output.Get(), slot.outputState,
                          computing_ ? D3D12_RESOURCE_STATE_COMMON
                                     : D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER,
                          recording);
    return true;
  }
  bool EnsureSceneUpload(std::size_t required) {
    const auto before = ActiveSceneUpload().allocation.Get();
    if (!CreateUploadAllocation(ActiveSceneUpload().allocation, ActiveSceneUpload().capacity,
                                required))
      return false;
    if (ActiveSceneUpload().allocation.Get() != before)
      ActiveSceneUpload().geometry.Clear(diagnostics_.sceneGeometryUploadCache);
    return true;
  }
  bool CompleteSubmittedWork() {
    if (!queue_ || !fence_ || !event_ || FAILED(queue_->Signal(fence_.Get(), ++fenceValue_)) ||
        FAILED(fence_->SetEventOnCompletion(fenceValue_, event_)) ||
        WaitForSingleObject(event_, INFINITE) != WAIT_OBJECT_0)
      return false;
    const auto completed = fence_->GetCompletedValue();
    return completed != UINT64_MAX && completed >= fenceValue_;
  }
  void DescribeHeapPages(SurfaceMemoryProfile &profile) const override {
    meshResidency_.Describe(profile);
    texturePages_.Describe(profile);
  }
  static bool WriteMesh(Dx12MeshAllocation &a, std::size_t offset,
                        const detail::MeshGeometryKey &key) {
    void *mapped{};
    const D3D12_RANGE none{0, 0};
    if (FAILED(a.buffer->Map(0, &none, &mapped)))
      return false;
    std::memcpy(static_cast<std::byte *>(mapped) + offset, key.Data(), key.Bytes());
    const D3D12_RANGE range{offset, offset + key.Bytes()};
    a.buffer->Unmap(0, &range);
    return true;
  }
  std::optional<std::size_t> RetainMesh(const detail::MeshGeometryView &view) {
    return meshResidency_.Retain(
        view, diagnostics_.sceneGeometryResidency, gpuMemory_.Enabled(),
        [&](Dx12MeshAllocation &allocation, std::size_t capacity) -> std::size_t {
          D3D12_RESOURCE_DESC desc{};
          desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
          desc.Width = capacity;
          desc.Height = 1;
          desc.DepthOrArraySize = desc.MipLevels = 1;
          desc.SampleDesc.Count = 1;
          desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
          const auto requirements = device_->GetResourceAllocationInfo(0, 1, &desc);
          if (requirements.SizeInBytes > (8u << 20))
            return 0;
          D3D12_HEAP_PROPERTIES heap{};
          heap.Type = D3D12_HEAP_TYPE_UPLOAD;
          heap.CreationNodeMask = heap.VisibleNodeMask = 1;

          if (FAILED(CreateResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                                    D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                    IID_PPV_ARGS(&allocation.buffer))))
            return 0;
          return requirements.SizeInBytes;
        },
        WriteMesh, [&] { return CompleteSubmittedWork(); });
  }
  std::uint32_t BindSceneMesh(const SceneMeshBatch &batch, std::size_t ordinal,
                              D3D12_GPU_VIRTUAL_ADDRESS frameGeometry, std::size_t vertexBytes,
                              std::size_t indexBytes, std::size_t instanceOffset,
                              std::size_t instanceCount) {
    const auto slot = ordinal < meshBindings_.size() ? meshBindings_[ordinal] : UINT8_MAX;
    const auto *resident = slot == UINT8_MAX ? nullptr : &meshResidency_.At(slot);
    const auto geometry = resident
                              ? resident->resource.page->resource.buffer->GetGPUVirtualAddress() +
                                    resident->resource.offset
                              : frameGeometry;
    const auto vertices = resident ? resident->key.VertexBytes() : vertexBytes;
    const auto indices = resident ? resident->key.Bytes() - vertices : indexBytes;
    const D3D12_VERTEX_BUFFER_VIEW views[]{
        {ActiveSceneUpload().skinned ? ActiveSceneUpload().output->GetGPUVirtualAddress()
                                     : geometry,
         static_cast<UINT>(vertices), sizeof(SceneVertex)},
        {frameGeometry + instanceOffset,
         static_cast<UINT>(instanceCount * sizeof(SceneInstanceUpload)),
         sizeof(SceneInstanceUpload)}};
    const D3D12_INDEX_BUFFER_VIEW indexView{geometry + vertices, static_cast<UINT>(indices),
                                            DXGI_FORMAT_R16_UINT};
    commands_->IASetVertexBuffers(0, 2, views);
    commands_->IASetIndexBuffer(&indexView);
    return resident ? 0 : batch.firstIndex;
  }
  bool CreateUploadAllocation(ComPtr<ID3D12Resource> &resource, std::size_t &capacity,
                              std::size_t required) {
    return detail::EnsureUploadAllocation(
        resource, capacity, required,
        [&](ComPtr<ID3D12Resource> &candidate, std::size_t candidateCapacity) {
          D3D12_HEAP_PROPERTIES heap{};
          heap.Type = D3D12_HEAP_TYPE_UPLOAD;
          heap.CreationNodeMask = 1;
          heap.VisibleNodeMask = 1;
          D3D12_RESOURCE_DESC buffer{};
          buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
          buffer.Width = candidateCapacity;
          buffer.Height = 1;
          buffer.DepthOrArraySize = 1;
          buffer.MipLevels = 1;
          buffer.SampleDesc.Count = 1;
          buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
          return SUCCEEDED(CreateResource(&heap, D3D12_HEAP_FLAG_NONE, &buffer,
                                          D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                          IID_PPV_ARGS(&candidate)));
        });
  }
  bool EnsureUiUpload(std::size_t required) {
    const auto before = uiUploads_[frame_].Get();
    if (!CreateUploadAllocation(uiUploads_[frame_], uiUploadCapacity_[frame_], required))
      return false;
    if (uiUploads_[frame_].Get() != before)
      ++diagnostics_.nativeUiBufferReallocations;
    return true;
  }
  bool BeginTextureCopy() {
    if (copyQueue_ && !copying_) {
      if (FAILED(copyAllocators_[frame_]->Reset()) ||
          FAILED(copyCommands_->Reset(copyAllocators_[frame_].Get(), nullptr)))
        copyQueue_.Reset();
      else {
        copying_ = true;
        if (copyQueries_)
          copyCommands_->EndQuery(copyQueries_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 2 * frame_);
      }
    }
    return copying_;
  }
#include "SparseAtlasDx12.inl"
#include "TexturePagesDx12.inl"
  bool UploadUiTexture(UiTextureUpload upload, bool scene = false, std::uint32_t mipLevels = 1,
                       bool linear = false, bool replaceSparse = false) {
    auto &textures = linear ? linearSceneTextures_ : scene ? sceneTextures_ : uiTextures_;
    std::vector<std::byte> decoded;
    if (upload.blockBytes) {
      if (scene || !upload.textureId || !(mipLevels = upload.ValidLevels()))
        return false;
      if (upload.width % 4 || upload.height % 4)
        detail::ExpandAtlas(upload, decoded);
    } else if (upload.textureId == 0 || upload.width == 0 || upload.height == 0 ||
               upload.rowPitch != upload.width * (linear ? 8U : 4U) ||
               upload.pixels.size() !=
                   (linear ? SceneLinearTextureByteSize(upload.width, upload.height, mipLevels)
                           : SceneRgbaTextureByteSize(upload.width, upload.height, mipLevels)))
      return false;
    if (!scene && !replaceSparse) {
      const auto previous = textures.find(upload.textureId);
      if (previous != textures.end() && previous->second.immutable)
        return upload.immutable && previous->second.width == upload.width &&
               previous->second.height == upload.height &&
               previous->second.nearest == upload.nearest;
    }
    const UINT descriptorCount = scene && !linear ? 2U : 1U;
    if (freeUiDescriptors_.size() + 4096U - nextUiDescriptor_ < descriptorCount)
      return false;
    D3D12_HEAP_PROPERTIES defaultHeap{};
    defaultHeap.Type = D3D12_HEAP_TYPE_DEFAULT;
    defaultHeap.CreationNodeMask = 1;
    defaultHeap.VisibleNodeMask = 1;
    D3D12_RESOURCE_DESC texture{};
    texture.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    texture.Width = upload.width;
    texture.Height = upload.height;
    texture.DepthOrArraySize = 1;
    texture.MipLevels = static_cast<UINT16>(mipLevels);
    texture.Format = upload.blockBytes
                         ? (upload.blockBytes == 8 ? DXGI_FORMAT_BC1_UNORM : DXGI_FORMAT_BC3_UNORM)
                     : linear ? DXGI_FORMAT_R16G16B16A16_FLOAT
                     : scene  ? DXGI_FORMAT_R8G8B8A8_TYPELESS
                              : DXGI_FORMAT_R8G8B8A8_UNORM;
    texture.SampleDesc.Count = 1;
    ComPtr<ID3D12Resource> resource;
    BeginTextureCopy();
    const auto initial = copying_ ? D3D12_RESOURCE_STATE_COMMON : D3D12_RESOURCE_STATE_COPY_DEST;
    auto slice =
        (scene || upload.immutable)
            ? AllocateTexture(detail::TextureKey::For(upload.textureId, scene, linear), texture)
            : Pages::Slice{};
    // Old ranges are held past the owning fence. Separate ExecuteCommandLists
    // calls give placed resources the required aliasing boundary on reuse.
    if (!PlaceTexture(slice, texture, initial, resource)) {
      slice.reset();
      if (FAILED(CreateResource(&defaultHeap, D3D12_HEAP_FLAG_NONE, &texture, initial, nullptr,
                                IID_PPV_ARGS(&resource))))
        return false;
    }
    std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> footprints(mipLevels);
    std::vector<UINT> rowCounts(mipLevels);
    std::vector<UINT64> rowSizes(mipLevels);
    UINT64 totalBytes{};
    device_->GetCopyableFootprints(&texture, 0, mipLevels, 0, footprints.data(), rowCounts.data(),
                                   rowSizes.data(), &totalBytes);
    D3D12_HEAP_PROPERTIES uploadHeap{};
    uploadHeap.Type = D3D12_HEAP_TYPE_UPLOAD;
    uploadHeap.CreationNodeMask = 1;
    uploadHeap.VisibleNodeMask = 1;
    D3D12_RESOURCE_DESC stagingDesc{};
    stagingDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    stagingDesc.Width = totalBytes;
    stagingDesc.Height = 1;
    stagingDesc.DepthOrArraySize = 1;
    stagingDesc.MipLevels = 1;
    stagingDesc.SampleDesc.Count = 1;
    stagingDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> staging;
    if (FAILED(CreateResource(&uploadHeap, D3D12_HEAP_FLAG_NONE, &stagingDesc,
                              D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&staging))))
      return false;
    void *mapped = nullptr;
    D3D12_RANGE noRead{0, 0};
    if (FAILED(staging->Map(0, &noRead, &mapped)))
      return false;
    std::size_t sourceOffset = 0;
    for (std::uint32_t level = 0; level < mipLevels; ++level) {
      const auto &footprint = footprints[level];
      for (UINT row = 0; row < rowCounts[level]; ++row)
        std::memcpy(static_cast<std::byte *>(mapped) + footprint.Offset +
                        static_cast<std::size_t>(row) * footprint.Footprint.RowPitch,
                    upload.pixels.data() + sourceOffset +
                        static_cast<std::size_t>(row) * rowSizes[level],
                    static_cast<std::size_t>(rowSizes[level]));
      sourceOffset += static_cast<std::size_t>(rowSizes[level]) * rowCounts[level];
    }
    staging->Unmap(0, nullptr);
    // Reserve all ownership and retirement records before recording references.
    retired_[frame_].reserve(retired_[frame_].size() + 2);
    retiredUiDescriptors_[frame_].reserve(retiredUiDescriptors_[frame_].size() + 2);
    auto [published, inserted] = textures.try_emplace(upload.textureId);
    for (std::uint32_t level = 0; level < mipLevels; ++level) {
      D3D12_TEXTURE_COPY_LOCATION destination{};
      destination.pResource = resource.Get();
      destination.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
      destination.SubresourceIndex = level;
      D3D12_TEXTURE_COPY_LOCATION source{};
      source.pResource = staging.Get();
      source.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
      source.PlacedFootprint = footprints[level];
      (copying_ ? copyCommands_.Get() : commands_.Get())
          ->CopyTextureRegion(&destination, 0, 0, 0, &source, nullptr);
    }
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {resource.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, initial,
                          D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
    commands_->ResourceBarrier(1, &barrier);
    if (!inserted)
      RetireTexture(published->second);
    UiTexture next{resource,
                   0,
                   0,
                   mipLevels,
                   upload.width,
                   upload.height,
                   upload.nearest,
                   !scene && upload.immutable,
                   std::move(slice)};
    CreateTextureViews(next);
    published->second = std::move(next);
    retired_[frame_].push_back(staging);
    if (scene)
      ++diagnostics_.sceneTextureUploads;
    else
      ++diagnostics_.nativeUiTextureUploads;
    return true;
  }
  bool CreateSwapchain(UINT w, UINT h) {
    if (!w || !h)
      return true;
    DXGI_SWAP_CHAIN_DESC1 d{};
    d.Width = w;
    d.Height = h;
    d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    d.SampleDesc.Count = 1;
    d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    d.BufferCount = frames_;
    d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    d.Flags = SwapchainFlags();
    ComPtr<IDXGISwapChain1> s;
    if (FAILED(factory_->CreateSwapChainForHwnd(queue_.Get(), window_, &d, nullptr, nullptr, &s)))
      return false;
    if (FAILED(s.As(&swapchain_)))
      return false;
    if (mode_ == PresentMode::VSync) {
      // Retain CPU/GPU overlap while bounding the presentation queue to the upload slots.
      if (FAILED(swapchain_->SetMaximumFrameLatency(frames_)))
        return false;
      frameReady_ = swapchain_->GetFrameLatencyWaitableObject();
      if (!frameReady_)
        return false;
    }
    factory_->MakeWindowAssociation(window_, DXGI_MWA_NO_ALT_ENTER);
    return RebuildBuffers();
  }
  UINT SwapchainFlags() const noexcept {
    return (allowTearing_ ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0) |
           (mode_ == PresentMode::VSync ? DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT : 0);
  }
  bool RebuildBuffers() {
    for (UINT i = 0; i < frames_; ++i) {
      if (FAILED(swapchain_->GetBuffer(i, IID_PPV_ARGS(&buffers_[i]))))
        return false;
      auto r = heap_->GetCPUDescriptorHandleForHeapStart();
      r.ptr += SIZE_T(i) * increment_;
      D3D12_RENDER_TARGET_VIEW_DESC view{};
      view.Format = srgbUiOutput_ ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM;
      view.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
      device_->CreateRenderTargetView(buffers_[i].Get(), &view, r);
    }
    return RebuildDepthBuffers();
  }
  bool RebuildDepthBuffers() {
    if (!dsvHeap_)
      return true;
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    heap.CreationNodeMask = 1;
    heap.VisibleNodeMask = 1;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = width_;
    desc.Height = height_;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.Format = DXGI_FORMAT_D32_FLOAT;
    desc.SampleDesc.Count = 1;
    desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
    D3D12_CLEAR_VALUE clear{};
    clear.Format = DXGI_FORMAT_D32_FLOAT;
    clear.DepthStencil.Depth = 1.0f;
    for (UINT i = 0; i < frames_; ++i) {
      depthBuffers_[i].Reset();
      if (FAILED(CreateResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                                D3D12_RESOURCE_STATE_DEPTH_WRITE, &clear,
                                IID_PPV_ARGS(&depthBuffers_[i]))))
        return false;
      auto d = dsvHeap_->GetCPUDescriptorHandleForHeapStart();
      d.ptr += SIZE_T(i) * dsvIncrement_;
      device_->CreateDepthStencilView(depthBuffers_[i].Get(), nullptr, d);
    }
    return true;
  }
  SurfaceStatus ApplyResize() {
    if (!dirty_.exchange(false))
      return (!width_ || !height_) ? SurfaceStatus::ZeroExtent : SurfaceStatus::Ready;
    auto w = pendingWidth_.load(), h = pendingHeight_.load();
    if (!w || !h) {
      width_ = w;
      height_ = h;
      return SurfaceStatus::ZeroExtent;
    }
    const auto previous = gpuMemory_.Usage().swapchainBytes;
    if (!gpuMemory_.Images(w, h, frames_, true)) {
      dirty_.store(true);
      return SurfaceStatus::BudgetExceeded;
    }
    if (FAILED(queue_->Signal(fence_.Get(), ++fenceValue_)) ||
        FAILED(fence_->SetEventOnCompletion(fenceValue_, event_)) ||
        WaitForSingleObject(event_, INFINITE) != WAIT_OBJECT_0 ||
        fence_->GetCompletedValue() == UINT64_MAX) {
      gpuMemory_.RestoreImages(previous);
      return SurfaceStatus::DeviceLost;
    }
    ResetTwoDLinearFrames();
    for (UINT slot = 0; slot < frames_; ++slot) {
      CollectGpuTiming(slot);
      ResetSceneTargets(slot);
      for (auto &upload : sceneUploads_[slot])
        upload.geometry.Clear(diagnostics_.sceneGeometryUploadCache);
    }
    for (auto &b : buffers_)
      b.Reset();
    auto hr =
        swapchain_->ResizeBuffers(frames_, w, h, DXGI_FORMAT_R8G8B8A8_UNORM, SwapchainFlags());
    diagnostics_.lastPlatformResult = hr;
    if (FAILED(hr)) {
      gpuMemory_.RestoreImages(previous);
      dirty_.store(true);
      return hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET
                 ? SurfaceStatus::DeviceLost
                 : SurfaceStatus::OutOfDate;
    }
    gpuMemory_.RestoreImages(gpuMemory_.Usage().swapchainBytes);
    width_ = w;
    height_ = h;
    const auto refusals = gpuMemory_.Usage().refusals;
    if (!RebuildBuffers()) {
      if (gpuMemory_.Usage().refusals == refusals)
        return SurfaceStatus::SurfaceLost;
      for (auto &depth : depthBuffers_)
        depth.Reset();
      dirty_.store(true);
      return SurfaceStatus::BudgetExceeded;
    }
    ++diagnostics_.resizeGenerations;
    return SurfaceStatus::Ready;
  }
  std::thread::id renderThread_;
  HWND window_{};
  uint32_t width_{}, height_{};
  UINT frames_{}, frame_{};
  PresentMode mode_{};
  detail::NativeSubmissionCounters<kMaximumFrames> submissionCounters_;
  detail::CompletedGpuSlots<kMaximumFrames> completedGpuSlots_;
  std::uint64_t captureId_{};
  bool pixAttached_{};
  bool gpuTimingEnabled_{};
#ifdef NEXORA_HAS_NVPERF
  detail::Dx12NvPerf nvPerf_;
#endif
#ifdef NEXORA_HAS_INTEL_IGCL
  detail::IntelDeviceCounters intelCounters_;
#endif
#ifdef NEXORA_HAS_NVIDIA_GPM
  detail::NvidiaDeviceCounters nvidiaCounters_;
#endif
#ifdef NEXORA_HAS_AMD_GPA
  detail::Dx12Performance<kMaximumFrames> performance_;
#endif
  bool srgbUiOutput_{};
  bool allowTearing_{}, valid_{}, destroyed_{}, acquired_{};
  bool sceneDrawn_{}, sceneOffscreen_{}, sceneComposited_{}, uiDrawn_{}, compositeDrawn_{};
  std::atomic<uint32_t> pendingWidth_{}, pendingHeight_{};
  std::atomic_bool dirty_{};
  HANDLE event_{};
  HANDLE frameReady_{};
  UINT increment_{};
  UINT uiDescriptorIncrement_{};
  UINT nextUiDescriptor_{5 * kMaximumFrames}; // Fence-owned HDR SRVs reserve the first frame slots.
  std::vector<UINT> freeUiDescriptors_;
  std::array<std::vector<UINT>, kMaximumFrames> retiredUiDescriptors_;
  uint64_t fenceValue_{};
  std::array<uint64_t, kMaximumFrames> fenceValues_{};
  SurfaceDiagnostics diagnostics_{};
  detail::MeshPages<Dx12MeshAllocation> meshResidency_;
  detail::MeshResidencyBindings meshBindings_{};
  ComPtr<IDXGIAdapter3> memoryAdapter_;
  ComPtr<IDXGIFactory6> factory_;
  ComPtr<ID3D12Device> device_;
  ComPtr<ID3D12CommandQueue> queue_, copyQueue_, computeQueue_;
  ComPtr<ID3D12Fence> computeFence_;
  UINT64 computeValue_{}, computeFrequency_{};
  bool computing_{};
  std::array<bool, kMaximumFrames> computeTimed_{};
  std::array<ComPtr<ID3D12CommandAllocator>, kMaximumFrames> computeAllocators_;
  ComPtr<ID3D12GraphicsCommandList> computeCommands_;
  ComPtr<ID3D12QueryHeap> computeQueries_;
  ComPtr<ID3D12Resource> computeReadback_;
  detail::ComputeWindow computeWindow_;
  detail::CopyWindow copyWindow_;
  ComPtr<ID3D12Fence> copyFence_;
  UINT64 copyValue_{};
  bool copying_{};
  std::array<ComPtr<ID3D12CommandAllocator>, kMaximumFrames> copyAllocators_;
  ComPtr<ID3D12GraphicsCommandList> copyCommands_;
  ComPtr<ID3D12Fence> fence_;
  ComPtr<ID3D12QueryHeap> gpuQueries_;
  ComPtr<ID3D12Resource> gpuReadback_;
  UINT64 timestampFrequency_{}, copyFrequency_{};
  ComPtr<ID3D12QueryHeap> copyQueries_;
  ComPtr<ID3D12Resource> copyReadback_;
  std::array<bool, kMaximumFrames> copyTimed_{}, skinTimed_{};
  std::uint64_t timingSequence_{};
  std::array<std::uint64_t, kMaximumFrames> timingSequences_{};
  std::array<std::chrono::steady_clock::time_point, kMaximumFrames> timingSubmittedAt_{};
  ComPtr<ID3D12DescriptorHeap> heap_;
  ComPtr<ID3D12DescriptorHeap> sceneRtvHeap_;
  std::array<ComPtr<ID3D12Resource>, kMaximumFrames> sceneColors_, refractionColors_,
      reflectionColors_;
  std::array<ComPtr<ID3D12Resource>, kMaximumFrames> secondarySceneColors_;
  std::array<ComPtr<ID3D12Resource>, kMaximumFrames> shadowColors_, shadowDepths_;
  struct SceneTargetState {
    bool reusable{}, hdr{}, hasReflection{}, hasRefraction{};
    std::uint32_t width{}, height{}, shadowResolution{};
    D3D12_RESOURCE_STATES colorState = D3D12_RESOURCE_STATE_RENDER_TARGET;
    D3D12_RESOURCE_STATES reflectionState = D3D12_RESOURCE_STATE_RENDER_TARGET;
    D3D12_RESOURCE_STATES shadowState = D3D12_RESOURCE_STATE_RENDER_TARGET;
  };
  std::array<SceneTargetState, kMaximumFrames> sceneTargetStates_{}, secondarySceneTargetStates_{};
  ComPtr<ID3D12PipelineState> shadowPipeline_;
  ComPtr<ID3D12DescriptorHeap> uiDescriptors_;
  ComPtr<ID3D12RootSignature> uiRootSignature_;
  ComPtr<ID3D12RootSignature> uiNearestRootSignature_;
  ComPtr<ID3D12PipelineState> uiNearestPipeline_;
  ComPtr<ID3D12PipelineState> uiPipeline_;
  ComPtr<ID3D12PipelineState> spritePipeline_, spriteNearestPipeline_;
  ComPtr<ID3D12GraphicsCommandList> commands_;
  std::array<ComPtr<ID3D12CommandAllocator>, kMaximumFrames> allocators_;
  std::array<ComPtr<ID3D12Resource>, kMaximumFrames> buffers_;
  std::array<ComPtr<ID3D12Resource>, kMaximumFrames> uiUploads_;
  std::array<std::size_t, kMaximumFrames> uiUploadCapacity_{};
  std::array<std::vector<ComPtr<ID3D12Resource>>, kMaximumFrames> retired_;
  std::unordered_map<std::uint64_t, UiTexture> uiTextures_;
  std::unordered_map<std::uint64_t, UiTexture> sceneTextures_;
  std::unordered_map<std::uint64_t, UiTexture> linearSceneTextures_;
  ComPtr<IDXGISwapChain3> swapchain_;
  ComPtr<ID3D12DescriptorHeap> dsvHeap_;
  UINT dsvIncrement_{};
  std::array<ComPtr<ID3D12Resource>, kMaximumFrames> depthBuffers_;
  ComPtr<ID3D12RootSignature> sceneRootSignature_;
  ComPtr<ID3D12PipelineState> scenePipeline_;
  ComPtr<ID3D12PipelineState> scenePbrPipeline_;
  ComPtr<ID3D12PipelineState> sceneHdrPipeline_, sceneHdrBlendPipeline_, tonePipeline_;
  ComPtr<ID3D12RootSignature> toneRootSignature_;
  std::array<std::size_t, kMaximumFrames> toneOffsets_{};
  bool sceneHdr_{};
  float sceneExposure_ = 1.0F;
  SceneBloom sceneBloom_{0, 1, 12};
  SceneColorGrade sceneColorGrade_{};
  SceneDepthOfField sceneDepthOfField_{10, 0, 12};
  SceneScreenSpaceOcclusion sceneOcclusion_{0};
  bool sceneAntiAliasing_ = false;
  ComPtr<ID3D12RootSignature> scenePbrRootSignature_;
  bool skinAttempted_{};
  ComPtr<ID3D12RootSignature> skinRoot_;
  ComPtr<ID3D12PipelineState> skinPipeline_;
  struct SceneUploadSlot final {
    bool skinned{};
    ComPtr<ID3D12Resource> output;
    D3D12_RESOURCE_STATES outputState{};
    ComPtr<ID3D12Resource> allocation;
    detail::SceneGeometryUploadKey geometry;
    std::size_t capacity{};
  };
  std::array<std::array<SceneUploadSlot, detail::SceneViewAdmission::kMaximumViews>, kMaximumFrames>
      sceneUploads_;
  SceneUploadSlot &ActiveSceneUpload() noexcept { return sceneUploads_[frame_][sceneViewSlot_]; }
  detail::SceneViewAdmission sceneViews_;
  detail::SceneUiComposition sceneUi_;
  std::size_t sceneViewSlot_{};
};
} // namespace
std::unique_ptr<ISurface> CreateSurface(const SurfaceDescriptor &d, Window::IWindowSystem &w) {
#if defined(NEXORA_HAS_VULKAN_PRESENTATION)
  if (d.backend == SurfaceBackend::Vulkan)
    return CreateVulkanSurface(d, w);
#endif
  if (d.backend != SurfaceBackend::Automatic && d.backend != SurfaceBackend::Dx12)
    return {};
  return std::make_unique<Dx12Surface>(d, w);
}
} // namespace Nexora::Presentation
