// Included in MetalSurface. Shared events order sparse heap changes after
// prior fragment reads, including when the blit runs on the copy queue.
detail::SparseAtlasCache sparseAtlases_;
id sparseRead_ = nil;
std::uint64_t lastSparseRead_{};
void RecordSparseFeedback() API_AVAILABLE(macos(11.0), ios(13.0), tvos(13.0)) {
  auto tag = sparseAtlases_.NextFeedback(diagnostics_.acquiredFrames);
  auto it = uiTextureMetadata_.find(tag.id);
  if (it == uiTextureMetadata_.end() || !it->second.sparseParent || tag.columns * tag.rows > 4096)
    return;
  auto &slot = feedback_[frame_];
  if (!slot.buffer)
    slot.buffer = NewBuffer(4096 * sizeof(unsigned), MTLResourceStorageModeShared);
  if (!slot.buffer)
    return;
  auto blit = [commands_ blitCommandEncoder];
  if (!blit)
    return;
  if ([(id)blit respondsToSelector:@selector
                (getTextureAccessCounters:
                                   region:mipLevel:slice:resetCounters:countersBuffer
                                         :countersBufferOffset:)]) {
    [blit getTextureAccessCounters:it->second.sparseParent
                            region:MTLRegionMake2D(0, 0, tag.columns, tag.rows)
                          mipLevel:tag.level
                             slice:0
                     resetCounters:true
                    countersBuffer:slot.buffer
              countersBufferOffset:0];
    slot.tag = tag;
  }
  [blit endEncoding];
}
bool PrepareSparseAtlases(const TwoDLinearDrawData &draw) {
  return sparseAtlases_.Prepare(
      draw, diagnostics_.acquiredFrames, uiTextures_,
      [&](auto &atlas) {
        if (@available(macOS 11.0, iOS 13.0, tvOS 13.0, *))
          return CreateSparseAtlas(atlas, draw);
        return false;
      },
      [&](auto &atlas) {
        if (@available(macOS 11.0, iOS 13.0, tvOS 13.0, *)) {
          if (atlas.GrowthBytes()) {
            auto replacement = atlas.Replacement(draw);
            if (replacement.patches.empty() || !CreateSparseAtlas(replacement, draw))
              return false;
            replacement.pixels = std::move(atlas.pixels);
            atlas = std::move(replacement);
            return true;
          }
          return CopySparseAtlas(atlas, uiTextureMetadata_.at(atlas.source.textureId).sparseParent);
        }
        return false;
      },
      [&](auto source) { return UploadUiTexture(source, true); });
}

bool CreateSparseAtlas(detail::SparseAtlas &atlas, const TwoDLinearDrawData &draw)
    API_AVAILABLE(macos(11.0), ios(13.0), tvos(13.0)) {
  const auto &item = atlas.source;
  auto format = MTLPixelFormatRGBA8Unorm;
  if (item.blockBytes) {
    if (@available(macOS 11.0, iOS 16.4, tvOS 16.4, *)) {
      if (!device_.supportsBCTextureCompression)
        return false;
      format = item.blockBytes == 8 ? MTLPixelFormatBC1_RGBA : MTLPixelFormatBC3_RGBA;
    } else
      return false;
  }
  const auto tile =
      [device_ sparseTileSizeWithTextureType:MTLTextureType2D pixelFormat:format sampleCount:1];
  const auto page = device_.sparseTileSizeInBytes;
  if (!page || !tile.width || !tile.height || tile.width > 65536 || tile.height > 65536)
    return false;
  MTLTextureDescriptor *desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
                                                                                  width:item.width
                                                                                 height:item.height
                                                                              mipmapped:YES];
  desc.usage = MTLTextureUsageShaderRead | MTLTextureUsagePixelFormatView;
  desc.storageMode = MTLStorageModePrivate;
  MTLHeapDescriptor *heap = [[MTLHeapDescriptor alloc] init];
  heap.type = MTLHeapTypeSparse;
  heap.storageMode = MTLStorageModePrivate;
  heap.hazardTrackingMode = MTLHazardTrackingModeTracked;
  heap.size = page;
  const auto levels = item.ValidLevels();
  const auto charge = std::make_shared<TextureHeap>();
  const auto layoutBytes = [&]() -> NSUInteger {
    detail::SurfaceMemory::Lease probeCharge;
    if (!gpuMemory_.Reserve(page, probeCharge))
      return 0;
    auto probe = [device_ newHeapWithDescriptor:heap];
    auto layout = [probe newTextureWithDescriptor:desc];
    if (!layout || !layout.firstMipmapInTail)
      return 0;
    if (!atlas.replacement &&
        !atlas.Begin(
            draw, static_cast<unsigned>(tile.width), static_cast<unsigned>(tile.height),
            static_cast<unsigned>((std::min)(NSUInteger(levels), layout.firstMipmapInTail))))
      return 0;
    if (atlas.tiledLevels > layout.firstMipmapInTail)
      return 0;
    auto bytes = page * atlas.pages.capacity;
    for (unsigned level = atlas.tiledLevels; level < levels && level < layout.firstMipmapInTail;
         ++level) {
      const auto w = std::max(1U, item.width >> level), h = std::max(1U, item.height >> level);
      bytes += page * ((w + tile.width - 1) / tile.width) * ((h + tile.height - 1) / tile.height);
    }
    if (layout.firstMipmapInTail < levels)
      bytes += (layout.tailSizeInBytes + page - 1) / page * page;
    return bytes;
  };
  atlas.pageBytes = page;
  atlas.backingBytes = layoutBytes();
  if (!atlas.backingBytes || atlas.backingBytes >= item.pixels.size() ||
      !gpuMemory_.Reserve(atlas.backingBytes, charge->charge))
    return false;
  heap.size = atlas.backingBytes;
  charge->heap = [device_ newHeapWithDescriptor:heap];
  auto parent = Attach([charge->heap newTextureWithDescriptor:desc], charge);
  auto view = [parent newTextureViewWithPixelFormat:format
                                        textureType:MTLTextureType2D
                                             levels:NSMakeRange(0, levels)
                                             slices:NSMakeRange(0, 1)];
  if (!view)
    return false;
  if (atlas.replacement) {
    auto &old = uiTextures_.at(item.textureId);
    auto &metadata = uiTextureMetadata_.at(item.textureId);
    retiredTextures_[frame_].reserve(retiredTextures_[frame_].size() + 1);
    if (!metadata.sparseParent || !CopySparseAtlas(atlas, parent, metadata.sparseParent))
      return false;
    retiredTextures_[frame_].push_back(old);
    old = view;
    metadata.sparseParent = parent;
    ++diagnostics_.nativeUiTextureUploads;
    return true;
  }
  auto [slot, inserted] = uiTextures_.try_emplace(item.textureId, nil);
  if (!inserted)
    return false;
  try {
    auto [meta, created] = uiTextureMetadata_.try_emplace(item.textureId);
    if (!created || !CopySparseAtlas(atlas, parent)) {
      uiTextures_.erase(slot);
      if (created)
        uiTextureMetadata_.erase(meta);
      return false;
    }
    slot->second = view;
    meta->second = {item.width, item.height, item.nearest, true, parent};
  } catch (...) {
    uiTextureMetadata_.erase(item.textureId);
    uiTextures_.erase(slot);
    throw;
  }
  ++diagnostics_.nativeUiTextureUploads;
  return true;
}
bool CopySparseAtlas(detail::SparseAtlas &atlas, id<MTLTexture> texture,
                     id<MTLTexture> previous = nil)
    API_AVAILABLE(macos(11.0), ios(13.0), tvos(13.0)) {
  const auto bytes = atlas.Copies(256, 256, [](const auto &) {});
  auto staging = NewBuffer(bytes, MTLResourceStorageModeShared);
  auto ready = [device_ newSharedEvent];
  auto batch = [(copyQueue_ ? copyQueue_ : queue_) commandBuffer];
  if (!staging || !ready || !batch || !texture)
    return false;
  atlas.Write(staging.contents, 256, 256);
  const bool wait = (previous || !atlas.live.empty()) && lastSparseRead_;
  const bool pendingRead =
      gpuTimingEnabled_ && wait && [sparseRead_ signaledValue] < lastSparseRead_;
  if (wait)
    [batch encodeWaitForEvent:sparseRead_ value:lastSparseRead_];
  const auto w = atlas.pages.width, h = atlas.pages.height;
  if (std::ranges::any_of(atlas.patches, [](const auto &patch) { return !patch.release.Full(); })) {
    auto unmap = [batch resourceStateCommandEncoder];
    if (!unmap)
      return false;
    for (const auto &patch : atlas.patches)
      if (!patch.release.Full())
        [unmap updateTextureMapping:texture
                               mode:MTLSparseTextureMappingModeUnmap
                             region:MTLRegionMake2D(patch.release.x / w, patch.release.y / h, 1, 1)
                           mipLevel:patch.releaseLevel
                              slice:0];
    [unmap endEncoding];
  }
  auto map = [batch resourceStateCommandEncoder];
  if (!map)
    return false;
  const auto tail = texture.firstMipmapInTail;
  atlas.Copies(256, 256, [&](const auto &copy) {
    const auto box = copy.box;
    if (copy.level < tail)
      [map updateTextureMapping:texture
                           mode:MTLSparseTextureMappingModeMap
                         region:MTLRegionMake2D(box.x / w, box.y / h, (box.width + w - 1) / w,
                                                (box.height + h - 1) / h)
                       mipLevel:copy.level
                          slice:0];
  });
  if (atlas.live.empty() && tail < atlas.source.ValidLevels() && texture.tailSizeInBytes)
    [map updateTextureMapping:texture
                         mode:MTLSparseTextureMappingModeMap
                       region:MTLRegionMake2D(0, 0, 1, 1)
                     mipLevel:tail
                        slice:0];
  [map endEncoding];
  auto blit = [batch blitCommandEncoder];
  if (!blit)
    return false;
  atlas.Copies(256, 256, [&](const auto &copy) {
    const auto box = copy.box;
    if (copy.onDevice) {
      const auto origin = MTLOriginMake(box.x, box.y, 0);
      [blit copyFromTexture:previous
                sourceSlice:0
                sourceLevel:copy.level
               sourceOrigin:origin
                 sourceSize:MTLSizeMake(box.width, box.height, 1)
                  toTexture:texture
           destinationSlice:0
           destinationLevel:copy.level
          destinationOrigin:origin];
      return;
    }
    [blit copyFromBuffer:staging
               sourceOffset:copy.offset
          sourceBytesPerRow:copy.pitch
        sourceBytesPerImage:copy.pitch * copy.rows
                 sourceSize:MTLSizeMake(box.width, box.height, 1)
                  toTexture:texture
           destinationSlice:0
           destinationLevel:copy.level
          destinationOrigin:MTLOriginMake(box.x, box.y, 0)];
  });
  [blit endEncoding];
  SignalAuxiliary(batch, ready);
  if (gpuTimingEnabled_ && copyQueue_) {
    auto &copies = copyTimes_[frame_];
    if (copies.count < copies.buffers.size()) {
      copies.buffers[copies.count] = batch;
      copies.waits[copies.count] = pendingRead;
      if (pendingRead)
        copies.reader = inflight_[lastSubmittedSlot_];
    }
    ++copies.count;
  }
  lastCopy_ = batch;
  [batch commit];
  [commands_ encodeWaitForEvent:ready value:1];
  atlas.independentCopy = copyQueue_ != nil;
  return true;
}
