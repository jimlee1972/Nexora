#if !defined(__APPLE__)
#error "MetalSurface.mm is only built on Apple platforms"
#endif
#include "AtlasUpload.h"
#include "GpuTiming.h"
#include "NativeSubmissionCounters.h"
#include "Nexora/Presentation/Surface.h"
#include "Nexora/Presentation/TwoDBloom.h"
#include "PbrMaterialUpload.h"
#include "SceneGeometryResidency.h"
#include "SceneGeometryUploadKey.h"
#include "SceneInstanceUpload.h"
#include "ScenePbrMetalShaders.h"
#include "SceneSkinMetal.h"
#include "SceneTextureMipmaps.h"
#include "SceneToneMetalShaders.h"
#include "SceneUiComposition.h"
#include "SceneViewAdmission.h"
#include "SparseAtlas.h"
#include "SpriteMaskNativeShaders.h"
#include "SurfaceMemory.h"
#include "TexturePages.h"
#include "ToneParametersUpload.h"
#include "ToneVertexUpload.h"
#include "TwoDEffectsProfiling.h"
#include "TwoDLinearMetalShaders.h"
#import <Cocoa/Cocoa.h>
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#import <objc/runtime.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// The native resource can survive a frame slot or the surface itself.
@interface NexoraSurfaceCharge : NSObject {
@public
  std::shared_ptr<void> lease;
}
@end
@implementation NexoraSurfaceCharge
@end

namespace Nexora::Presentation {
namespace {
struct MetalMeshAllocation final {
  id<MTLBuffer> buffer = nil;
  explicit operator bool() const noexcept { return buffer != nil; }
};
class MetalSurface final : public detail::BudgetedSurface {
  void RefreshBudget() {
    if (!gpuMemory_.Automatic())
      return;
    if (@available(macOS 10.13, *)) {
      const auto recommended = device_.recommendedMaxWorkingSetSize;
      if (recommended) {
        gpuMemory_.Refresh(recommended, device_.currentAllocatedSize, true);
        return;
      }
    }
    gpuMemory_.Refresh([NSProcessInfo processInfo].physicalMemory / 4, 0, false);
  }
  static const void *ChargeKey() {
    static char key;
    return &key;
  }
  template <class Resource> Resource Attach(Resource resource, std::shared_ptr<void> charge) {
    if (!resource || !charge)
      return resource;
    NexoraSurfaceCharge *owner = [[NexoraSurfaceCharge alloc] init];
    if (!owner)
      return nil;
    owner->lease = std::move(charge);
    objc_setAssociatedObject(resource, ChargeKey(), owner, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    return resource;
  }
  id<MTLBuffer> NewBuffer(NSUInteger bytes, MTLResourceOptions options,
                          std::source_location site = std::source_location::current()) {
    detail::SurfaceMemory::Lease charge;
    if (!gpuMemory_.Reserve(bytes, charge, true, site))
      return nil;
    return Attach([device_ newBufferWithLength:bytes options:options], std::move(charge));
  }
  id<MTLTexture> NewTexture(MTLTextureDescriptor *descriptor,
                            std::source_location site = std::source_location::current()) {
    detail::SurfaceMemory::Lease charge;
    if (gpuMemory_.Enabled() &&
        !gpuMemory_.Reserve([device_ heapTextureSizeAndAlignWithDescriptor:descriptor].size, charge,
                            true, site))
      return nil;
    return Attach([device_ newTextureWithDescriptor:descriptor], std::move(charge));
  }

#include "TwoDLinearMetal.inl"
public:
  bool PrepareSceneSkinning() override {
    if (thread_ != std::this_thread::get_id() || !device_ || !scenePipeline_ || srgbUiOutput_)
      return false;
    if (!skinAttempted_) {
      skinAttempted_ = true;
      @autoreleasepool {
        NSError *error = nil;
        id<MTLLibrary> library =
            [device_ newLibraryWithSource:[NSString stringWithUTF8String:detail::skinMetal]
                                  options:nil
                                    error:&error];
        id<MTLFunction> function = [library newFunctionWithName:@"skinVertices"];
        if (function)
          skinPipeline_ = [device_ newComputePipelineStateWithFunction:function error:&error];
        if (@available(macOS 10.14, iOS 12.0, *)) {
          if (skinPipeline_)
            computeQueue_ = [device_ newCommandQueue];
        }
      }
    }
    return skinPipeline_ != nil;
  }
  bool SupportsSceneGeometryResidency() const noexcept override { return !srgbUiOutput_; }
  bool SupportsBoundedSceneViews() const noexcept override { return !srgbUiOutput_; }
  MetalSurface(const SurfaceDescriptor &descriptor, Window::IWindowSystem &windows)
      : thread_(std::this_thread::get_id()), width_(descriptor.width), height_(descriptor.height),
        gpuTimingEnabled_(descriptor.enableGpuTiming), srgbUiOutput_(descriptor.srgbUiOutput) {
    @autoreleasepool {
      if (descriptor.framesInFlight < 2 || descriptor.framesInFlight > kFrames ||
          descriptor.colorSpace != ColorSpace::Srgb || !width_ || !height_)
        return;
      frames_ = descriptor.framesInFlight;
      auto *window = (__bridge NSWindow *)windows.NativeHandle(descriptor.window);
      device_ = MTLCreateSystemDefaultDevice();
      if (!window || !device_)
        return;
      if (!gpuMemory_.Configure(descriptor.gpuMemory))
        return;
      if (@available(macOS 11.0, iOS 13.0, tvOS 13.0, *)) {
        if (descriptor.gpuMemory.sparseAtlases && [device_ supportsFamily:MTLGPUFamilyApple6])
          sparseRead_ = [device_ newSharedEvent];
      }
      sparseAtlases_.Configure(descriptor.gpuMemory.sparseAtlases, sparseRead_ != nil);
      if (gpuMemory_.Automatic()) {
        nexora::rhi::GpuAdapterKey adapter{};
        if (@available(macOS 10.13, iOS 11.0, tvOS 11.0, *))
          adapter = nexora::rhi::GpuAdapterKey::Metal(device_.registryID);
        gpuMemory_.Join(nexora::rhi::SharedGpuBudget(adapter));
      }
      RefreshBudget();
      if (!gpuMemory_.Images(width_, height_, frames_))
        return;
      if (![device_.name getCString:diagnostics_.device.name.data()
                          maxLength:diagnostics_.device.name.size()
                           encoding:NSUTF8StringEncoding])
        diagnostics_.device.name.fill(0);
      layer_ = [CAMetalLayer layer];
      layer_.device = device_;
      layer_.pixelFormat = srgbUiOutput_ ? MTLPixelFormatBGRA8Unorm_sRGB : MTLPixelFormatBGRA8Unorm;
      diagnostics_.uiTargetEncodesSrgb = srgbUiOutput_;
      // CompositeScene blits into the drawable, so framebuffer-only storage is insufficient.
      layer_.framebufferOnly = NO;
      layer_.maximumDrawableCount = frames_;
      layer_.displaySyncEnabled = descriptor.presentMode == PresentMode::VSync;
      layer_.contentsScale = window.backingScaleFactor;
      layer_.drawableSize = CGSizeMake(width_, height_);
      [window contentView].wantsLayer = YES;
      [window contentView].layer = layer_;
      const auto beforeDevice = gpuMemory_.Usage();
      queue_ = [device_ newCommandQueue];
      if (@available(macOS 10.14, iOS 12.0, *))
        copyQueue_ = [device_ newCommandQueue];
      gpuMemory_.Calibrate(false, beforeDevice, [&] { RefreshBudget(); });
      const auto beforePipelines = gpuMemory_.Usage();
      valid_ = queue_ != nil && CreateUiResources() && CreateSceneResources();
      if (valid_)
        gpuMemory_.Calibrate(true, beforePipelines, [&] { RefreshBudget(); });
      if (valid_ && gpuTimingEnabled_)
        submissionCounters_.Open(SurfaceBackend::Metal, (__bridge void *)device_,
                                 (__bridge void *)queue_);
      diagnostics_.negotiatedPresentMode = descriptor.presentMode;
    }
  }
  ~MetalSurface() override { static_cast<void>(DrainAndDestroy()); }
  std::thread::id RenderThread() const noexcept override { return thread_; }
  SurfaceStatus NotifyWindowExtent(std::uint32_t width, std::uint32_t height) noexcept override {
    std::lock_guard lock(extentMutex_);
    pendingWidth_ = width;
    pendingHeight_ = height;
    dirty_ = true;
    return width && height ? SurfaceStatus::Ready : SurfaceStatus::ZeroExtent;
  }
  SurfaceStatus StartMetalTrace(std::string_view path) override {
    @autoreleasepool {
      if (thread_ != std::this_thread::get_id())
        return SurfaceStatus::WrongThread;
      if (!valid_ || destroyed_ || !device_)
        return SurfaceStatus::SurfaceLost;
      if (commands_ || tracing_ || !gpuTimingEnabled_ || !path.starts_with("/") ||
          !path.ends_with(".gputrace") || path.find('\0') != std::string_view::npos)
        return SurfaceStatus::InvalidDescriptor;
      if (@available(macOS 10.15, *)) {
        auto manager = [MTLCaptureManager sharedCaptureManager];
        if (manager.isCapturing ||
            ![manager supportsDestination:MTLCaptureDestinationGPUTraceDocument])
          return SurfaceStatus::Unsupported;
        NSString *file = [[NSString alloc] initWithBytes:path.data()
                                                  length:path.size()
                                                encoding:NSUTF8StringEncoding];
        if (!file || [[NSFileManager defaultManager] fileExistsAtPath:file])
          return SurfaceStatus::InvalidDescriptor;
        auto descriptor = [MTLCaptureDescriptor new];
        descriptor.captureObject = device_;
        descriptor.destination = MTLCaptureDestinationGPUTraceDocument;
        descriptor.outputURL = [NSURL fileURLWithPath:file];
        NSError *error = nil;
        if (![manager startCaptureWithDescriptor:descriptor error:&error])
          return SurfaceStatus::Unsupported;
        tracing_ = true;
        return SurfaceStatus::Ready;
      }
      return SurfaceStatus::Unsupported;
    }
  }
  SurfaceStatus Acquire() override {
    @autoreleasepool {
      if (thread_ != std::this_thread::get_id())
        return SurfaceStatus::WrongThread;
      if (destroyed_)
        return SurfaceStatus::SurfaceLost;
      if (!valid_)
        return gpuMemory_.Usage().refusals ? SurfaceStatus::BudgetExceeded
                                           : SurfaceStatus::Unsupported;
      if (queueFailed_->load())
        return SurfaceStatus::DeviceLost;
      if (drawable_ || commands_)
        return SurfaceStatus::InvalidDescriptor;
      RefreshBudget();
      if (const auto recovery = gpuMemory_.Recover([&] {
            for (std::size_t i = 0; i < kFrames; ++i) {
              if (!inflight_[i])
                continue;
              const auto status = inflight_[i].status;
              if (status == MTLCommandBufferStatusError) {
                diagnostics_.lastPlatformResult =
                    static_cast<std::int64_t>(inflight_[i].error.code);
                return SurfaceStatus::DeviceLost;
              }
              if (status != MTLCommandBufferStatusCompleted)
                return SurfaceStatus::BudgetExceeded;
            }
            for (std::size_t i = 0; i < kFrames; ++i) {
              if (inflight_[i])
                CollectGpuTiming(i);
              inflight_[i] = nil;
            }
            ResetTwoDLinearFrames();
            meshResidency_.Clear(diagnostics_.sceneGeometryResidency);
            for (std::size_t i = 0; i < kFrames; ++i) {
              uiUploads_[i] = nil;
              uiCapacity_[i] = 0;
              retiredTextures_[i].clear();
              for (auto &upload : sceneUploads_[i]) {
                upload.allocation = nil;
                upload.geometry.Clear(diagnostics_.sceneGeometryUploadCache);
                upload.capacity = 0;
              }
              sceneDepths_[i] = nil;
              shadowColors_[i] = shadowDepths_[i] = nil;
              sceneColors_[i] = secondarySceneColors_[i] = nil;
              refractionColors_[i] = reflectionColors_[i] = nil;
            }
            return SurfaceStatus::Ready;
          });
          recovery != SurfaceStatus::Ready)
        return recovery;
      {
        std::lock_guard lock(extentMutex_);
        if (dirty_) {
          if (pendingWidth_ && pendingHeight_ &&
              !gpuMemory_.Images(pendingWidth_, pendingHeight_, frames_))
            return SurfaceStatus::BudgetExceeded;
          width_ = pendingWidth_;
          height_ = pendingHeight_;
          dirty_ = false;
          if (!DrainFrames())
            return SurfaceStatus::DeviceLost;
          ResetTwoDLinearFrames();
          for (auto &frame : sceneUploads_)
            for (auto &upload : frame)
              upload.geometry.Clear(diagnostics_.sceneGeometryUploadCache);
          if (width_ && height_) {
            layer_.drawableSize = CGSizeMake(width_, height_);
            ++diagnostics_.resizeGenerations;
          }
        }
      }
      // Minimization persists until another nonzero extent is published.
      if (!width_ || !height_)
        return SurfaceStatus::ZeroExtent;
      if (!gpuMemory_.AdmitFrame())
        return SurfaceStatus::BudgetExceeded;
      frame_ = (frame_ + 1) % frames_;
      if (inflight_[frame_] != nil) {
        [inflight_[frame_] waitUntilCompleted];
        ++diagnostics_.fenceWaits;
        CollectGpuTiming(frame_);
        CollectTwoDEffects(twoDLinearFrames_[frame_]);
        if (inflight_[frame_].status == MTLCommandBufferStatusError)
          return SurfaceStatus::DeviceLost;
        inflight_[frame_] = nil;
        retiredTextures_[frame_].clear();
      }
      twoDLinearRecorded_ = false;
      copyTimes_[frame_] = {};
      computeTimes_[frame_] = nil;
      skinTimed_[frame_] = false;
      const auto meshTime = meshResidency_.BeginFrame(
          gpuMemory_.Enabled(),
          [&]() {
            for (auto batch : inflight_)
              if (batch && batch.status != MTLCommandBufferStatusCompleted)
                return false;
            return true;
          },
          WriteMesh);
      drawable_ = [layer_ nextDrawable];
      if (!drawable_)
        return SurfaceStatus::OutOfDate;
      renderCounters_[frame_].recorded = false;
      feedback_[frame_].tag = {};
      commands_ = [queue_ commandBuffer];
      if (!commands_)
        return SurfaceStatus::DeviceLost;
      if (gpuTimingEnabled_ && timingSequence_ != UINT64_MAX) {
        if (!captureId_)
          captureId_ = detail::CaptureId();
        const auto label =
            detail::CaptureLabel(SurfaceBackend::Metal, captureId_, timingSequence_ + 1);
        commands_.label = [NSString stringWithUTF8String:label.data()];
        if (!tracing_)
          submissionCounters_.Begin(frame_, timingSequence_ + 1, (__bridge void *)commands_);
      }
      CompactTextures(meshTime);
      uiRendered_ = sceneDrawn_ = sceneOffscreen_ = sceneComposited_ = false;
      sceneViews_.Reset();
      sceneViewSlot_ = 0;
      ++diagnostics_.acquiredFrames;
      sceneUi_.Begin(diagnostics_.acquiredFrames);
      return SurfaceStatus::Ready;
    }
  }
  std::vector<std::byte> PresentRgba8() override {
    @autoreleasepool {
      if (thread_ != std::this_thread::get_id() || !drawable_ || !commands_ ||
          (sceneOffscreen_ && !sceneComposited_))
        return {};
      const auto pitch = (std::size_t(width_) * 4 + 255) & ~std::size_t{255};
      auto buffer = NewBuffer(pitch * height_, MTLResourceStorageModeShared);
      if (!buffer)
        return {};
      if (Submit(buffer, pitch) != SurfaceStatus::Ready)
        return {};
      [inflight_[frame_] waitUntilCompleted];
      ++diagnostics_.fenceWaits;
      CollectGpuTiming(frame_);
      if (inflight_[frame_].status != MTLCommandBufferStatusCompleted || !buffer.contents)
        return {};
      std::vector<std::byte> pixels(std::size_t(width_) * height_ * 4);
      for (std::size_t y = 0; y < height_; ++y)
        std::memcpy(pixels.data() + y * width_ * 4,
                    static_cast<const std::byte *>(buffer.contents) + y * pitch, width_ * 4);
      for (std::size_t i = 0; i < pixels.size(); i += 4)
        std::swap(pixels[i], pixels[i + 2]);
      return pixels;
    }
  }
  SurfaceStatus Present() override { return Submit(nil, 0); }
  SurfaceStatus Submit(id<MTLBuffer> buffer, std::size_t pitch) {
    @autoreleasepool {
      if (thread_ != std::this_thread::get_id())
        return SurfaceStatus::WrongThread;
      if (!drawable_)
        return SurfaceStatus::OutOfDate;
      if (sceneOffscreen_ && !sceneComposited_)
        return SurfaceStatus::InvalidDescriptor;
      if (!uiRendered_ && !sceneDrawn_) {
        MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.colorAttachments[0].texture = drawable_.texture;
        pass.colorAttachments[0].loadAction = MTLLoadActionClear;
        pass.colorAttachments[0].storeAction = MTLStoreActionStore;
        pass.colorAttachments[0].clearColor = MTLClearColorMake(0.04, 0.08, 0.16, 1.0);
        id<MTLRenderCommandEncoder> encoder = [commands_ renderCommandEncoderWithDescriptor:pass];
        if (!encoder)
          return SurfaceStatus::DeviceLost;
        [encoder endEncoding];
      }
#if defined(NEXORA_METAL_SCENE_TESTING)
      if (!sceneOffscreen_ || sceneUi_.Sampled())
        compositedTesting_ = drawable_.texture;
#endif
      if (buffer) {
        // Copy the composed drawable before scheduling presentation on this same command buffer.
        auto encoder = [commands_ blitCommandEncoder];
        if (!encoder)
          return SurfaceStatus::DeviceLost;
        [encoder copyFromTexture:drawable_.texture
                         sourceSlice:0
                         sourceLevel:0
                        sourceOrigin:MTLOriginMake(0, 0, 0)
                          sourceSize:MTLSizeMake(width_, height_, 1)
                            toBuffer:buffer
                   destinationOffset:0
              destinationBytesPerRow:pitch
            destinationBytesPerImage:pitch * height_];
        [encoder endEncoding];
      }
      if (@available(macOS 10.14, iOS 12.0, *)) {
        if (computeCommands_) {
          SignalAuxiliary(computeCommands_, computeReady_);
          if (gpuTimingEnabled_)
            computeTimes_[frame_] = computeCommands_;
          lastCompute_ = computeCommands_;
          [computeCommands_ commit];
          computeCommands_ = nil;
          computeReady_ = nil;
        }
      }
      if (@available(macOS 11.0, iOS 13.0, tvOS 13.0, *)) {
        if (sparseRead_ && sparseAtlases_.Active()) {
          RecordSparseFeedback();
          SignalAuxiliary(commands_, sparseRead_, ++lastSparseRead_);
        }
      }
      submissionCounters_.End(frame_, (__bridge void *)commands_);
      [commands_ presentDrawable:drawable_];
      [commands_ commit];
      timingSequences_[frame_] =
          !gpuTimingEnabled_ || timingSequence_ == UINT64_MAX ? 0 : ++timingSequence_;
      diagnostics_.lastSubmission = gpuTimingEnabled_ ? timingSequence_ : 0;
      lastSubmittedSlot_ = frame_;
      inflight_[frame_] = commands_;
      commands_ = nil;
      drawable_ = nil;
      uiRendered_ = false;
      ++diagnostics_.presentedFrames;
      return SurfaceStatus::Ready;
    }
  }
  std::optional<SceneTextureReference> SceneTexture() const noexcept override {
    if (thread_ != std::this_thread::get_id() || !drawable_ || !commands_ || !sceneOffscreen_ ||
        sceneHdr_ || sceneComposited_ || uiRendered_)
      return {};
    return sceneUi_.Reference();
  }
  SurfaceStatus RecordUi(const UiDrawData &drawData) override {
    @autoreleasepool {
      if (thread_ != std::this_thread::get_id())
        return SurfaceStatus::WrongThread;
      if (!drawable_ || !commands_ || uiRendered_ || drawData.vertices.empty() ||
          drawData.indices.empty())
        return SurfaceStatus::InvalidDescriptor;
      if (!ValidateUi(drawData) || !ValidateSpriteInstances(drawData))
        return SurfaceStatus::InvalidDescriptor;
      const auto scenePlan = sceneUi_.Validate(drawData, width_, height_);
      if (!scenePlan.valid || ((sceneOffscreen_ && !sceneComposited_) && !scenePlan.sampled) ||
          (scenePlan.sampled && (!sceneOffscreen_ || sceneHdr_ || sceneComposited_)))
        return SurfaceStatus::InvalidDescriptor;
      if (!twoDLinearRecorded_)
        ResetTwoDLinearFrame(twoDLinearFrames_[frame_]);
      for (const auto &upload : drawData.textureUploads) {
        const auto previous = uiTextureMetadata_.find(upload.textureId);
        if (previous != uiTextureMetadata_.end() && previous->second.immutable &&
            (!upload.immutable || previous->second.width != upload.width ||
             previous->second.height != upload.height ||
             previous->second.nearest != upload.nearest))
          return SurfaceStatus::InvalidDescriptor;
      }
      if (!PrepareSparseAtlases({drawData, {}}))
        return SurfaceStatus::DeviceLost;
      for (const auto &upload : drawData.textureUploads)
        if (!UploadUiTexture(upload))
          return SurfaceStatus::DeviceLost;
      if (!SpriteMaskTexturesAvailable(drawData.commands))
        return SurfaceStatus::InvalidDescriptor;
      if (!EnsureSpriteMaskFallback())
        return SurfaceStatus::DeviceLost;
      const auto vertices = std::as_bytes(drawData.vertices);
      const auto instances = std::as_bytes(drawData.spriteInstances);
      const auto instanceOffset =
          (vertices.size() + drawData.indices.size() + 3U) & ~std::size_t(3);
      const auto required = instanceOffset + instances.size();
      if (uiCapacity_[frame_] < required) {
        std::size_t capacity = 4096;
        while (capacity < required)
          capacity *= 2;
        auto replacement = NewBuffer(capacity, MTLResourceStorageModeShared);
        if (!replacement)
          return SurfaceStatus::DeviceLost;
        uiUploads_[frame_] = replacement;
        uiCapacity_[frame_] = capacity;
        ++diagnostics_.nativeUiBufferReallocations;
      }
      std::memcpy(uiUploads_[frame_].contents, vertices.data(), vertices.size());
      std::memcpy(static_cast<std::byte *>(uiUploads_[frame_].contents) + vertices.size(),
                  drawData.indices.data(), drawData.indices.size());
      if (!instances.empty())
        std::memcpy(static_cast<std::byte *>(uiUploads_[frame_].contents) + instanceOffset,
                    instances.data(), instances.size());
      diagnostics_.spriteInstanceUploadBytes += instances.size();
      MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
      pass.colorAttachments[0].texture = drawable_.texture;
      pass.colorAttachments[0].loadAction =
          sceneDrawn_ && !scenePlan.sampled ? MTLLoadActionLoad : MTLLoadActionClear;
      pass.colorAttachments[0].storeAction = MTLStoreActionStore;
      pass.colorAttachments[0].clearColor = MTLClearColorMake(0.04, 0.08, 0.16, 1.0);
      id<MTLRenderCommandEncoder> encoder = ProfiledRenderPass(pass);
      if (!encoder)
        return SurfaceStatus::DeviceLost;
      [encoder setRenderPipelineState:uiPipeline_];
      [encoder setCullMode:MTLCullModeNone];
      [encoder setVertexBuffer:uiUploads_[frame_] offset:0 atIndex:0];
      const float transform[4] = {2.0F / static_cast<float>(width_),
                                  -2.0F / static_cast<float>(height_), -1.0F, 1.0F};
      [encoder setVertexBytes:transform length:sizeof(transform) atIndex:1];
      [encoder setFragmentSamplerState:uiSampler_ atIndex:0];
      for (const auto &command : drawData.commands) {
        BindSpriteMask(encoder, command.spriteMask.get());
        [encoder setFragmentBytes:command.sampleBounds.data()
                           length:sizeof(command.sampleBounds)
                          atIndex:3];
        const auto texture = uiTextures_.find(command.textureId);
        const bool sceneTexture = command.sceneTexture != SceneTextureReference{};
        if (!sceneTexture && texture == uiTextures_.end()) {
          ++diagnostics_.nativeUiRejectedTextures;
          continue;
        }
        [encoder setFragmentSamplerState:!sceneTexture &&
                                                 uiTextureMetadata_.at(command.textureId).nearest
                                             ? uiNearestSampler_
                                             : uiSampler_
                                 atIndex:0];
        [encoder setFragmentTexture:sceneTexture
                                        ? (command.sceneTexture.view ? secondarySceneColors_[frame_]
                                                                     : sceneColors_[frame_])
                                        : texture->second
                            atIndex:0];
        const MTLScissorRect scissor{static_cast<NSUInteger>(command.clipX),
                                     static_cast<NSUInteger>(command.clipY), command.clipWidth,
                                     command.clipHeight};
        [encoder setScissorRect:scissor];
        if (command.instanceCount) {
          [encoder setRenderPipelineState:spritePipeline_];
          [encoder setVertexBuffer:uiUploads_[frame_] offset:instanceOffset atIndex:0];
          [encoder drawPrimitives:MTLPrimitiveTypeTriangle
                      vertexStart:0
                      vertexCount:6
                    instanceCount:command.instanceCount
                     baseInstance:command.firstInstance];
          ++diagnostics_.spriteInstancedDrawCalls;
          diagnostics_.spriteGpuInstances += command.instanceCount;
        } else {
          [encoder setRenderPipelineState:uiPipeline_];
          [encoder setVertexBuffer:uiUploads_[frame_] offset:0 atIndex:0];
          [encoder
              drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                         indexCount:command.elementCount
                          indexType:drawData.indices32Bit ? MTLIndexTypeUInt32 : MTLIndexTypeUInt16
                        indexBuffer:uiUploads_[frame_]
                  indexBufferOffset:vertices.size() +
                                    command.indexOffset *
                                        (drawData.indices32Bit ? 4U : 2U)instanceCount:1
                         baseVertex:command.vertexOffset
                       baseInstance:0];
        }
        ++diagnostics_.nativeUiDrawCalls;
      }
      [encoder endEncoding];
      uiRendered_ = true;
      if (scenePlan.sampled) {
        sceneUi_.Complete();
        sceneComposited_ = true;
        sceneViews_.SampledOffscreen(scenePlan.bounds);
        ++diagnostics_.sceneComposites;
      }
      return SurfaceStatus::Ready;
    }
  }
  SurfaceStatus RecordScene(const SceneDrawData &drawData) override {
    @autoreleasepool {
      if (thread_ != std::this_thread::get_id())
        return SurfaceStatus::WrongThread;
      if (srgbUiOutput_)
        return SurfaceStatus::Unsupported;
      if (!drawable_ || !commands_ || !scenePipeline_)
        return SurfaceStatus::InvalidDescriptor;
      if (drawData.sampledByUi && (!drawData.offscreen || drawData.hdr))
        return SurfaceStatus::InvalidDescriptor;
      const auto viewport = ResolveSceneViewport(drawData.viewport, width_, height_);
      const bool defaultViewport = drawData.viewport.x == 0 && drawData.viewport.y == 0 &&
                                   drawData.viewport.width == 0 && drawData.viewport.height == 0;
      if (!viewport || !sceneViews_.CanSubmit(drawData, width_, height_, uiRendered_) ||
          (uiRendered_ && (drawData.offscreen || defaultViewport)) ||
          (drawData.offscreen && !defaultViewport) || !ValidateScene(drawData))
        return SurfaceStatus::InvalidDescriptor;
      sceneViewSlot_ = sceneViews_.Count();
      const auto textureId = drawData.textureId ? drawData.textureId : UINT64_MAX;
      const bool needsWhite =
          drawData.pbr || textureId == UINT64_MAX ||
          std::any_of(drawData.materials.begin(), drawData.materials.end(),
                      [](const auto &material) { return material.textureId == 0; });
      std::size_t additional = needsWhite && !sceneTextures_.contains(UINT64_MAX) ? 1 : 0;
      if (drawData.pbr && !sceneTextures_.contains(UINT64_MAX - 1))
        ++additional;
      for (const auto &upload : drawData.textureUploads)
        additional += sceneTextures_.contains(upload.textureId) ? 0 : 1;
      if (sceneTextures_.size() + additional > 64)
        return SurfaceStatus::Unsupported;
      std::size_t additionalLinear =
          drawData.pbr && !sceneLinearTextures_.contains(UINT64_MAX) ? 1 : 0;
      for (const auto &upload : drawData.linearTextureUploads)
        additionalLinear += sceneLinearTextures_.contains(upload.textureId) ? 0 : 1;
      if (sceneLinearTextures_.size() + additionalLinear > 16)
        return SurfaceStatus::Unsupported;
      for (const auto &upload : drawData.linearTextureUploads)
        if (!sceneLinearTextures_.contains(upload.textureId)) {
          const auto texture = CreateLinearTexture(upload);
          if (!texture)
            return SurfaceStatus::DeviceLost;
          sceneLinearTextures_[upload.textureId] = texture;
          ++diagnostics_.sceneTextureUploads;
        }
      const std::array<std::byte, 8> blackEnvironment{};
      if (drawData.pbr && !sceneLinearTextures_.contains(UINT64_MAX)) {
        const auto texture = CreateLinearTexture({UINT64_MAX, 1, 1, 1, blackEnvironment});
        if (!texture)
          return SurfaceStatus::DeviceLost;
        sceneLinearTextures_[UINT64_MAX] = texture;
        ++diagnostics_.sceneTextureUploads;
      }
      for (const auto &upload : drawData.textureUploads)
        if (!sceneTextures_.contains(upload.textureId)) {
          const auto mips =
              BuildSceneTextureMipmaps(upload, ResolveSceneMipSemantic(drawData, upload.textureId));
          const auto texture = CreateTexture(mips.Upload(upload), true, mips.levels);
          if (!texture)
            return SurfaceStatus::DeviceLost;
          const auto srgb = [texture newTextureViewWithPixelFormat:MTLPixelFormatRGBA8Unorm_sRGB];
          if (!srgb)
            return SurfaceStatus::DeviceLost;
          sceneSrgbTextures_[upload.textureId] = srgb;
          sceneTextures_[upload.textureId] = texture;
          ++diagnostics_.sceneTextureUploads;
        }
      const std::array<std::byte, 4> white{std::byte{255}, std::byte{255}, std::byte{255},
                                           std::byte{255}};
      if (needsWhite && !sceneTextures_.contains(UINT64_MAX)) {
        const auto texture = CreateTexture({UINT64_MAX, 1, 1, 4, white}, true);
        if (!texture)
          return SurfaceStatus::DeviceLost;
        const auto srgb = [texture newTextureViewWithPixelFormat:MTLPixelFormatRGBA8Unorm_sRGB];
        if (!srgb)
          return SurfaceStatus::DeviceLost;
        sceneSrgbTextures_[UINT64_MAX] = srgb;
        sceneTextures_[UINT64_MAX] = texture;
        ++diagnostics_.sceneTextureUploads;
      }
      const std::array<std::byte, 4> flatNormal{std::byte{128}, std::byte{128}, std::byte{255},
                                                std::byte{255}};
      if (drawData.pbr && !sceneTextures_.contains(UINT64_MAX - 1)) {
        const auto texture = CreateTexture({UINT64_MAX - 1, 1, 1, 4, flatNormal}, true);
        if (!texture)
          return SurfaceStatus::DeviceLost;
        const auto srgb = [texture newTextureViewWithPixelFormat:MTLPixelFormatRGBA8Unorm_sRGB];
        if (!srgb)
          return SurfaceStatus::DeviceLost;
        sceneSrgbTextures_[UINT64_MAX - 1] = srgb;
        sceneTextures_[UINT64_MAX - 1] = texture;
        ++diagnostics_.sceneTextureUploads;
      }
      const SceneInstance identity{};
      const auto instances = drawData.instances.empty()
                                 ? std::span<const SceneInstance>(&identity, 1)
                                 : drawData.instances;
      const auto vertices = std::as_bytes(drawData.vertices);
      const auto indices = std::as_bytes(drawData.indices);
      const auto packedInstances = PackSceneInstances(instances);
      if (!packedInstances)
        return SurfaceStatus::InvalidDescriptor;
      const auto instanceBytes =
          std::as_bytes(std::span<const SceneInstanceUpload>(*packedInstances));
      const bool residentGeometry = detail::PrepareMeshResidencyBindings(
          drawData, meshBindings_, diagnostics_.sceneGeometryResidency,
          [this](const auto &view) { return RetainMesh(view); });
      const auto instanceOffset =
          residentGeometry ? 0 : (vertices.size() + indices.size() + 3) & ~std::size_t{3};
      static_assert(sizeof(SceneVertex) == 48 && offsetof(SceneVertex, tangent) == 32);
      static_assert(sizeof(SceneSkinWeights) == 32 && sizeof(SceneSkinJoint) == 128);
      const bool skin = !drawData.skinPalette.empty();
      const auto baseBytes = instanceOffset + instanceBytes.size();
      const auto weightOffset = (baseBytes + 255) & ~std::size_t{255};
      const auto paletteOffset =
          (weightOffset + drawData.skinWeights.size_bytes() + 255) & ~std::size_t{255};
      const auto required = skin ? paletteOffset + drawData.skinPalette.size_bytes() : baseBytes;
      const bool reuseGeometry = !skin && !residentGeometry && ActiveSceneUpload().allocation &&
                                 ActiveSceneUpload().capacity >= required &&
                                 ActiveSceneUpload().geometry.Matches(vertices, indices);
      detail::SceneGeometryUploadKey::Candidate geometryCandidate;
      if (!skin && !residentGeometry && !reuseGeometry) {
        geometryCandidate = detail::SceneGeometryUploadKey::Capture(vertices, indices);
        if (!geometryCandidate)
          return SurfaceStatus::DeviceLost;
      }
      if (!ActiveSceneUpload().allocation || ActiveSceneUpload().capacity < required) {
        auto capacity = std::size_t{4096};
        while (capacity < required)
          capacity *= 2;
        auto buffer = NewBuffer(capacity, MTLResourceStorageModeShared);
        if (!buffer)
          return SurfaceStatus::DeviceLost;
        ActiveSceneUpload().geometry.Clear(diagnostics_.sceneGeometryUploadCache);
        ActiveSceneUpload().allocation = buffer;
        ActiveSceneUpload().capacity = capacity;
      }
      auto *storage = static_cast<std::byte *>(ActiveSceneUpload().allocation.contents);
      if (skin) {
        std::memcpy(storage, vertices.data(), vertices.size());
        std::memcpy(storage + vertices.size(), indices.data(), indices.size());
        std::memcpy(storage + weightOffset, drawData.skinWeights.data(),
                    drawData.skinWeights.size_bytes());
        std::memcpy(storage + paletteOffset, drawData.skinPalette.data(),
                    drawData.skinPalette.size_bytes());
      } else if (!residentGeometry && !reuseGeometry)
        std::memcpy(storage, geometryCandidate.payload.get(), geometryCandidate.bytes);
      std::memcpy(storage + instanceOffset, instanceBytes.data(), instanceBytes.size());
      if (residentGeometry || skin)
        ActiveSceneUpload().geometry.Clear(diagnostics_.sceneGeometryUploadCache);
      else if (reuseGeometry)
        detail::SceneGeometryUploadKey::RecordHit(diagnostics_.sceneGeometryUploadCache);
      else
        ActiveSceneUpload().geometry.Commit(std::move(geometryCandidate),
                                            diagnostics_.sceneGeometryUploadCache);
      if (skin) {
        // Every view owns distinct frame-slot storage. A single event separates
        // the entire skin batch from all vertex consumers in the graphics buffer.
        if (@available(macOS 10.14, iOS 12.0, *)) {
          if (computeQueue_ && !skinTimed_[frame_] && !computeCommands_) {
            auto ready = [device_ newSharedEvent];
            id<MTLCommandBuffer> batch = nil;
            if (ready)
              batch = [computeQueue_ commandBuffer];
            if (batch) {
              [commands_ encodeWaitForEvent:ready value:1];
              computeReady_ = ready;
              computeCommands_ = batch;
            }
          }
        }
        id<MTLCommandBuffer> recording = computeCommands_ ? computeCommands_ : commands_;
        auto buffer = ActiveSceneUpload().allocation;
        auto &clock = skinQueries_[frame_];
        const bool sample = gpuTimingEnabled_ && !skinTimed_[frame_];
        if (sample && !clock.profilingStatus)
          InitializeTwoDEffectsTiming(clock);
        id<MTLComputeCommandEncoder> encoder = nil;
        if (@available(macOS 11.0, *)) {
          if (sample && clock.effectsQueries && clock.counterMode == 1) {
            auto pass = [MTLComputePassDescriptor computePassDescriptor];
            pass.sampleBufferAttachments[0].sampleBuffer = clock.effectsQueries;
            pass.sampleBufferAttachments[0].startOfEncoderSampleIndex = 0;
            pass.sampleBufferAttachments[0].endOfEncoderSampleIndex = 1;
            encoder = [recording computeCommandEncoderWithDescriptor:pass];
          } else
            encoder = [recording computeCommandEncoder];
        } else
          encoder = [recording computeCommandEncoder];
        if (!encoder)
          return SurfaceStatus::DeviceLost;
        const auto count = static_cast<std::uint32_t>(drawData.vertices.size());
        const auto width = std::min<NSUInteger>(64, skinPipeline_.maxTotalThreadsPerThreadgroup);
        [encoder setComputePipelineState:skinPipeline_];
        [encoder setBuffer:buffer offset:0 atIndex:0];
        [encoder setBuffer:buffer offset:weightOffset atIndex:1];
        [encoder setBuffer:buffer offset:paletteOffset atIndex:2];
        [encoder setBytes:&count length:sizeof(count) atIndex:3];
        if (sample) {
          clock.effectsSubmittedAt = std::chrono::steady_clock::now();
          SampleTwoDComputeTiming(encoder, clock, 0);
        }
        [encoder dispatchThreadgroups:MTLSizeMake((count + width - 1) / width, 1, 1)
                threadsPerThreadgroup:MTLSizeMake(width, 1, 1)];
        if (sample)
          SampleTwoDComputeTiming(encoder, clock, 1);
        [encoder endEncoding];
        skinTimed_[frame_] = true;
      }
      if (drawData.shadow && !RecordShadow(drawData, instanceOffset))
        return SurfaceStatus::DeviceLost;
      const bool reflection = drawData.planarReflection.has_value();
      const bool secondarySample = drawData.sampledByUi && sceneViewSlot_ == 1;
      if (!EnsureSceneTargets(drawData.offscreen, drawData.hdr, HasSceneRefraction(drawData),
                              reflection, secondarySample))
        return SurfaceStatus::DeviceLost;
      struct SceneConstants final {
        float mvp[16];
        float direction[4];
        float light[4];
        float color[4];
      } constants{};
      std::memcpy(constants.mvp, drawData.model_view_projection, sizeof(constants.mvp));
      std::memcpy(constants.direction, drawData.light_direction, sizeof(drawData.light_direction));
      std::memcpy(constants.light, drawData.light_color, sizeof(drawData.light_color));
      std::memcpy(constants.color, drawData.base_color, sizeof(constants.color));
      const bool refraction = HasSceneRefraction(drawData);
      const auto sceneColor =
          secondarySample ? secondarySceneColors_[frame_] : sceneColors_[frame_];
      MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
      pass.colorAttachments[0].texture =
          reflection ? reflectionColors_[frame_]
                     : (drawData.offscreen ? sceneColor : drawable_.texture);
      pass.colorAttachments[0].loadAction =
          reflection || !uiRendered_ ? MTLLoadActionClear : MTLLoadActionLoad;
      pass.colorAttachments[0].storeAction = MTLStoreActionStore;
      pass.colorAttachments[0].clearColor =
          MTLClearColorMake(0.025, 0.045, 0.09, drawData.hdr ? 65504.0 : 1.0);
      pass.depthAttachment.texture = sceneDepths_[frame_];
      pass.depthAttachment.loadAction = MTLLoadActionClear;
      pass.depthAttachment.storeAction = refraction ? MTLStoreActionStore : MTLStoreActionDontCare;
      pass.depthAttachment.clearDepth = 1;
      id<MTLRenderCommandEncoder> encoder = ProfiledRenderPass(pass);
      if (!encoder)
        return SurfaceStatus::DeviceLost;
      const auto configureEncoder = [&] {
        [encoder setRenderPipelineState:drawData.hdr
                                            ? sceneHdrPipeline_
                                            : (drawData.pbr ? scenePbrPipeline_ : scenePipeline_)];
        [encoder setDepthStencilState:depthState_];
        [encoder setCullMode:MTLCullModeNone];
        [encoder setViewport:MTLViewport{static_cast<double>(viewport->x),
                                         static_cast<double>(viewport->y),
                                         static_cast<double>(viewport->width),
                                         static_cast<double>(viewport->height), 0, 1}];
        [encoder setScissorRect:MTLScissorRect{viewport->x, viewport->y, viewport->width,
                                               viewport->height}];
        [encoder setVertexBuffer:ActiveSceneUpload().allocation
                          offset:instanceOffset
                         atIndex:drawData.pbr ? 3 : 1];

        [encoder setFragmentSamplerState:uiSampler_ atIndex:0];
      };
      configureEncoder();
      const SceneMeshBatch whole{0, static_cast<std::uint32_t>(drawData.indices.size()), 0,
                                 static_cast<std::uint32_t>(instances.size())};
      const auto batches =
          drawData.batches.empty() ? std::span<const SceneMeshBatch>(&whole, 1) : drawData.batches;
      for (unsigned scenePass = 0; scenePass < (reflection ? 2U : 1U); ++scenePass) {
        const bool mirrorPass = reflection && scenePass == 0;
        if (scenePass == 1) {
          pass.colorAttachments[0].texture = sceneColors_[frame_];
          pass.colorAttachments[0].loadAction = MTLLoadActionClear;
          pass.depthAttachment.loadAction = MTLLoadActionClear;
          encoder = [commands_ renderCommandEncoderWithDescriptor:pass];
          if (!encoder)
            return SurfaceStatus::DeviceLost;
          configureEncoder();
        }
        for (unsigned phase = 0; phase < 2; ++phase) {
          if (phase == 1 && refraction) {
            [encoder endEncoding];
            id<MTLBlitCommandEncoder> blit = [commands_ blitCommandEncoder];
            if (!blit)
              return SurfaceStatus::DeviceLost;
            [blit copyFromTexture:mirrorPass ? reflectionColors_[frame_] : sceneColors_[frame_]
                      sourceSlice:0
                      sourceLevel:0
                     sourceOrigin:MTLOriginMake(0, 0, 0)
                       sourceSize:MTLSizeMake(width_, height_, 1)
                        toTexture:refractionColors_[frame_]
                 destinationSlice:0
                 destinationLevel:0
                destinationOrigin:MTLOriginMake(0, 0, 0)];
            [blit endEncoding];
            pass.colorAttachments[0].loadAction = MTLLoadActionLoad;
            pass.depthAttachment.loadAction = MTLLoadActionLoad;
            encoder = [commands_ renderCommandEncoderWithDescriptor:pass];
            if (!encoder)
              return SurfaceStatus::DeviceLost;
            configureEncoder();
          }
          for (const auto &batch : batches) {
            const auto material = ResolveSceneMaterial(drawData, batch.materialIndex);
            const bool transparent = material.opacity < 1;
            if (material.opacity == 0 || transparent != (phase == 1) ||
                (material.reflectionRole == SceneReflectionRole::ReflectedGeometry) != mirrorPass)
              continue;
            [encoder setRenderPipelineState:transparent
                                                ? sceneHdrBlendPipeline_
                                                : (drawData.hdr ? sceneHdrPipeline_
                                                                : (drawData.pbr ? scenePbrPipeline_
                                                                                : scenePipeline_))];
            [encoder setDepthStencilState:transparent ? blendDepthState_ : depthState_];
            const bool refractive =
                material.refractionIndex > 1 && material.refractionThickness > 0;
            const float backgroundCoverage = refractive ? 0 : 1 - material.opacity;
            [encoder setBlendColorRed:backgroundCoverage * material.transparencyTint[0]
                                green:backgroundCoverage * material.transparencyTint[1]
                                 blue:backgroundCoverage * material.transparencyTint[2]
                                alpha:1];

            std::copy(material.baseColor.begin(), material.baseColor.end(), constants.color);
            if (drawData.pbr) {
              [encoder setFragmentTexture:drawData.shadow ? shadowColors_[frame_]
                                                          : sceneLinearTextures_.at(UINT64_MAX)
                                  atIndex:7];
              [encoder setFragmentSamplerState:shadowSampler_ atIndex:7];
              [encoder setFragmentTexture:reflection && material.reflectionRole ==
                                                            SceneReflectionRole::Receiver
                                              ? reflectionColors_[frame_]
                                              : (refraction ? refractionColors_[frame_]
                                                            : sceneLinearTextures_.at(UINT64_MAX))
                                  atIndex:8];
              [encoder setFragmentSamplerState:uiSampler_ atIndex:8];
              [encoder setVertexBytes:&constants length:sizeof(constants) atIndex:0];
              [encoder setFragmentBytes:&constants length:sizeof(constants) atIndex:0];
              const auto parameters =
                  PackPbrMaterial(drawData, material, true, true, width_, height_);
              [encoder setFragmentBytes:parameters.data() length:sizeof(parameters) atIndex:1];
              [encoder setVertexBytes:parameters.data() length:sizeof(parameters) atIndex:1];
              const std::array ids{
                  material.textureId ? material.textureId : UINT64_MAX,
                  material.normalTextureId ? material.normalTextureId : UINT64_MAX - 1,
                  material.ormTextureId ? material.ormTextureId : UINT64_MAX,
                  material.emissionTextureId ? material.emissionTextureId : UINT64_MAX};
              for (NSUInteger map = 0; map < ids.size(); ++map) {
                const auto texture = (map == 0 || map == 3) ? sceneSrgbTextures_.at(ids[map])
                                                            : sceneTextures_.at(ids[map]);
                [encoder setFragmentTexture:texture atIndex:map];
                [encoder setFragmentSamplerState:uiSampler_ atIndex:map];
              }
              const std::array environmentIds{
                  drawData.environment ? drawData.environment->diffuseTextureId : UINT64_MAX,
                  drawData.environment ? drawData.environment->specularTextureId : UINT64_MAX,
                  drawData.environment ? drawData.environment->brdfTextureId : UINT64_MAX};
              for (NSUInteger map = 0; map < 3; ++map) {
                [encoder setFragmentTexture:sceneLinearTextures_.at(environmentIds[map])
                                    atIndex:map + 4];
                [encoder setFragmentSamplerState:map == 2 ? uiSampler_ : environmentSampler_
                                         atIndex:map + 4];
              }
            } else {
              [encoder setVertexBytes:&constants length:sizeof(constants) atIndex:2];
              const auto id = material.textureId ? material.textureId : UINT64_MAX;
              [encoder setFragmentTexture:sceneTextures_.at(id) atIndex:0];
            }
            const auto geometry = MeshBuffer(static_cast<std::size_t>(&batch - batches.data()));
            [encoder
                setVertexBuffer:geometry
                         offset:MeshVertexOffset(static_cast<std::size_t>(&batch - batches.data()))
                        atIndex:drawData.pbr ? 2 : 0];
            const auto indexOffset = MeshIndexOffset(
                batch, static_cast<std::size_t>(&batch - batches.data()), vertices.size());
            [encoder drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                                indexCount:batch.indexCount
                                 indexType:MTLIndexTypeUInt16
                               indexBuffer:geometry
                         indexBufferOffset:indexOffset
                             instanceCount:batch.instanceCount
                                baseVertex:0
                              baseInstance:batch.firstInstance];
          }
        }
        [encoder endEncoding];
      }
      if (drawData.sampledByUi && !sceneUi_.Publish(sceneViewSlot_))
        return SurfaceStatus::Unsupported;
      static_cast<void>(sceneViews_.Commit(drawData, width_, height_, uiRendered_));
      sceneDrawn_ = true;
      sceneOffscreen_ = drawData.offscreen;
      sceneHdr_ = drawData.hdr;
      sceneExposure_ = drawData.exposure;
      sceneBloom_ = drawData.bloom.value_or(SceneBloom{0, 1, 12});
      sceneColorGrade_ = drawData.colorGrade.value_or(SceneColorGrade{});
      sceneDepthOfField_ = drawData.depthOfField.value_or(SceneDepthOfField{10, 0, 12});
      sceneAntiAliasing_ = drawData.postProcessAntiAliasing;
      sceneOcclusion_ = drawData.screenSpaceOcclusion.value_or(SceneScreenSpaceOcclusion{0});
      ++diagnostics_.sceneDrawCalls;
      diagnostics_.sceneInstances += instances.size();
      if (drawData.offscreen)
        ++diagnostics_.sceneOffscreenDrawCalls;
      return SurfaceStatus::Ready;
    }
  }
  SurfaceStatus RecordComposite() override {
    @autoreleasepool {
      if (thread_ != std::this_thread::get_id())
        return SurfaceStatus::WrongThread;
      if (!drawable_ || !commands_ || !sceneOffscreen_ || sceneComposited_ || uiRendered_)
        return SurfaceStatus::InvalidDescriptor;
      if (sceneHdr_) {
        auto *pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.colorAttachments[0].texture = drawable_.texture;
        pass.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        pass.colorAttachments[0].storeAction = MTLStoreActionStore;
        auto encoder = [commands_ renderCommandEncoderWithDescriptor:pass];
        if (!encoder)
          return SurfaceStatus::DeviceLost;
        [encoder setRenderPipelineState:tonePipeline_];
        [encoder setCullMode:MTLCullModeNone];
        [encoder setViewport:MTLViewport{0, 0, static_cast<double>(width_),
                                         static_cast<double>(height_), 0, 1}];
        [encoder setFragmentTexture:sceneColors_[frame_] atIndex:0];
        [encoder setFragmentSamplerState:uiSampler_ atIndex:0];
        const auto settings =
            PackToneParameters(sceneExposure_, true, sceneBloom_, sceneColorGrade_, width_, height_,
                               sceneDepthOfField_, sceneAntiAliasing_, sceneOcclusion_);
        [encoder setFragmentBytes:settings.data() length:sizeof(settings) atIndex:0];
        [encoder setVertexBytes:toneVertices.data() length:sizeof(toneVertices) atIndex:0];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [encoder endEncoding];
#if defined(NEXORA_METAL_SCENE_TESTING)
        compositedTesting_ = drawable_.texture;
#endif
        sceneComposited_ = true;
        ++diagnostics_.sceneComposites;
        return SurfaceStatus::Ready;
      }
      id<MTLBlitCommandEncoder> encoder = [commands_ blitCommandEncoder];
      if (!encoder)
        return SurfaceStatus::DeviceLost;
      [encoder copyFromTexture:sceneColors_[frame_]
                   sourceSlice:0
                   sourceLevel:0
                  sourceOrigin:MTLOriginMake(0, 0, 0)
                    sourceSize:MTLSizeMake(width_, height_, 1)
                     toTexture:drawable_.texture
              destinationSlice:0
              destinationLevel:0
             destinationOrigin:MTLOriginMake(0, 0, 0)];
      [encoder endEncoding];
      sceneComposited_ = true;
      ++diagnostics_.sceneComposites;
      return SurfaceStatus::Ready;
    }
  }
#if defined(NEXORA_METAL_SCENE_TESTING)
  // Compiled only into the native pixel test, never exported by the production surface.
  std::vector<std::byte> ReadScenePixelsForTesting() {
    const auto pitch = (static_cast<std::size_t>(width_) * 4 + 255) & ~std::size_t{255};
    auto buffer = NewBuffer(pitch * height_, MTLResourceStorageModeShared);
    auto command = [queue_ commandBuffer];
    auto encoder = [command blitCommandEncoder];
    auto texture = !sceneOffscreen_ || sceneHdr_ || sceneUi_.Sampled() ? compositedTesting_
                                                                       : sceneColors_[frame_];
    if (!buffer || !encoder || !texture)
      return {};
    [encoder copyFromTexture:texture
                     sourceSlice:0
                     sourceLevel:0
                    sourceOrigin:MTLOriginMake(0, 0, 0)
                      sourceSize:MTLSizeMake(width_, height_, 1)
                        toBuffer:buffer
               destinationOffset:0
          destinationBytesPerRow:pitch
        destinationBytesPerImage:pitch * height_];
    [encoder endEncoding];
    [command commit];
    [command waitUntilCompleted];
    if (command.status == MTLCommandBufferStatusError)
      return {};
    std::vector<std::byte> pixels(static_cast<std::size_t>(width_) * height_ * 4);
    for (std::size_t y = 0; y < height_; ++y)
      std::memcpy(pixels.data() + y * width_ * 4,
                  static_cast<const std::byte *>(buffer.contents) + y * pitch, width_ * 4);
    return pixels;
  }
#endif
  std::span<const SurfaceGpuTiming> CompletedGpuSlots() const noexcept override {
    return completedGpuSlots_.samples;
  }
  SurfaceDiagnostics Diagnostics() const noexcept override {
    auto result = diagnostics_;
    result.backend = SurfaceBackend::Metal;
    result.gpuMemory = gpuMemory_.Usage();
    result.gpuMemory.creationRefused = !valid_ && !destroyed_ && result.gpuMemory.refusals != 0;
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
    if (thread_ != std::this_thread::get_id())
      return SurfaceStatus::WrongThread;
    if (destroyed_)
      return SurfaceStatus::SurfaceLost;
    if (drawable_ || commands_)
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
        const auto it = uiTextureMetadata_.find(id);
        if (!id || (it != uiTextureMetadata_.end() && !it->second.immutable))
          return SurfaceStatus::InvalidDescriptor;
      }
    auto commands = inflight_[lastSubmittedSlot_];
    if (commands && commands.status == MTLCommandBufferStatusError)
      return SurfaceStatus::DeviceLost;
    const bool pending = defer && commands && commands.status != MTLCommandBufferStatusCompleted;
    if (pending)
      retiredTextures_[lastSubmittedSlot_].reserve(retiredTextures_[lastSubmittedSlot_].size() +
                                                   (scene ? 3 : 1) * ids.size());
    if (!defer && !DrainFrames())
      return SurfaceStatus::DeviceLost;
    const auto retire = [&](auto &textures, auto key) {
      const auto it = textures.find(key);
      if (it == textures.end())
        return;
      if (pending)
        retiredTextures_[lastSubmittedSlot_].push_back(it->second);
      textures.erase(it);
    };
    for (auto key : ids) {
      if (scene) {
        retire(sceneTextures_, key);
        retire(sceneSrgbTextures_, key);
        retire(sceneLinearTextures_, key);
      } else {
        retire(uiTextures_, key);
        sparseAtlases_.Remove(key);
        uiTextureMetadata_.erase(key);
      }
    }
    return SurfaceStatus::Ready;
  }
  SurfaceStatus DrainAndDestroy() override {
    @autoreleasepool {
      if (destroyed_)
        return SurfaceStatus::Ready;
      if (thread_ != std::this_thread::get_id())
        return SurfaceStatus::WrongThread;
      // Drop an abandoned recording before releasing its storage. Submitted recordings are drained.
      drawable_ = nil;
      commands_ = nil;
      computeCommands_ = nil;
      computeReady_ = nil;
      valid_ = false;
      const bool drained = DrainFrames();
      submissionCounters_.Close();
      if (tracing_) {
        if (@available(macOS 10.15, *))
          [[MTLCaptureManager sharedCaptureManager] stopCapture];
        tracing_ = false;
      }
      ResetTwoDLinearFrames();
      twoDLinearPipeline_ = twoDLinearInstancePipeline_ = twoDLinearCompositePipeline_ =
          twoDBloomPipeline_ = nil;
      twoDShadowPipeline_ = nil;
      meshResidency_.Clear(diagnostics_.sceneGeometryResidency);
      for (std::size_t i = 0; i < kFrames; ++i) {
        uiUploads_[i] = nil;
        for (auto &upload : sceneUploads_[i]) {
          upload.allocation = nil;
          upload.geometry.Clear(diagnostics_.sceneGeometryUploadCache);
          upload.capacity = 0;
        }
        sceneDepths_[i] = nil;
        shadowColors_[i] = shadowDepths_[i] = nil;
        sceneColors_[i] = nil;
        secondarySceneColors_[i] = nil;
        refractionColors_[i] = nil;
        reflectionColors_[i] = nil;
      }
      uiTextures_.clear();
      sceneLinearTextures_.clear();
      sceneSrgbTextures_.clear();
      sceneTextures_.clear();
      uiPipeline_ = nil;
      spritePipeline_ = nil;
      scenePipeline_ = nil;
      skinPipeline_ = nil;
      skinAttempted_ = false;
      scenePbrPipeline_ = nil;
      sceneHdrBlendPipeline_ = nil;
      blendDepthState_ = nil;
      sceneHdrPipeline_ = tonePipeline_ = shadowPipeline_ = nil;
#if defined(NEXORA_METAL_SCENE_TESTING)
      compositedTesting_ = nil;
#endif
      depthState_ = nil;
      uiSampler_ = nil;
      uiNearestSampler_ = nil;
      uiTextureMetadata_.clear();
      environmentSampler_ = shadowSampler_ = nil;
      layer_ = nil;
      renderCounters_ = {};
      feedback_ = {};
      [lastCompute_ waitUntilCompleted];
      lastCompute_ = nil;
      computeQueue_ = nil;
      [lastCopy_ waitUntilCompleted];
      lastCopy_ = nil;
      copyQueue_ = nil;
      queue_ = nil;
      device_ = nil;
      sparseAtlases_.Clear();
      gpuMemory_.Close();
      destroyed_ = true;
      return drained ? SurfaceStatus::Ready : SurfaceStatus::DeviceLost;
    }
  }

private:
  static constexpr std::size_t kFrames = 3;
  void SignalAuxiliary(id<MTLCommandBuffer> batch, id<MTLSharedEvent> event,
                       std::uint64_t value = 1) API_AVAILABLE(macos(10.14), ios(12.0)) {
    [batch encodeSignalEvent:event value:value];
    auto failed = queueFailed_;
    [batch addCompletedHandler:^(id<MTLCommandBuffer> command) {
      if (command.status == MTLCommandBufferStatusError) {
        failed->store(true);
        // An encoder failure can skip the GPU signal. Release the dependent frame.
        if (event.signaledValue < value)
          event.signaledValue = value;
      }
    }];
  }
  // The first scene, Sprite or UI encoder contributes one render-pass sample.
  // Timestamp attachments, if present, remain in slot zero.
  id<MTLRenderCommandEncoder> ProfiledRenderPass(MTLRenderPassDescriptor *pass) {
    if (@available(macOS 11.0, *)) {
      auto &sample = renderCounters_[frame_];
      if (gpuTimingEnabled_ && !sample.recorded) {
        if (!sample.tried) {
          sample.tried = true;
          if ([device_ supportsCounterSampling:MTLCounterSamplingPointAtStageBoundary]) {
            for (id<MTLCounterSet> set in device_.counterSets) {
              const bool cycles = [set.name isEqualToString:MTLCommonCounterSetStageUtilization];
              if (!cycles && ![set.name isEqualToString:MTLCommonCounterSetStatistic])
                continue;
              auto desc = [MTLCounterSampleBufferDescriptor new];
              desc.counterSet = set;
              desc.sampleCount = 4;
              desc.storageMode = MTLStorageModeShared;
              NSError *error = nil;
              auto buffer = [device_ newCounterSampleBufferWithDescriptor:desc error:&error];
              if (cycles)
                sample.cycles = buffer;
              else
                sample.buffer = buffer;
            }
          }
        }
        if (sample.buffer || sample.cycles) {
          const unsigned first = pass.sampleBufferAttachments[0].sampleBuffer ? 1 : 0;
          unsigned next = first;
          for (id<MTLCounterSampleBuffer> buffer : {sample.buffer, sample.cycles}) {
            if (!buffer)
              continue;
            auto slot = pass.sampleBufferAttachments[next++];
            slot.sampleBuffer = buffer;
            slot.startOfVertexSampleIndex = 0;
            slot.endOfVertexSampleIndex = 1;
            slot.startOfFragmentSampleIndex = 2;
            slot.endOfFragmentSampleIndex = 3;
          }
          auto encoder = [commands_ renderCommandEncoderWithDescriptor:pass];
          while (next > first)
            pass.sampleBufferAttachments[--next].sampleBuffer = nil;
          sample.recorded = encoder != nil;
          return encoder;
        }
      }
    }
    return [commands_ renderCommandEncoderWithDescriptor:pass];
  }
  void ReadRenderCounters(std::size_t index, SurfaceGpuTiming &timing) noexcept {
    if (@available(macOS 11.0, *)) {
      auto &sample = renderCounters_[index];
      if (!sample.recorded || inflight_[index].status != MTLCommandBufferStatusCompleted)
        return;
      if (sample.cycles) {
        NSData *cycles = [sample.cycles resolveCounterRange:NSMakeRange(0, 4)];
        std::array<MTLCounterResultStageUtilization, 4> values{};
        if (cycles && cycles.length == sizeof(values)) {
          std::memcpy(values.data(), cycles.bytes, sizeof(values));
          const auto v0 = values[0].vertexCycles, v1 = values[1].vertexCycles;
          const auto f0 = values[2].fragmentCycles, f1 = values[3].fragmentCycles;
          const auto r0 = values[2].renderTargetCycles, r1 = values[3].renderTargetCycles;
          if (v1 != MTLCounterErrorValue && f1 != MTLCounterErrorValue &&
              r1 != MTLCounterErrorValue && v0 <= v1 && f0 <= f1 && r0 <= r1)
            timing.renderCycles = SurfaceRenderCycles{v1 - v0, f1 - f0, r1 - r0};
        }
      }
      if (!sample.buffer)
        return;
      NSData *data = [sample.buffer resolveCounterRange:NSMakeRange(0, 4)];
      std::array<MTLCounterResultStatistic, 4> values{};
      if (!data || data.length != sizeof(values))
        return;
      std::memcpy(values.data(), data.bytes, sizeof(values));
      const auto v0 = values[0].vertexInvocations, v1 = values[1].vertexInvocations;
      const auto f0 = values[2].fragmentInvocations, f1 = values[3].fragmentInvocations;
      if (v1 != MTLCounterErrorValue && f1 != MTLCounterErrorValue && v0 <= v1 && f0 <= f1) {
        SurfacePipelineStatistics stats{v1 - v0, f1 - f0, {}, true};
        const auto delta = [](std::uint64_t start,
                              std::uint64_t end) -> std::optional<std::uint64_t> {
          if (end == MTLCounterErrorValue || start > end)
            return std::nullopt;
          return end - start;
        };
        stats.clipperInvocations =
            delta(values[0].clipperInvocations, values[1].clipperInvocations);
        stats.clipperPrimitivesOut =
            delta(values[0].clipperPrimitivesOut, values[1].clipperPrimitivesOut);
        stats.fragmentsPassed = delta(values[2].fragmentsPassed, values[3].fragmentsPassed);
        timing.pipelineStatistics = stats;
      }
    }
  }
  void CollectGpuTiming(std::size_t slot) noexcept {
    auto &sample = feedback_[slot];
    if (sample.tag.id && inflight_[slot].status == MTLCommandBufferStatusCompleted) {
      sparseAtlases_.ApplyFeedback(sample.tag,
                                   {static_cast<const unsigned *>(sample.buffer.contents),
                                    sample.tag.columns * sample.tag.rows});
      sample.tag = {};
    }
    if (!timingSequences_[slot] || inflight_[slot].status != MTLCommandBufferStatusCompleted)
      return;
    std::optional<double> measured, graphicsStart, computeStart, computeMs;
    auto source = GpuTimingSource::Unavailable;
    const auto compute = computeTimes_[slot];
    if (@available(macOS 10.15, *)) {
      source = GpuTimingSource::MetalCommandBuffer;
      auto interval = [](id<MTLCommandBuffer> batch, std::optional<double> &start,
                         std::optional<double> &ms) {
        if (!batch || batch.status != MTLCommandBufferStatusCompleted)
          return;
        const double begin = batch.GPUStartTime, end = batch.GPUEndTime;
        if (std::isfinite(begin) && begin > 0 && std::isfinite(end) && end >= begin &&
            std::isfinite(end * 1000)) {
          start = begin * 1000;
          ms = (end - begin) * 1000;
        }
      };
      interval(inflight_[slot], graphicsStart, measured);
      interval(compute, computeStart, computeMs);
    }
    auto &timing = completedGpuSlots_.Begin(slot, diagnostics_.gpuTiming);
    auto &copies = copyTimes_[slot];
    std::optional<detail::CopyBatchTiming::Metrics> copyMetrics;
    if (@available(macOS 10.15, *)) {
      if (copies.count && copies.count <= copies.buffers.size()) {
        detail::CopyBatchTiming batches;
        bool complete = true;
        for (std::size_t i = 0; i < copies.count; ++i) {
          auto batch = copies.buffers[i];
          if (batch.status != MTLCommandBufferStatusCompleted ||
              !batches.Add(batch.GPUStartTime * 1000, batch.GPUEndTime * 1000, copies.waits[i])) {
            complete = false;
            break;
          }
        }
        if (complete) {
          std::optional<double> previousRead;
          if (copies.reader && copies.reader.status == MTLCommandBufferStatusCompleted) {
            const double end = copies.reader.GPUEndTime * 1000;
            if (std::isfinite(end) && end > 0)
              previousRead = end;
          }
          copyMetrics = batches.Resolve(copyWindow_, graphicsStart, measured, previousRead);
        }
      }
    }
    const auto copyMs = copyMetrics ? std::optional<double>{copyMetrics->total} : std::nullopt;
    const auto deltas = submissionCounters_.Read(slot, timingSequences_[slot]);
    if (detail::CompleteGpuFrame(timing, timingSequences_[slot], source, measured, skinTimed_[slot],
                                 {compute != nil, computeMs}, {copies.count != 0, copyMs})) {
      detail::ApplySubmissionCounters(timing, deltas);
      timing.captureLabel =
          detail::CaptureLabel(SurfaceBackend::Metal, captureId_, timing.completedSubmission);
      if (@available(macOS 11.0, *)) {
        ReadRenderCounters(slot, timing);
        auto &clock = skinQueries_[slot];
        if (timing.skinDispatched && clock.effectsQueries &&
            (compute ? compute : inflight_[slot]).status == MTLCommandBufferStatusCompleted) {
          NSData *data = [clock.effectsQueries resolveCounterRange:NSMakeRange(0, 2)];
          std::array<MTLCounterResultTimestamp, 2> values{};
          if (data && data.length == sizeof(values)) {
            std::memcpy(values.data(), data.bytes, sizeof(values));
            const auto start = values[0].timestamp, end = values[1].timestamp;
            if (start && end && start != MTLCounterErrorValue && end != MTLCounterErrorValue)
              timing.skinMilliseconds = detail::TimestampMilliseconds(
                  start, end, 64, 1.0,
                  detail::CompletionWallMilliseconds(clock.effectsSubmittedAt));
          }
        }
      }
      if (copyMetrics && measured)
        timing.copyOverlapMilliseconds = copyMetrics->sameFrame;
    }
    // Shared events may suspend graphics inside its command-buffer interval.
    // Omit uncertain prefixes in both rolling comparisons.
    if (compute) {
      std::optional<double> ready;
      if (computeStart && computeMs)
        ready = *computeStart + *computeMs;
      detail::AfterGpuWait(graphicsStart, measured, ready);
    }
    if (copies.count) {
      std::optional<double> ready;
      if (copyMetrics)
        ready = copyMetrics->last;
      detail::AfterGpuWait(graphicsStart, measured, ready);
    }
    timing.computeOverlap =
        computeWindow_.Observe(graphicsStart, measured, computeStart, computeMs);
    timing.copyOverlap = copyWindow_.Observe(graphicsStart, measured, {}, {});
    completedGpuSlots_.Publish(timing, diagnostics_.gpuTiming);
    computeTimes_[slot] = nil;
    copies = {};
  }
  bool CompleteSubmittedMeshes() {
    for (std::size_t slot = 0; slot < kFrames; ++slot) {
      if (!inflight_[slot])
        continue;
      [inflight_[slot] waitUntilCompleted];
      ++diagnostics_.fenceWaits;
      CollectGpuTiming(slot);
      if (inflight_[slot].status == MTLCommandBufferStatusError) {
        diagnostics_.lastPlatformResult = static_cast<std::int64_t>(inflight_[slot].error.code);
        return false;
      }
      inflight_[slot] = nil;
      // Only submitted/completed slots may release retirements. The current recording can
      // still reference textures retired by an earlier UI draw in this same frame.
      retiredTextures_[slot].clear();
    }
    return true;
  }
  void DescribeHeapPages(SurfaceMemoryProfile &profile) const override {
    meshResidency_.Describe(profile);
    texturePages_.Describe(profile);
  }
  static bool WriteMesh(MetalMeshAllocation &a, std::size_t offset,
                        const detail::MeshGeometryKey &key) {
    if (!a.buffer.contents)
      return false;
    std::memcpy(static_cast<std::byte *>(a.buffer.contents) + offset, key.Data(), key.Bytes());
    return true;
  }
  std::optional<std::size_t> RetainMesh(const detail::MeshGeometryView &view) {
    return meshResidency_.Retain(
        view, diagnostics_.sceneGeometryResidency, gpuMemory_.Enabled(),
        [&](MetalMeshAllocation &allocation, std::size_t capacity) -> std::size_t {
          if ([device_ heapBufferSizeAndAlignWithLength:capacity
                                                options:MTLResourceStorageModeShared]
                  .size > (8u << 20))
            return 0;
          allocation.buffer = NewBuffer(capacity, MTLResourceStorageModeShared);
          return allocation.buffer ? allocation.buffer.allocatedSize : 0;
        },
        WriteMesh, [&] { return CompleteSubmittedMeshes(); });
  }
  id<MTLBuffer> MeshBuffer(std::size_t ordinal) const {
    if (ordinal < meshBindings_.size() && meshBindings_[ordinal] != UINT8_MAX)
      return meshResidency_.At(meshBindings_[ordinal]).resource.page->resource.buffer;
    return ActiveSceneUpload().allocation;
  }
  NSUInteger MeshVertexOffset(std::size_t ordinal) const {
    return ordinal < meshBindings_.size() && meshBindings_[ordinal] != UINT8_MAX
               ? meshResidency_.At(meshBindings_[ordinal]).resource.offset
               : 0;
  }
  NSUInteger MeshIndexOffset(const SceneMeshBatch &batch, std::size_t ordinal,
                             std::size_t vertexBytes) const {
    if (ordinal < meshBindings_.size() && meshBindings_[ordinal] != UINT8_MAX)
      return MeshVertexOffset(ordinal) +
             meshResidency_.At(meshBindings_[ordinal]).key.VertexBytes();
    return vertexBytes + batch.firstIndex * sizeof(std::uint16_t);
  }
  bool DrainFrames() {
    bool success = true;
    for (std::size_t i = 0; i < kFrames; ++i) {
      if (inflight_[i]) {
        [inflight_[i] waitUntilCompleted];
        ++diagnostics_.fenceWaits;
        CollectGpuTiming(i);
        if (inflight_[i].status == MTLCommandBufferStatusError) {
          diagnostics_.lastPlatformResult = static_cast<std::int64_t>(inflight_[i].error.code);
          success = false;
        }
        inflight_[i] = nil;
      }
      retiredTextures_[i].clear();
    }
    return success;
  }
  bool ValidateScene(const SceneDrawData &data) const {
    if (!ValidateSceneMaterials(data.materials, data.batches) || !ValidatePbrData(data) ||
        data.vertices.empty() || data.vertices.size() > 65535 || data.indices.empty() ||
        data.indices.size() > 1048576 || data.indices.size() % 3 != 0 ||
        data.instances.size() > 4096 || data.textureUploads.size() > 16 ||
        data.textureId >= UINT64_MAX - 1 ||
        !ValidateSceneMeshBatches(data.batches, data.indices.size(),
                                  std::max<std::size_t>(data.instances.size(), 1)))
      return false;
    for (const auto index : data.indices)
      if (index >= data.vertices.size())
        return false;
    const auto finite = [](const auto &values) {
      return std::all_of(std::begin(values), std::end(values),
                         [](float v) { return std::isfinite(v); });
    };
    for (const auto &vertex : data.vertices)
      if (!finite(vertex.position) || !finite(vertex.normal) || !finite(vertex.uv))
        return false;
    if (!finite(data.model_view_projection) || !finite(data.light_direction) ||
        !finite(data.light_color) || !finite(data.base_color))
      return false;
    for (const auto &instance : data.instances) {
      SceneInstanceUpload packed;
      if (!PackSceneInstance(instance, packed))
        return false;
    }
    if (!ValidateEnvironmentResidency(data, [&](std::uint64_t id) {
          const auto found = sceneLinearTextures_.find(id);
          return found == sceneLinearTextures_.end()
                     ? 0U
                     : static_cast<std::uint32_t>(found->second.mipmapLevelCount);
        }))
      return false;
    for (const auto &upload : data.linearTextureUploads)
      if (sceneTextures_.contains(upload.textureId))
        return false;
    for (const auto &upload : data.textureUploads)
      if (sceneLinearTextures_.contains(upload.textureId))
        return false;
    for (std::size_t i = 0; i < data.textureUploads.size(); ++i) {
      const auto &upload = data.textureUploads[i];
      if (upload.blockBytes || !ValidTexture(upload) || upload.textureId >= UINT64_MAX - 1 ||
          upload.width > 1024 || upload.height > 1024)
        return false;
      for (std::size_t j = 0; j < i; ++j)
        if (data.textureUploads[j].textureId == upload.textureId)
          return false;
    }
    for (const auto &material : data.materials)
      if (material.textureId && !sceneTextures_.contains(material.textureId) &&
          std::none_of(
              data.textureUploads.begin(), data.textureUploads.end(),
              [&material](const auto &upload) { return upload.textureId == material.textureId; }))
        return false;
    if (data.pbr) {
      if (!scenePbrPipeline_)
        return false;
      for (const auto &material : data.materials)
        for (const auto id :
             {material.normalTextureId, material.ormTextureId, material.emissionTextureId})
          if (id && !sceneTextures_.contains(id) &&
              std::none_of(data.textureUploads.begin(), data.textureUploads.end(),
                           [id](const auto &upload) { return upload.textureId == id; }))
            return false;
    }
    return !data.textureId || sceneTextures_.contains(data.textureId) ||
           std::any_of(data.textureUploads.begin(), data.textureUploads.end(),
                       [&data](const auto &upload) { return upload.textureId == data.textureId; });
  }
  static bool ValidTexture(const UiTextureUpload &upload) {
    return upload.textureId != 0 && upload.width != 0 && upload.width <= 4096 &&
           upload.height != 0 && upload.height <= 4096 && upload.ValidLevels();
  }
  bool ValidateUi(const UiDrawData &data) const {
    const std::size_t indexSize = data.indices32Bit ? 4 : 2;
    if (data.vertices.size() > 1048576 || data.indices.size() > 4194304 ||
        data.indices.size() % indexSize != 0 || data.commands.size() > 65536 ||
        // The Editor can resend 64 live images plus its font after a DPI/domain change.
        data.textureUploads.size() > 65)
      return false;
    for (const auto &upload : data.textureUploads)
      if (!ValidTexture(upload))
        return false;
    for (const auto &command : data.commands) {
      if (command.clipX < 0 || command.clipY < 0 || command.clipWidth == 0 ||
          command.clipHeight == 0 || static_cast<std::uint32_t>(command.clipX) >= width_ ||
          static_cast<std::uint32_t>(command.clipY) >= height_ ||
          command.clipWidth > width_ - static_cast<std::uint32_t>(command.clipX) ||
          command.clipHeight > height_ - static_cast<std::uint32_t>(command.clipY) ||
          (!command.instanceCount &&
           (command.indexOffset > data.indices.size() / indexSize ||
            command.elementCount > data.indices.size() / indexSize - command.indexOffset)))
        return false;
      if (command.instanceCount)
        continue;
      for (std::size_t i = command.indexOffset; i < command.indexOffset + command.elementCount;
           ++i) {
        std::uint32_t index = 0;
        std::memcpy(&index, data.indices.data() + i * indexSize, indexSize);
        const auto vertex = static_cast<std::int64_t>(index) + command.vertexOffset;
        if (vertex < 0 || static_cast<std::uint64_t>(vertex) >= data.vertices.size())
          return false;
      }
    }
    return true;
  }
  bool RecordShadow(const SceneDrawData &draw, std::size_t instanceOffset) {
    const auto resolution = draw.shadow->resolution;
    const auto ensure = [&](id<MTLTexture> __strong &texture, MTLPixelFormat format) {
      if (texture && texture.width == resolution && texture.height == resolution)
        return true;
      auto *descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
                                                                            width:resolution
                                                                           height:resolution
                                                                        mipmapped:NO];
      descriptor.storageMode = MTLStorageModePrivate;
      descriptor.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
      texture = NewTexture(descriptor);
      return texture != nil;
    };
    if (!ensure(shadowColors_[frame_], MTLPixelFormatR32Float) ||
        !ensure(shadowDepths_[frame_], MTLPixelFormatDepth32Float))
      return false;
    auto *pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = shadowColors_[frame_];
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    pass.colorAttachments[0].clearColor = MTLClearColorMake(1, 1, 1, 1);
    pass.depthAttachment.texture = shadowDepths_[frame_];
    pass.depthAttachment.loadAction = MTLLoadActionClear;
    pass.depthAttachment.storeAction = MTLStoreActionDontCare;
    pass.depthAttachment.clearDepth = 1;
    auto encoder = [commands_ renderCommandEncoderWithDescriptor:pass];
    if (!encoder)
      return false;
    [encoder setRenderPipelineState:shadowPipeline_];
    [encoder setDepthStencilState:depthState_];
    [encoder setCullMode:MTLCullModeNone];
    [encoder setViewport:MTLViewport{0, 0, static_cast<double>(resolution),
                                     static_cast<double>(resolution), 0, 1}];
    std::array<float, 28> constants{};
    std::copy(draw.shadow->lightViewProjection.begin(), draw.shadow->lightViewProjection.end(),
              constants.begin());
    [encoder setVertexBytes:constants.data() length:sizeof(constants) atIndex:0];
    [encoder setVertexBuffer:ActiveSceneUpload().allocation offset:instanceOffset atIndex:3];
    const SceneMeshBatch whole{
        0, static_cast<std::uint32_t>(draw.indices.size()), 0,
        static_cast<std::uint32_t>(std::max<std::size_t>(draw.instances.size(), 1)), 0};
    const auto batches =
        draw.batches.empty() ? std::span<const SceneMeshBatch>(&whole, 1) : draw.batches;
    for (const auto &batch : batches) {
      const auto material = ResolveSceneMaterial(draw, batch.materialIndex);
      if (!material.castsShadow)
        continue;
      diagnostics_.sceneShadowInstances += batch.instanceCount;
      const auto parameters = PackPbrMaterial(draw, material, true);
      [encoder setVertexBytes:parameters.data() length:sizeof(parameters) atIndex:1];
      [encoder setFragmentBytes:parameters.data() length:sizeof(parameters) atIndex:1];
      const auto id = material.textureId ? material.textureId : UINT64_MAX;
      [encoder setFragmentTexture:sceneSrgbTextures_.at(id) atIndex:0];
      [encoder setFragmentSamplerState:uiSampler_ atIndex:0];
      const auto geometry = MeshBuffer(static_cast<std::size_t>(&batch - batches.data()));
      [encoder setVertexBuffer:geometry
                        offset:MeshVertexOffset(static_cast<std::size_t>(&batch - batches.data()))
                       atIndex:2];
      const auto indexOffset = MeshIndexOffset(
          batch, static_cast<std::size_t>(&batch - batches.data()), draw.vertices.size_bytes());
      [encoder drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                          indexCount:batch.indexCount
                           indexType:MTLIndexTypeUInt16
                         indexBuffer:geometry
                   indexBufferOffset:indexOffset
                       instanceCount:batch.instanceCount
                          baseVertex:0
                        baseInstance:batch.firstInstance];
    }
    [encoder endEncoding];
    ++diagnostics_.sceneShadowPasses;
    return true;
  }
  bool EnsureSceneTargets(bool offscreen, bool hdr, bool refraction, bool reflection,
                          bool secondary = false) {
    const auto ensure = [&](id<MTLTexture> __strong &texture, MTLPixelFormat format) {
      if (texture && texture.width == width_ && texture.height == height_ &&
          texture.pixelFormat == format)
        return true;
      auto *descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
                                                                            width:width_
                                                                           height:height_
                                                                        mipmapped:NO];
      descriptor.storageMode = MTLStorageModePrivate;
      descriptor.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
      texture = NewTexture(descriptor);
      return texture != nil;
    };
    auto &color = secondary ? secondarySceneColors_[frame_] : sceneColors_[frame_];
    return (!reflection || ensure(reflectionColors_[frame_], MTLPixelFormatRGBA16Float)) &&
           (!refraction || ensure(refractionColors_[frame_], MTLPixelFormatRGBA16Float)) &&
           ensure(sceneDepths_[frame_], MTLPixelFormatDepth32Float) &&
           (!offscreen ||
            ensure(color, hdr ? MTLPixelFormatRGBA16Float : MTLPixelFormatBGRA8Unorm));
  }
#include "SparseAtlasMetal.inl"
#include "TexturePagesMetal.inl"
  id<MTLTexture> CreateTexture(const UiTextureUpload &upload, bool scene = false,
                               std::uint32_t levels = 1) {
    auto *descriptor =
        [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                           width:upload.width
                                                          height:upload.height
                                                       mipmapped:levels > 1];
    descriptor.mipmapLevelCount = levels;
    descriptor.usage = MTLTextureUsageShaderRead | (scene ? MTLTextureUsagePixelFormatView : 0);
    if (gpuMemory_.Enabled() && (scene || upload.immutable)) {
      if (auto placed =
              StageTexture(upload, descriptor, levels,
                           scene ? detail::TextureKey::Scene : detail::TextureKey::Sprite, false))
        return placed;
    }
    descriptor.storageMode = MTLStorageModeManaged;
    if (@available(macOS 10.15, *)) {
      if (device_.hasUnifiedMemory)
        descriptor.storageMode = MTLStorageModeShared;
    }
    id<MTLTexture> texture = NewTexture(descriptor);
    if (texture) {
      std::size_t offset = 0;
      auto width = upload.width, height = upload.height;
      for (std::uint32_t level = 0; level < levels; ++level) {
        [texture replaceRegion:MTLRegionMake2D(0, 0, width, height)
                   mipmapLevel:level
                     withBytes:upload.pixels.data() + offset
                   bytesPerRow:width * 4];
        offset += static_cast<std::size_t>(width) * height * 4;
        width = std::max(1U, width / 2);
        height = std::max(1U, height / 2);
      }
    }
    return texture;
  }
  id<MTLTexture> CreateLinearTexture(const SceneLinearTextureUpload &upload) {
    auto *descriptor =
        [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA16Float
                                                           width:upload.width
                                                          height:upload.height
                                                       mipmapped:upload.mipLevels > 1];
    descriptor.mipmapLevelCount = upload.mipLevels;
    descriptor.usage = MTLTextureUsageShaderRead;
    if (gpuMemory_.Enabled()) {
      const UiTextureUpload linear{upload.textureId, upload.width, upload.height, upload.width * 8,
                                   upload.pixels};
      if (auto placed =
              StageTexture(linear, descriptor, upload.mipLevels, detail::TextureKey::Linear, false))
        return placed;
    }
    descriptor.storageMode = MTLStorageModeManaged;
    if (@available(macOS 10.15, *)) {
      if (device_.hasUnifiedMemory)
        descriptor.storageMode = MTLStorageModeShared;
    }
    id<MTLTexture> texture = NewTexture(descriptor);
    if (!texture)
      return nil;
    auto width = upload.width, height = upload.height;
    std::size_t offset = 0;
    for (std::uint32_t level = 0; level < upload.mipLevels; ++level) {
      [texture replaceRegion:MTLRegionMake2D(0, 0, width, height)
                 mipmapLevel:level
                   withBytes:upload.pixels.data() + offset
                 bytesPerRow:width * 8];
      offset += static_cast<std::size_t>(width) * height * 8;
      width = std::max(1U, width / 2);
      height = std::max(1U, height / 2);
    }
    return texture;
  }
  bool CreateSceneResources() {
    constexpr const char *source = R"(
      #include <metal_stdlib>
      using namespace metal;
      struct Input {
        float3 position [[attribute(0)]]; float3 normal [[attribute(1)]]; float2 uv [[attribute(2)]];
        float4 model0 [[attribute(3)]]; float4 model1 [[attribute(4)]]; float4 model2 [[attribute(5)]];
        float4 normal0 [[attribute(6)]]; float4 normal1 [[attribute(7)]]; float4 normal2 [[attribute(8)]];
        float4 color [[attribute(9)]];
      };
      struct Scene { float4 rows[4]; float4 direction; float4 light; float4 color; };
      struct Output { float4 position [[position]]; float3 illumination; float2 uv; };
      float3 safeNormal(float3 value) {
        float magnitude = max(max(abs(value.x), abs(value.y)), abs(value.z));
        return magnitude > 0.0 ? normalize(value / magnitude) : float3(0);
      }
      vertex Output sceneVertex(Input input [[stage_in]], constant Scene &scene [[buffer(2)]]) {
        float4 local = float4(input.position, 1.0);
        float4 p = float4(dot(input.model0, local), dot(input.model1, local), dot(input.model2, local), 1.0);
        Output output;
        // Explicit row dot products preserve the public row-major matrix; Metal's Y axis matches DX12.
        output.position = float4(dot(scene.rows[0], p), dot(scene.rows[1], p), dot(scene.rows[2], p), dot(scene.rows[3], p));
        float3 localNormal = safeNormal(input.normal);
        float3 n = float3(dot(input.normal0.xyz, localNormal), dot(input.normal1.xyz, localNormal), dot(input.normal2.xyz, localNormal));
        float diffuse = max(dot(safeNormal(n), safeNormal(-scene.direction.xyz)), 0.0);
        output.illumination = scene.color.rgb * input.color.rgb * (float3(0.18) + scene.light.rgb * diffuse * 0.82);
        output.uv = input.uv; return output;
      }
      fragment float4 sceneFragment(Output input [[stage_in]], texture2d<float> image [[texture(0)]], sampler imageSampler [[sampler(0)]]) {
        return float4(input.illumination, 1.0) * image.sample(imageSampler, input.uv);
      }
    )";
    NSError *error = nil;
    id<MTLLibrary> library = [device_ newLibraryWithSource:[NSString stringWithUTF8String:source]
                                                   options:nil
                                                     error:&error];
    if (!library)
      return false;
    auto *pipeline = [MTLRenderPipelineDescriptor new];
    pipeline.vertexFunction = [library newFunctionWithName:@"sceneVertex"];
    pipeline.fragmentFunction = [library newFunctionWithName:@"sceneFragment"];
    pipeline.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
    pipeline.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
    auto *vertices = [MTLVertexDescriptor vertexDescriptor];
    const MTLVertexFormat formats[]{
        MTLVertexFormatFloat3, MTLVertexFormatFloat3, MTLVertexFormatFloat2, MTLVertexFormatFloat4,
        MTLVertexFormatFloat4, MTLVertexFormatFloat4, MTLVertexFormatFloat4, MTLVertexFormatFloat4,
        MTLVertexFormatFloat4, MTLVertexFormatFloat4};
    const NSUInteger offsets[]{offsetof(SceneVertex, position),
                               offsetof(SceneVertex, normal),
                               offsetof(SceneVertex, uv),
                               offsetof(SceneInstanceUpload, model),
                               offsetof(SceneInstanceUpload, model) + 16,
                               offsetof(SceneInstanceUpload, model) + 32,
                               offsetof(SceneInstanceUpload, normal),
                               offsetof(SceneInstanceUpload, normal) + 16,
                               offsetof(SceneInstanceUpload, normal) + 32,
                               offsetof(SceneInstanceUpload, color)};
    for (NSUInteger i = 0; i < 10; ++i) {
      vertices.attributes[i].format = formats[i];
      vertices.attributes[i].offset = offsets[i];
      vertices.attributes[i].bufferIndex = i < 3 ? 0 : 1;
    }
    vertices.layouts[0].stride = sizeof(SceneVertex);
    vertices.layouts[1].stride = sizeof(SceneInstanceUpload);
    vertices.layouts[1].stepFunction = MTLVertexStepFunctionPerInstance;
    vertices.layouts[1].stepRate = 1;
    pipeline.vertexDescriptor = vertices;
    scenePipeline_ = [device_ newRenderPipelineStateWithDescriptor:pipeline error:&error];
    auto *depth = [MTLDepthStencilDescriptor new];
    depth.depthCompareFunction = MTLCompareFunctionLessEqual;
    depth.depthWriteEnabled = YES;
    depthState_ = [device_ newDepthStencilStateWithDescriptor:depth];
    depth.depthWriteEnabled = NO;
    blendDepthState_ = [device_ newDepthStencilStateWithDescriptor:depth];
    if (!scenePipeline_ || !depthState_ || !blendDepthState_)
      return false;
    id<MTLLibrary> pbrVertex =
        [device_ newLibraryWithSource:[NSString stringWithUTF8String:scene_pbr_metal_vert]
                              options:nil
                                error:&error];
    id<MTLLibrary> pbrFragment =
        [device_ newLibraryWithSource:[NSString stringWithUTF8String:scene_pbr_metal_frag]
                              options:nil
                                error:&error];
    if (!pbrVertex || !pbrFragment)
      return false;
    pipeline.vertexFunction = [pbrVertex newFunctionWithName:@"pbrVertexMain"];
    pipeline.fragmentFunction = [pbrFragment newFunctionWithName:@"pbrFragmentMain"];
    auto *pbrVertices = [MTLVertexDescriptor vertexDescriptor];
    for (NSUInteger i = 0; i < 10; ++i) {
      pbrVertices.attributes[i].format = formats[i];
      pbrVertices.attributes[i].offset = offsets[i];
      pbrVertices.attributes[i].bufferIndex = i < 3 ? 2 : 3;
    }
    pbrVertices.attributes[10].format = MTLVertexFormatFloat4;
    pbrVertices.attributes[10].offset = offsetof(SceneVertex, tangent);
    pbrVertices.attributes[10].bufferIndex = 2;
    pbrVertices.layouts[2].stride = sizeof(SceneVertex);
    pbrVertices.layouts[3].stride = sizeof(SceneInstanceUpload);
    pbrVertices.layouts[3].stepFunction = MTLVertexStepFunctionPerInstance;
    pbrVertices.layouts[3].stepRate = 1;
    pipeline.vertexDescriptor = pbrVertices;
    scenePbrPipeline_ = [device_ newRenderPipelineStateWithDescriptor:pipeline error:&error];
    if (!scenePbrPipeline_)
      return false;
    auto shadowFragment =
        [device_ newLibraryWithSource:[NSString stringWithUTF8String:scene_pbr_metal_shadow_frag]
                              options:nil
                                error:&error];
    if (!shadowFragment)
      return false;
    pipeline.fragmentFunction = [shadowFragment newFunctionWithName:@"shadowFragmentMain"];
    pipeline.colorAttachments[0].pixelFormat = MTLPixelFormatR32Float;
    shadowPipeline_ = [device_ newRenderPipelineStateWithDescriptor:pipeline error:&error];
    if (!shadowPipeline_)
      return false;
    pipeline.fragmentFunction = [pbrFragment newFunctionWithName:@"pbrFragmentMain"];
    pipeline.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA16Float;
    sceneHdrPipeline_ = [device_ newRenderPipelineStateWithDescriptor:pipeline error:&error];
    auto *blend = pipeline.colorAttachments[0];
    blend.blendingEnabled = YES;
    blend.sourceRGBBlendFactor = MTLBlendFactorOne;
    blend.destinationRGBBlendFactor = MTLBlendFactorBlendColor;
    blend.rgbBlendOperation = MTLBlendOperationAdd;
    blend.sourceAlphaBlendFactor = MTLBlendFactorOne;
    blend.destinationAlphaBlendFactor = MTLBlendFactorOne;
    blend.alphaBlendOperation = MTLBlendOperationMin;
    sceneHdrBlendPipeline_ = [device_ newRenderPipelineStateWithDescriptor:pipeline error:&error];
    blend.blendingEnabled = NO;
    auto toneVertex =
        [device_ newLibraryWithSource:[NSString stringWithUTF8String:scene_tonemap_metal_vert]
                              options:nil
                                error:&error];
    auto toneFragment =
        [device_ newLibraryWithSource:[NSString stringWithUTF8String:scene_tonemap_metal_frag]
                              options:nil
                                error:&error];
    if (!toneVertex || !toneFragment)
      return false;
    pipeline.vertexFunction = [toneVertex newFunctionWithName:@"toneVertexMain"];
    pipeline.fragmentFunction = [toneFragment newFunctionWithName:@"toneFragmentMain"];
    auto *toneDescriptor = [MTLVertexDescriptor vertexDescriptor];
    toneDescriptor.attributes[0].format = toneDescriptor.attributes[1].format =
        MTLVertexFormatFloat2;
    toneDescriptor.attributes[0].bufferIndex = toneDescriptor.attributes[1].bufferIndex = 0;
    toneDescriptor.attributes[1].offset = 2 * sizeof(float);
    toneDescriptor.layouts[0].stride = 4 * sizeof(float);
    pipeline.vertexDescriptor = toneDescriptor;
    pipeline.depthAttachmentPixelFormat = MTLPixelFormatInvalid;
    pipeline.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
    tonePipeline_ = [device_ newRenderPipelineStateWithDescriptor:pipeline error:&error];
    return sceneHdrPipeline_ != nil && sceneHdrBlendPipeline_ != nil && tonePipeline_ != nil;
  }
  bool CreateUiResources() {
    std::string source = R"(
      #include <metal_stdlib>
      using namespace metal;
      struct Input { float2 position [[attribute(0)]]; float2 uv [[attribute(1)]]; float4 color [[attribute(2)]]; };
      struct Output { float4 position [[position]]; float2 uv; float4 color; };
      vertex Output uiVertex(Input input [[stage_in]], constant float4 &transform [[buffer(1)]]) {
        Output output; output.position = float4(input.position * transform.xy + transform.zw, 0.0, 1.0); output.uv = input.uv; output.color = input.color; return output;
      }
      struct SpriteInput { float2 origin [[attribute(0)]]; float2 axisX [[attribute(1)]]; float2 axisY [[attribute(2)]]; float4 uv [[attribute(3)]]; float4 color [[attribute(4)]]; };
      vertex Output spriteVertex(SpriteInput input [[stage_in]], uint id [[vertex_id]], constant float4 &transform [[buffer(1)]]) {
        const float2 corners[6] = {float2(0,0),float2(1,0),float2(1,1),float2(0,0),float2(1,1),float2(0,1)};
        float2 corner = corners[id]; Output output;
        output.position = float4((input.origin + input.axisX * corner.x + input.axisY * corner.y) * transform.xy + transform.zw, 0, 1);
        output.uv = mix(input.uv.xy,input.uv.zw,corner); output.color = input.color; return output;
      }
      fragment float4 uiFragment(Output input [[stage_in]], texture2d<float> image [[texture(0)]], sampler imageSampler [[sampler(0)]], constant float4 &sampleBounds [[buffer(3)]], constant SpriteMaskUniform &maskData [[buffer(2)]], array<texture2d<float>, 8> spriteMaskTextures [[texture(8)]], sampler spriteMaskLinear [[sampler(4)]], sampler spriteMaskNearest [[sampler(5)]]) { float4 color = input.color * image.sample(imageSampler, clamp(input.uv, sampleBounds.xy, sampleBounds.zw)); color.a *= spriteMaskCoverage(input.position.xy, maskData, spriteMaskTextures, spriteMaskLinear, spriteMaskNearest); return color; }
    )";
    const auto maskInsertion =
        source.find("using namespace metal;") + std::strlen("using namespace metal;");
    source.insert(maskInsertion, std::string("\n") + sprite_mask_metal);
    NSError *error = nil;
    id<MTLLibrary> library =
        [device_ newLibraryWithSource:[NSString stringWithUTF8String:source.c_str()]
                              options:nil
                                error:&error];
    if (!library)
      return false;
    MTLRenderPipelineDescriptor *pipeline = [MTLRenderPipelineDescriptor new];
    pipeline.vertexFunction = [library newFunctionWithName:@"uiVertex"];
    pipeline.fragmentFunction = [library newFunctionWithName:@"uiFragment"];
    pipeline.colorAttachments[0].pixelFormat = layer_.pixelFormat;
    pipeline.colorAttachments[0].blendingEnabled = YES;
    pipeline.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
    pipeline.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
    pipeline.colorAttachments[0].sourceAlphaBlendFactor = MTLBlendFactorOne;
    pipeline.colorAttachments[0].destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
    MTLVertexDescriptor *vertices = [MTLVertexDescriptor vertexDescriptor];
    vertices.attributes[0].format = MTLVertexFormatFloat2;
    vertices.attributes[0].offset = offsetof(UiVertex, position);
    vertices.attributes[0].bufferIndex = 0;
    vertices.attributes[1].format = MTLVertexFormatFloat2;
    vertices.attributes[1].offset = offsetof(UiVertex, uv);
    vertices.attributes[1].bufferIndex = 0;
    vertices.attributes[2].format = MTLVertexFormatUChar4Normalized;
    vertices.attributes[2].offset = offsetof(UiVertex, color);
    vertices.attributes[2].bufferIndex = 0;
    vertices.layouts[0].stride = sizeof(UiVertex);
    pipeline.vertexDescriptor = vertices;
    uiPipeline_ = [device_ newRenderPipelineStateWithDescriptor:pipeline error:&error];
    pipeline.vertexFunction = [library newFunctionWithName:@"spriteVertex"];
    MTLVertexDescriptor *instanceDescriptor = [MTLVertexDescriptor vertexDescriptor];
    const NSUInteger offsets[] = {
        offsetof(SpriteGpuInstance, origin), offsetof(SpriteGpuInstance, axisX),
        offsetof(SpriteGpuInstance, axisY), offsetof(SpriteGpuInstance, uv),
        offsetof(SpriteGpuInstance, color)};
    for (NSUInteger i = 0; i < 5; ++i) {
      instanceDescriptor.attributes[i].format =
          i < 3 ? MTLVertexFormatFloat2
                : (i == 3 ? MTLVertexFormatFloat4 : MTLVertexFormatUChar4Normalized);
      instanceDescriptor.attributes[i].offset = offsets[i];
      instanceDescriptor.attributes[i].bufferIndex = 0;
    }
    instanceDescriptor.layouts[0].stride = sizeof(SpriteGpuInstance);
    instanceDescriptor.layouts[0].stepFunction = MTLVertexStepFunctionPerInstance;
    instanceDescriptor.layouts[0].stepRate = 1;
    pipeline.vertexDescriptor = instanceDescriptor;
    spritePipeline_ = [device_ newRenderPipelineStateWithDescriptor:pipeline error:&error];
    if (!spritePipeline_)
      return false;
    MTLSamplerDescriptor *sampler = [MTLSamplerDescriptor new];
    sampler.minFilter = MTLSamplerMinMagFilterLinear;
    sampler.magFilter = MTLSamplerMinMagFilterLinear;
    sampler.sAddressMode = MTLSamplerAddressModeClampToEdge;
    sampler.tAddressMode = MTLSamplerAddressModeClampToEdge;
    sampler.mipFilter = MTLSamplerMipFilterLinear;
    sampler.lodMaxClamp = 12;
    uiSampler_ = [device_ newSamplerStateWithDescriptor:sampler];
    sampler.minFilter = sampler.magFilter = MTLSamplerMinMagFilterNearest;
    sampler.mipFilter = MTLSamplerMipFilterNearest;
    uiNearestSampler_ = [device_ newSamplerStateWithDescriptor:sampler];
    sampler.minFilter = sampler.magFilter = MTLSamplerMinMagFilterLinear;
    sampler.sAddressMode = MTLSamplerAddressModeRepeat;
    sampler.mipFilter = MTLSamplerMipFilterLinear;
    sampler.lodMaxClamp = 8;
    environmentSampler_ = [device_ newSamplerStateWithDescriptor:sampler];
    sampler.minFilter = sampler.magFilter = MTLSamplerMinMagFilterNearest;
    sampler.mipFilter = MTLSamplerMipFilterNearest;
    sampler.sAddressMode = sampler.tAddressMode = sampler.rAddressMode =
        MTLSamplerAddressModeClampToBorderColor;
    sampler.borderColor = MTLSamplerBorderColorOpaqueWhite;
    shadowSampler_ = [device_ newSamplerStateWithDescriptor:sampler];
    return uiPipeline_ != nil && uiNearestSampler_ != nil && uiSampler_ != nil &&
           environmentSampler_ != nil && shadowSampler_ != nil;
  }
#include "SpriteMaskMetal.inl"
  // The frame command buffer retains both resources until completion. Record before
  // the render encoder so first use is ordered without a CPU completion wait.
  id<MTLTexture> StageAtlas(UiTextureUpload upload) {
    const auto levels = upload.ValidLevels();
    if (!commands_ || !levels || upload.width > 4096 || upload.height > 4096)
      return nil;
    MTLPixelFormat format = MTLPixelFormatRGBA8Unorm;
    std::vector<std::byte> decoded;
    if (upload.blockBytes) {
      if (@available(macOS 11.0, iOS 16.4, tvOS 16.4, *)) {
        if (device_.supportsBCTextureCompression)
          format = upload.blockBytes == 8 ? MTLPixelFormatBC1_RGBA : MTLPixelFormatBC3_RGBA;
      }
      if (format == MTLPixelFormatRGBA8Unorm)
        detail::ExpandAtlas(upload, decoded);
    }
    auto *descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
                                                                          width:upload.width
                                                                         height:upload.height
                                                                      mipmapped:levels > 1];
    descriptor.usage = MTLTextureUsageShaderRead;
    descriptor.mipmapLevelCount = levels;
    return StageTexture(upload, descriptor, levels, detail::TextureKey::Sprite, true);
  }
  id<MTLTexture> StageTexture(const UiTextureUpload &upload, MTLTextureDescriptor *descriptor,
                              unsigned levels, detail::TextureKey::Domain domain,
                              bool allowDedicated) {
    if (!commands_ || !levels || levels > 32)
      return nil;
    descriptor.storageMode = MTLStorageModePrivate;
    id<MTLTexture> texture = PlacedTexture(descriptor, {upload.textureId, domain});
    if (!texture && allowDedicated)
      texture = NewTexture(descriptor);
    if (!texture)
      return nil;
    struct Region {
      unsigned w, h, rows;
      NSUInteger pitch, stride, offset;
    };
    std::array<Region, 32> regions{};
    NSUInteger total{};
    auto w = upload.width, h = upload.height;
    for (unsigned i = 0; i < levels; ++i) {
      const auto rows = upload.blockBytes ? (h + 3) / 4 : h;
      const auto pitch = domain == detail::TextureKey::Linear
                             ? std::size_t(w) * 8
                             : detail::AtlasLevelBytes(w, h, upload.blockBytes) / rows;
      const auto stride = (pitch + 255) & ~NSUInteger(255);
      regions[i] = {w, h, rows, pitch, stride, total};
      total += stride * rows;
      w = w > 1 ? w / 2 : 1;
      h = h > 1 ? h / 2 : 1;
    }
    id<MTLBuffer> staging = NewBuffer(total, MTLResourceStorageModeShared);
    if (!staging)
      return nil;
    id<MTLCommandBuffer> batch = nil;
    id<MTLSharedEvent> event = nil;
    if (@available(macOS 10.14, iOS 12.0, *)) {
      if (copyQueue_)
        event = [device_ newSharedEvent];
      if (event)
        batch = [copyQueue_ commandBuffer];
    }
    id<MTLBlitCommandEncoder> transfer = [(batch ? batch : commands_) blitCommandEncoder];
    if (!transfer)
      return nil;
    auto *input = upload.pixels.data();
    for (unsigned i = 0; i < levels; ++i) {
      const auto &region = regions[i];
      for (unsigned row = 0; row < region.rows; ++row) {
        std::memcpy(static_cast<std::byte *>(staging.contents) + region.offset +
                        row * region.stride,
                    input, region.pitch);
        input += region.pitch;
      }
      [transfer copyFromBuffer:staging
                  sourceOffset:region.offset
             sourceBytesPerRow:region.stride
           sourceBytesPerImage:region.stride * region.rows
                    sourceSize:MTLSizeMake(region.w, region.h, 1)
                     toTexture:texture
              destinationSlice:0
              destinationLevel:i
             destinationOrigin:MTLOriginMake(0, 0, 0)];
    }
    [transfer endEncoding];
    if (@available(macOS 10.14, iOS 12.0, *)) {
      if (batch) {
        SignalAuxiliary(batch, event);
        if (gpuTimingEnabled_) {
          auto &copies = copyTimes_[frame_];
          if (copies.count < copies.buffers.size())
            copies.buffers[copies.count] = batch;
          ++copies.count;
        }
        lastCopy_ = batch;
        [batch commit];
        [commands_ encodeWaitForEvent:event value:1];
      }
    }
    return texture;
  }
  bool UploadUiTexture(const UiTextureUpload &upload, bool replaceSparse = false) {
    if (!ValidTexture(upload))
      return false;
    const auto previousMetadata = uiTextureMetadata_.find(upload.textureId);
    if (!replaceSparse && previousMetadata != uiTextureMetadata_.end() &&
        previousMetadata->second.immutable)
      return upload.immutable && previousMetadata->second.width == upload.width &&
             previousMetadata->second.height == upload.height &&
             previousMetadata->second.nearest == upload.nearest;
    const bool atlas = upload.immutable && (upload.textureId >> 62) == 1;
    id<MTLTexture> texture =
        (atlas || upload.blockBytes) ? StageAtlas(upload) : CreateTexture(upload);
    if (!texture)
      return false;
    if (const auto previous = uiTextures_.find(upload.textureId); previous != uiTextures_.end())
      retiredTextures_[frame_].push_back(previous->second);
    uiTextures_[upload.textureId] = texture;
    uiTextureMetadata_[upload.textureId] = {upload.width, upload.height, upload.nearest,
                                            upload.immutable};
    ++diagnostics_.nativeUiTextureUploads;
    return true;
  }
  std::thread::id thread_;
  std::uint32_t width_{}, height_{};
  bool gpuTimingEnabled_{};
  bool tracing_{};
  detail::NativeSubmissionCounters<kFrames> submissionCounters_;
  detail::CompletedGpuSlots<kFrames> completedGpuSlots_;
  std::uint64_t captureId_{};
  bool srgbUiOutput_{};
  std::mutex extentMutex_;
  std::uint32_t pendingWidth_{}, pendingHeight_{};
  bool dirty_{};
  bool valid_{}, destroyed_{};
  bool uiRendered_{}, sceneDrawn_{}, sceneOffscreen_{}, sceneComposited_{};
  std::size_t frames_ = kFrames;
  std::size_t lastSubmittedSlot_{};
  std::size_t frame_{};
  id<MTLDevice> device_ = nil;
  id<MTLCommandQueue> queue_ = nil, copyQueue_ = nil, computeQueue_ = nil;
  id<MTLCommandBuffer> computeCommands_ = nil, lastCompute_ = nil;
  id computeReady_ = nil;
  std::array<id<MTLCommandBuffer>, kFrames> computeTimes_{};
  detail::ComputeWindow computeWindow_;
  detail::CopyWindow copyWindow_;
  id<MTLCommandBuffer> lastCopy_ = nil;
  std::shared_ptr<std::atomic<bool>> queueFailed_ = std::make_shared<std::atomic<bool>>(false);
  id<MTLCommandBuffer> commands_ = nil;
  id<MTLRenderPipelineState> uiPipeline_ = nil;
  id<MTLRenderPipelineState> spritePipeline_ = nil;
  id<MTLSamplerState> uiSampler_ = nil;
  id<MTLSamplerState> uiNearestSampler_ = nil;
  struct UiTextureMetadata {
    std::uint32_t width{}, height{};
    bool nearest{}, immutable{};
    id<MTLTexture> sparseParent = nil;
  };
  std::unordered_map<std::uint64_t, UiTextureMetadata> uiTextureMetadata_;
  id<MTLSamplerState> environmentSampler_ = nil, shadowSampler_ = nil;
  id<MTLRenderPipelineState> shadowPipeline_ = nil;
  std::array<id<MTLTexture>, kFrames> shadowColors_{}, shadowDepths_{};
  bool skinAttempted_{};
  id<MTLComputePipelineState> skinPipeline_ = nil;
  id<MTLRenderPipelineState> scenePipeline_ = nil;
  id<MTLRenderPipelineState> sceneHdrBlendPipeline_ = nil;
  id<MTLRenderPipelineState> scenePbrPipeline_ = nil;
  id<MTLRenderPipelineState> sceneHdrPipeline_ = nil, tonePipeline_ = nil;
  bool sceneHdr_{};
  float sceneExposure_ = 1.0F;
  SceneBloom sceneBloom_{0, 1, 12};
  SceneColorGrade sceneColorGrade_{};
  SceneDepthOfField sceneDepthOfField_{10, 0, 12};
  SceneScreenSpaceOcclusion sceneOcclusion_{0};
  bool sceneAntiAliasing_ = false;
#if defined(NEXORA_METAL_SCENE_TESTING)
  id<MTLTexture> compositedTesting_ = nil;
#endif
  id<MTLDepthStencilState> depthState_ = nil, blendDepthState_ = nil;
  struct SceneUploadSlot final {
    id<MTLBuffer> allocation = nil;
    detail::SceneGeometryUploadKey geometry;
    std::size_t capacity{};
  };
  std::array<std::array<SceneUploadSlot, detail::SceneViewAdmission::kMaximumViews>, kFrames>
      sceneUploads_{};
  SceneUploadSlot &ActiveSceneUpload() noexcept { return sceneUploads_[frame_][sceneViewSlot_]; }
  const SceneUploadSlot &ActiveSceneUpload() const noexcept {
    return sceneUploads_[frame_][sceneViewSlot_];
  }
  detail::SceneViewAdmission sceneViews_;
  detail::SceneUiComposition sceneUi_;
  std::size_t sceneViewSlot_{};
  std::array<id<MTLTexture>, kFrames> sceneDepths_{};
  std::array<id<MTLTexture>, kFrames> sceneColors_{}, secondarySceneColors_{}, refractionColors_{},
      reflectionColors_{};
  std::unordered_map<std::uint64_t, id<MTLTexture>> sceneTextures_;
  std::unordered_map<std::uint64_t, id<MTLTexture>> sceneSrgbTextures_;
  std::unordered_map<std::uint64_t, id<MTLTexture>> sceneLinearTextures_;
  struct CopyTimes {
    std::array<id<MTLCommandBuffer>, detail::CopyBatchTiming::Limit> buffers{};
    std::array<bool, detail::CopyBatchTiming::Limit> waits{};
    id<MTLCommandBuffer> reader = nil;
    std::size_t count{};
  };
  std::array<CopyTimes, kFrames> copyTimes_{};
  std::array<bool, kFrames> skinTimed_{};
  struct RenderCounters {
    id<MTLCounterSampleBuffer> buffer = nil, cycles = nil;
    bool tried{}, recorded{};
  };
  struct FeedbackSlot {
    id<MTLBuffer> buffer = nil;
    detail::SparseAtlasCache::Feedback tag{};
  };
  std::array<FeedbackSlot, kFrames> feedback_{};
  std::array<RenderCounters, kFrames> renderCounters_{};
  std::array<TwoDLinearFrame, kFrames> skinQueries_{};
  std::array<id<MTLCommandBuffer>, kFrames> inflight_{};
  std::array<id<MTLBuffer>, kFrames> uiUploads_{};
  std::array<std::size_t, kFrames> uiCapacity_{};
  std::array<std::vector<id<MTLTexture>>, kFrames> retiredTextures_;
  std::unordered_map<std::uint64_t, id<MTLTexture>> uiTextures_;
  CAMetalLayer *layer_ = nil;
  id<CAMetalDrawable> drawable_ = nil;
  SurfaceDiagnostics diagnostics_{};
  detail::MeshPages<MetalMeshAllocation> meshResidency_;
  detail::MeshResidencyBindings meshBindings_{};
  std::uint64_t timingSequence_{};
  std::array<std::uint64_t, kFrames> timingSequences_{};
};
} // namespace
std::unique_ptr<ISurface> CreateMetalSurface(const SurfaceDescriptor &descriptor,
                                             Window::IWindowSystem &windows) {
  return std::make_unique<MetalSurface>(descriptor, windows);
}
} // namespace Nexora::Presentation
