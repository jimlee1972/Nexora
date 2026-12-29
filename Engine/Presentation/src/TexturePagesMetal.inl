// Included inside MetalSurface. Attaching the placement to the native
// resource protects it through all retained blits, draws and texture views.
struct TextureHeap {
  detail::SurfaceMemory::Lease charge;
  id<MTLHeap> heap = nil;
};
using Pages = detail::TexturePages<TextureHeap>;
Pages texturePages_;
id<MTLTexture> PlacedTexture(MTLTextureDescriptor *desc, detail::TextureKey key) {
  if (!gpuMemory_.Enabled())
    return nil;
  if (@available(macOS 10.15, iOS 13.0, *)) {
    const auto requirements = [device_ heapTextureSizeAndAlignWithDescriptor:desc];
    auto slice =
        texturePages_.Allocate(key, 0, requirements.size, requirements.align, gpuMemory_.Usage(),
                               [&](TextureHeap &page, NSUInteger capacity) -> std::uint64_t {
                                 MTLHeapDescriptor *heap = [[MTLHeapDescriptor alloc] init];
                                 heap.storageMode = MTLStorageModePrivate;
                                 heap.type = MTLHeapTypePlacement;
                                 heap.hazardTrackingMode = MTLHazardTrackingModeTracked;
                                 heap.size = capacity;
                                 if (!gpuMemory_.Reserve(capacity, page.charge))
                                   return 0;
                                 page.heap = [device_ newHeapWithDescriptor:heap];
                                 return page.heap ? page.charge->id : 0;
                               });
    if (slice)
      return Attach([slice->page->backing.heap newTextureWithDescriptor:desc offset:slice->offset],
                    slice);
  }
  return nil;
}
auto &TextureMap(detail::TextureKey key) {
  return key.domain == detail::TextureKey::Sprite   ? uiTextures_
         : key.domain == detail::TextureKey::Linear ? sceneLinearTextures_
                                                    : sceneTextures_;
}
bool CurrentTexture(const Pages::Slice &slice) {
  auto &textures = TextureMap(slice->key);
  auto pos = textures.find(slice->key.id);
  if (pos == textures.end())
    return false;
  NexoraSurfaceCharge *owner = objc_getAssociatedObject(pos->second, ChargeKey());
  return owner && owner->lease.get() == slice.get();
}
void CompactTextures(Pages::Clock::duration meshTime) {
  if (@available(macOS 10.15, iOS 13.0, *)) {
    texturePages_.BeginFrame(
        meshTime, [&](const auto &slice) { return CurrentTexture(slice); },
        [&](const auto &source, const auto &destination) {
          auto &live = TextureMap(source->key).at(source->key.id);
          const bool scene = source->key.domain == detail::TextureKey::Scene;
          if (scene && !sceneSrgbTextures_.contains(source->key.id))
            return false;
          auto *desc =
              [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:live.pixelFormat
                                                                 width:live.width
                                                                height:live.height
                                                             mipmapped:live.mipmapLevelCount > 1];
          desc.mipmapLevelCount = live.mipmapLevelCount;
          desc.storageMode = MTLStorageModePrivate;
          desc.usage = MTLTextureUsageShaderRead | (scene ? MTLTextureUsagePixelFormatView : 0);
          const auto required = [device_ heapTextureSizeAndAlignWithDescriptor:desc];
          if (!required.align || destination->offset % required.align ||
              required.size > destination->bytes)
            return false;
          auto next =
              Attach([destination->page->backing.heap newTextureWithDescriptor:desc
                                                                        offset:destination->offset],
                     destination);
          if (!next)
            return false;
          id<MTLTexture> srgb = nil;
          if (scene) {
            srgb = [next newTextureViewWithPixelFormat:MTLPixelFormatRGBA8Unorm_sRGB];
            if (!srgb)
              return false;
          }
          auto blit = [commands_ blitCommandEncoder];
          if (!blit)
            return false;
          auto width = live.width, height = live.height;
          for (NSUInteger level = 0; level < live.mipmapLevelCount; ++level) {
            [blit copyFromTexture:live
                      sourceSlice:0
                      sourceLevel:level
                     sourceOrigin:MTLOriginMake(0, 0, 0)
                       sourceSize:MTLSizeMake(width, height, 1)
                        toTexture:next
                 destinationSlice:0
                 destinationLevel:level
                destinationOrigin:MTLOriginMake(0, 0, 0)];
            width = width > 1 ? width / 2 : 1;
            height = height > 1 ? height / 2 : 1;
          }
          [blit endEncoding];
          if (scene)
            sceneSrgbTextures_.at(source->key.id) = srgb;
          live = next;
          return true;
        });
  }
}
