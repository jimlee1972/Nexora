// Included in Dx12Surface. Mappings and alias activation run after earlier
// graphics reads. A direct list hands existing resources to COPY in COMMON.
detail::SparseAtlasCache sparseAtlases_;
using Visibility = detail::SparseAtlasCache::Visibility;
std::array<Visibility, kMaximumFrames> visibility_{};
ComPtr<ID3D12QueryHeap> visibilityHeap_;
ComPtr<ID3D12Resource> visibilityData_;
std::array<ComPtr<ID3D12PipelineState>, 8> tilePipelines_;
ComPtr<ID3DBlob> tileShader_, mapShader_;
std::array<ComPtr<ID3D12PipelineState>, 8> mapPipelines_;
struct TileStorage {
  ComPtr<ID3D12Resource> bits, readback;
};
std::array<TileStorage, kMaximumFrames> tileStorage_{};
ComPtr<ID3D12Resource> tileZeros_;
bool PrepareTileStorage() {
  auto &slot = tileStorage_[frame_];
  if (slot.bits)
    return true;
  const auto size = Visibility::Bytes(gpuTimingEnabled_);
  if (!tileZeros_) {
    std::size_t capacity{};
    ComPtr<ID3D12Resource> zeros;
    if (!CreateUploadAllocation(zeros, capacity, size))
      return false;
    void *data{};
    D3D12_RANGE none{};
    if (FAILED(zeros->Map(0, &none, &data)))
      return false;
    std::memset(data, 0, size);
    zeros->Unmap(0, nullptr);
    tileZeros_ = std::move(zeros);
  }
  D3D12_RESOURCE_DESC buffer{};
  buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
  buffer.Width = size;
  buffer.Height = buffer.DepthOrArraySize = buffer.MipLevels = 1;
  buffer.SampleDesc.Count = 1;
  buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
  D3D12_HEAP_PROPERTIES heap{};
  heap.VisibleNodeMask = heap.CreationNodeMask = 1;
  heap.Type = D3D12_HEAP_TYPE_READBACK;
  TileStorage next;
  if (FAILED(CreateResource(&heap, D3D12_HEAP_FLAG_NONE, &buffer, D3D12_RESOURCE_STATE_COPY_DEST,
                            nullptr, IID_PPV_ARGS(&next.readback))))
    return false;
  heap.Type = D3D12_HEAP_TYPE_DEFAULT;
  buffer.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
  if (FAILED(CreateResource(&heap, D3D12_HEAP_FLAG_NONE, &buffer, D3D12_RESOURCE_STATE_COPY_DEST,
                            nullptr, IID_PPV_ARGS(&next.bits))))
    return false;
  slot = std::move(next);
  return true;
}
void TileTransition(D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
  D3D12_RESOURCE_BARRIER barrier{};
  barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
  barrier.Transition = {tileStorage_[frame_].bits.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                        from, to};
  commands_->ResourceBarrier(1, &barrier);
}
void CreateTilePipeline(D3D12_GRAPHICS_PIPELINE_STATE_DESC pipeline, unsigned index) {
  if (!visibilityHeap_)
    return;
  static constexpr char shader[] = R"(
    Texture2D atlas : register(t0);
    SamplerState filtering : register(s0);
    SamplerState linearFilter : register(s4);
    cbuffer Probe : register(b0) {float4 transform; float4 bounds; float4 rectangle; float4 extent; float4 mapU; float4 mapV; uint4 grid;};
#ifdef NEXORA_TILE_MAP
    RWByteAddressBuffer hits : register(u3);
    void markTile(uint level, uint columns, uint2 tile) {
      uint bit=level*4096+tile.y*columns+tile.x;
      uint old;
      hits.InterlockedOr((bit>>5)*4,1u<<(bit&31),old);
    }
    void markLevel(uint level, float2 uv, bool nearest) {
      if(level>=3)return;
      uint2 size=max(grid.xy>>level,uint2(1,1));
      uint columns=(size.x+grid.z-1)/grid.z;
      float2 p=clamp(uv*float2(size)-(nearest?0.0:0.5),float2(0,0),float2(size)-1);
      uint2 a=uint2(floor(p))/grid.zw;
      uint2 b=nearest?a:uint2(ceil(p))/grid.zw;
      markTile(level,columns,a);
      if(a.x!=b.x)markTile(level,columns,uint2(b.x,a.y));
      if(a.y!=b.y)markTile(level,columns,uint2(a.x,b.y));
      if(all(a!=b))markTile(level,columns,b);
    }
#endif
    float4 main(float4 pos : SV_Position,float2 uv : TEXCOORD0) : SV_Target {
      bool mask=mapV.w==2.0, emission=mapV.w==1.0;
      if(mask)uv=float2(dot(mapU.xy,pos.xy)+mapU.z,dot(mapV.xy,pos.xy)+mapV.z);
      uv=clamp(uv,bounds.xy,bounds.zw);
      if(emission)uv=uv*mapU.xy+mapU.zw;
      float lod=mask?0.0:max(0.0,emission?atlas.CalculateLevelOfDetail(linearFilter,uv):
                                          atlas.CalculateLevelOfDetail(filtering,uv));
      bool nearest=extent.w!=0;
      float low=nearest?floor(lod+0.5):floor(lod);
      float high=nearest?low:ceil(lod);
#ifdef NEXORA_TILE_MAP
      markLevel(uint(low),uv,nearest);
      if(high!=low)markLevel(uint(high),uv,nearest);
#else
      float2 texel=clamp(uv*extent.xy-(nearest?0:0.5),float2(0,0),extent.xy-1);
      float2 first=floor(texel),last=nearest?first:ceil(texel);
      if(extent.z<low||extent.z>high||any(last<rectangle.xy)||any(first>=rectangle.zw))discard;
#endif
      return 0;
    }
  )";
  if (!tileShader_ && FAILED(D3DCompile(shader, sizeof(shader) - 1, "SparseTile", nullptr, nullptr,
                                        "main", "ps_5_0", 0, 0, &tileShader_, nullptr)))
    return;
  pipeline.PS = {tileShader_->GetBufferPointer(), tileShader_->GetBufferSize()};
  for (auto &target : pipeline.BlendState.RenderTarget)
    target.RenderTargetWriteMask = 0;
  tilePipelines_[index].Reset();
  (void)device_->CreateGraphicsPipelineState(&pipeline, IID_PPV_ARGS(&tilePipelines_[index]));
  const D3D_SHADER_MACRO defines[] = {{"NEXORA_TILE_MAP", "1"}, {nullptr, nullptr}};
  if (!mapShader_ && FAILED(D3DCompile(shader, sizeof(shader) - 1, "SparseMap", defines, nullptr,
                                       "main", "ps_5_0", 0, 0, &mapShader_, nullptr)))
    return;
  pipeline.PS = {mapShader_->GetBufferPointer(), mapShader_->GetBufferSize()};
  mapPipelines_[index].Reset();
  (void)device_->CreateGraphicsPipelineState(&pipeline, IID_PPV_ARGS(&mapPipelines_[index]));
}
void ReplayAtlas(const UiDrawCommand &command) {
  if (command.instanceCount)
    commands_->DrawInstanced(6, command.instanceCount, 0, command.firstInstance);
  else
    commands_->DrawIndexedInstanced(command.elementCount, 1, command.indexOffset,
                                    command.vertexOffset, 0);
}
void FinishMaps(const Visibility &batch) {
  if (!batch.mapCount)
    return;
  auto &storage = tileStorage_[frame_];
  TileTransition(D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
  commands_->CopyBufferRegion(storage.readback.Get(), 0, storage.bits.Get(), 0,
                              batch.mapCount * sizeof(Visibility::TileMap));
  TileTransition(D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
}
void ProbeTile(const UiDrawData &data, const UiDrawCommand &command, bool world, bool nearest,
               bool tracked, const TwoDLightingStyle *style = nullptr) {
  auto &batch = visibility_[frame_];
  if (gpuTimingEnabled_) {
    auto *map = mapPipelines_[(world ? 4 : 0) + (command.instanceCount ? 2 : 0) + nearest].Get();
    sparseAtlases_.MapDraw(
        batch, diagnostics_.acquiredFrames, data, command, style, true,
        [&](unsigned index, std::uint64_t id, const Visibility::Constants &params) {
          if (!map)
            return false;
          auto &slot = tileStorage_[frame_];
          if (!batch.replays) {
            if (!PrepareTileStorage()) {
              batch.storageFailed = true;
              return false;
            }
            commands_->CopyBufferRegion(slot.bits.Get(), 0, tileZeros_.Get(), 0,
                                        Visibility::Bytes(true));
            TileTransition(D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
          }
          auto descriptor = uiDescriptors_->GetGPUDescriptorHandleForHeapStart();
          descriptor.ptr += UINT64(uiTextures_.at(id).descriptor) * uiDescriptorIncrement_;
          commands_->SetGraphicsRootDescriptorTable(1, descriptor);
          commands_->SetGraphicsRootUnorderedAccessView(world ? 9 : 4,
                                                        slot.bits->GetGPUVirtualAddress() +
                                                            index * sizeof(Visibility::TileMap));
          commands_->SetPipelineState(map);
          commands_->SetGraphicsRoot32BitConstants(0, sizeof(params) / 4, &params, 4);
          ReplayAtlas(command);
          return true;
        });
    if (batch.replays)
      return;
  }
  if (!tracked)
    return;
  auto *pipeline =
      tilePipelines_[(world ? 4 : 0) + (command.instanceCount ? 2 : 0) + nearest].Get();
  if (!pipeline)
    return;
  auto constants = sparseAtlases_.Probe(batch, command, true);
  if (!constants)
    return;
  const auto id = batch.draws[batch.probeIndex - 1].id;
  if (id != command.textureId) {
    auto descriptor = uiDescriptors_->GetGPUDescriptorHandleForHeapStart();
    descriptor.ptr += UINT64(uiTextures_.at(id).descriptor) * uiDescriptorIncrement_;
    commands_->SetGraphicsRootDescriptorTable(1, descriptor);
  }
  auto *mapped = mapPipelines_[(world ? 4 : 0) + (command.instanceCount ? 2 : 0) + nearest].Get();
  auto &storage = tileStorage_[frame_];
  if (!gpuTimingEnabled_ && mapped && constants->FitsMap() && PrepareTileStorage()) {
    commands_->CopyBufferRegion(storage.bits.Get(), 0, tileZeros_.Get(), 0,
                                sizeof(Visibility::TileMap));
    TileTransition(D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    commands_->SetGraphicsRootUnorderedAccessView(world ? 9 : 4,
                                                  storage.bits->GetGPUVirtualAddress());
    batch.mapRecorded = true;
    pipeline = mapped;
  }
  commands_->SetPipelineState(pipeline);
  commands_->SetGraphicsRoot32BitConstants(0, sizeof(*constants) / 4, &*constants, 4);
  commands_->BeginQuery(visibilityHeap_.Get(), D3D12_QUERY_TYPE_BINARY_OCCLUSION,
                        frame_ * Visibility::Limit + batch.probeIndex);
  ReplayAtlas(command);
  EndVisibility();
  if (batch.mapRecorded) {
    TileTransition(D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    commands_->CopyBufferRegion(storage.readback.Get(), 0, storage.bits.Get(), 0,
                                sizeof(Visibility::TileMap));
    TileTransition(D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
  }
}
bool BeginVisibility(const UiDrawData &data, const UiDrawCommand &command,
                     const TwoDLightingStyle *style = nullptr) {
  auto &batch = visibility_[frame_];
  if (!visibilityHeap_ ||
      !sparseAtlases_.Track(batch, diagnostics_.acquiredFrames, data, command, style))
    return false;
  commands_->BeginQuery(visibilityHeap_.Get(), D3D12_QUERY_TYPE_BINARY_OCCLUSION,
                        frame_ * Visibility::Limit + batch.count - 1);
  return true;
}
void EndVisibility() {
  commands_->EndQuery(visibilityHeap_.Get(), D3D12_QUERY_TYPE_BINARY_OCCLUSION,
                      frame_ * Visibility::Limit + visibility_[frame_].count - 1);
}
void ReadVisibility(UINT slot) {
  auto &batch = visibility_[slot];
  if (!batch.submitted)
    return;
  const SIZE_T offset = slot * Visibility::Limit * sizeof(std::uint64_t);
  D3D12_RANGE range{offset, offset + batch.count * sizeof(std::uint64_t)};
  void *data{};
  if (batch.count && SUCCEEDED(visibilityData_->Map(0, &range, &data))) {
    Visibility::TileMap map{};
    void *bits{};
    D3D12_RANGE bytes{0, sizeof(map)};
    bool mapped =
        batch.mapRecorded && SUCCEEDED(tileStorage_[slot].readback->Map(0, &bytes, &bits));
    if (mapped) {
      std::memcpy(map.data(), bits, sizeof(map));
      D3D12_RANGE empty{};
      tileStorage_[slot].readback->Unmap(0, &empty);
    }
    sparseAtlases_.ApplyVisibility(
        batch, {static_cast<const std::uint64_t *>(data) + slot * Visibility::Limit, batch.count},
        mapped ? &map : nullptr);
    D3D12_RANGE none{};
    visibilityData_->Unmap(0, &none);
  }
  D3D12_RANGE used{0, batch.mapCount * sizeof(Visibility::TileMap)};
  void *maps{};
  if (batch.mapCount && SUCCEEDED(tileStorage_[slot].readback->Map(0, &used, &maps))) {
    sparseAtlases_.ApplyFrameMaps(batch, maps, used.End);
    D3D12_RANGE empty{};
    tileStorage_[slot].readback->Unmap(0, &empty);
  } else
    sparseAtlases_.ApplyFrameMaps(batch, nullptr, 0);
  batch.submitted = false;
}
bool sparseCopy_{}, preparingSparse_{};
ComPtr<ID3D12GraphicsCommandList> sparsePrepare_;
std::array<ComPtr<ID3D12CommandAllocator>, kMaximumFrames> sparseAllocators_;
bool BeginSparsePrepare() {
  if (preparingSparse_)
    return true;
  auto &allocator = sparseAllocators_[frame_];
  if (!allocator && FAILED(device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                                                           IID_PPV_ARGS(&allocator))))
    return false;
  if (FAILED(allocator->Reset()))
    return false;
  const auto status = sparsePrepare_ ? sparsePrepare_->Reset(allocator.Get(), nullptr)
                                     : device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT,
                                                                  allocator.Get(), nullptr,
                                                                  IID_PPV_ARGS(&sparsePrepare_));
  preparingSparse_ = SUCCEEDED(status);
  return preparingSparse_;
}
bool PrepareSparseAtlases(const TwoDLinearDrawData &draw) {
  return sparseAtlases_.Prepare(
      draw, diagnostics_.acquiredFrames, uiTextures_,
      [&](auto &atlas) { return CreateSparseAtlas(atlas, draw); },
      [&](auto &atlas) { return CopySparseAtlas(atlas, uiTextures_.at(atlas.source.textureId)); },
      [&](auto source) { return UploadUiTexture(source, false, 1, false, true); });
}
bool CreateSparseAtlas(detail::SparseAtlas &atlas, const TwoDLinearDrawData &draw) {
  auto &item = atlas.source;
  if ((freeUiDescriptors_.empty() && nextUiDescriptor_ >= 4096U) ||
      (item.blockBytes && (item.width % 4 || item.height % 4)))
    return false;
  D3D12_RESOURCE_DESC desc{};
  desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
  desc.Width = item.width;
  desc.Height = item.height;
  desc.DepthOrArraySize = 1;
  desc.MipLevels = static_cast<UINT16>(item.ValidLevels());
  desc.Format = item.blockBytes == 8    ? DXGI_FORMAT_BC1_UNORM
                : item.blockBytes == 16 ? DXGI_FORMAT_BC3_UNORM
                                        : DXGI_FORMAT_R8G8B8A8_UNORM;
  desc.SampleDesc.Count = 1;
  desc.Layout = D3D12_TEXTURE_LAYOUT_64KB_UNDEFINED_SWIZZLE;
  UiTexture next{};
  if (FAILED(device_->CreateReservedResource(&desc, D3D12_RESOURCE_STATE_COMMON, nullptr,
                                             IID_PPV_ARGS(&next.resource))))
    return false;
  UINT count = (std::min)(static_cast<UINT>(desc.MipLevels), detail::SparseAtlas::MaxTiledLevels),
       total{};
  D3D12_TILE_SHAPE shape{};
  D3D12_PACKED_MIP_INFO packed{};
  std::array<D3D12_SUBRESOURCE_TILING, detail::SparseAtlas::MaxTiledLevels> layouts{};
  device_->GetResourceTiling(next.resource.Get(), &total, &packed, &shape, &count, 0,
                             layouts.data());
  if (!count || !atlas.Begin(draw, shape.WidthInTexels, shape.HeightInTexels,
                             (std::min)(count, static_cast<UINT>(packed.NumStandardMips))))
    return false;
  UINT dynamicPages{};
  for (unsigned level = 0; level < atlas.tiledLevels; ++level) {
    const auto &layout = layouts[level];
    if (layout.StartTileIndexInOverallResource != dynamicPages || !layout.WidthInTiles ||
        !layout.HeightInTiles || layout.DepthInTiles != 1)
      return false;
    dynamicPages += layout.WidthInTiles * layout.HeightInTiles;
  }
  if (dynamicPages > total)
    return false;
  atlas.pageOffset = total - dynamicPages;
  atlas.pageBytes = D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT;
  atlas.backingBytes = (atlas.pageOffset + atlas.pages.capacity) * atlas.pageBytes;
  if (atlas.backingBytes >= item.pixels.size())
    return false;
  auto page = std::make_shared<SparseHeap>();
  if (!CreateSparseHeap(*page, atlas.backingBytes) || FAILED(Hold(next.resource.Get(), page)))
    return false;
  next.sparseHeap = page.get();
  next.mipLevels = desc.MipLevels;
  next.width = item.width;
  next.height = item.height;
  next.nearest = item.nearest;
  next.immutable = true;
  auto [slot, inserted] = uiTextures_.try_emplace(item.textureId);
  if (!inserted)
    return false;
  try {
    if (!CopySparseAtlas(atlas, next)) {
      uiTextures_.erase(slot);
      return false;
    }
  } catch (...) {
    uiTextures_.erase(slot);
    throw;
  }
  CreateTextureViews(next);
  slot->second = std::move(next);
  ++diagnostics_.nativeUiTextureUploads;
  return true;
}
bool CreateSparseHeap(SparseHeap &page, UINT64 bytes) {
  D3D12_HEAP_DESC heap{};
  heap.SizeInBytes = bytes;
  heap.Properties.Type = D3D12_HEAP_TYPE_DEFAULT;
  heap.Properties.CreationNodeMask = heap.Properties.VisibleNodeMask = 1;
  heap.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_NON_RT_DS_TEXTURES;
  return gpuMemory_.Reserve(bytes, page.charge) &&
         SUCCEEDED(device_->CreateHeap(&heap, IID_PPV_ARGS(&page.heap)));
}
bool CopySparseAtlas(detail::SparseAtlas &atlas, const UiTexture &texture) {
  std::unique_ptr<SparseHeap> extension;
  if (atlas.GrowthBytes()) {
    extension = std::make_unique<SparseHeap>();
    extension->first = static_cast<UINT>(atlas.pageOffset) + atlas.pages.capacity;
    if (!CreateSparseHeap(*extension, atlas.GrowthBytes()))
      return false;
  }
  constexpr unsigned placement = D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT;
  constexpr unsigned pitch = D3D12_TEXTURE_DATA_PITCH_ALIGNMENT;
  auto *resource = texture.resource.Get();
  const auto format = resource->GetDesc().Format;
  D3D12_HEAP_PROPERTIES upload{};
  upload.Type = D3D12_HEAP_TYPE_UPLOAD;
  upload.CreationNodeMask = upload.VisibleNodeMask = 1;
  D3D12_RESOURCE_DESC desc{};
  desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
  desc.Width = atlas.Copies(placement, pitch, [](const auto &) {});
  desc.Height = desc.DepthOrArraySize = desc.MipLevels = 1;
  desc.SampleDesc.Count = 1;
  desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
  ComPtr<ID3D12Resource> staging;
  if (FAILED(CreateResource(&upload, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_GENERIC_READ,
                            nullptr, IID_PPV_ARGS(&staging))))
    return false;
  void *mapped = nullptr;
  const D3D12_RANGE empty{};
  if (FAILED(staging->Map(0, &empty, &mapped)))
    return false;
  atlas.Write(mapped, placement, pitch);
  staging->Unmap(0, nullptr);
  retired_[frame_].push_back(staging);
  if (extension) {
    auto *tail = texture.sparseHeap;
    while (tail->next)
      tail = tail->next.get();
    tail->next = std::move(extension);
  }
  std::array<ID3D12Heap *, 256> heaps{};
  std::array<D3D12_TILED_RESOURCE_COORDINATE, 256> release{}, bind{};
  std::array<UINT, 256> offsets{}, counts{};
  UINT releases{}, bindings{};
  const auto coord = [&](auto region, unsigned level) {
    return D3D12_TILED_RESOURCE_COORDINATE{region.x / atlas.pages.width,
                                           region.y / atlas.pages.height, 0, level};
  };
  for (const auto &patch : atlas.patches) {
    if (!patch.release.Full())
      release[releases++] = coord(patch.release, patch.releaseLevel);
    bind[bindings] = coord(patch.region, patch.level);
    counts[bindings] = 1;
    const auto page = static_cast<UINT>(atlas.pageOffset) + patch.page - 1;
    auto *block = texture.sparseHeap;
    while (block->next && block->next->first <= page)
      block = block->next.get();
    heaps[bindings] = block->heap.Get();
    offsets[bindings++] = page - block->first;
  }
  // The graphics path remains usable when an optional copy or preparation
  // list cannot be allocated. Finish all setup before submitting mappings.
  const bool useCopy = BeginTextureCopy() && (atlas.live.empty() || BeginSparsePrepare());
  sparseCopy_ = sparseCopy_ || useCopy;
  auto *prepare = useCopy && !atlas.live.empty() ? sparsePrepare_.Get() : commands_.Get();
  auto *transfer = useCopy ? copyCommands_.Get() : commands_.Get();
  if (atlas.live.empty() && atlas.pageOffset) {
    const D3D12_TILED_RESOURCE_COORDINATE first{0, 0, 0, atlas.tiledLevels};
    const UINT count = static_cast<UINT>(atlas.pageOffset), offset = 0;
    const D3D12_TILE_REGION_SIZE tail{count, FALSE, 0, 0, 0};
    queue_->UpdateTileMappings(resource, 1, &first, &tail, texture.sparseHeap->heap.Get(), 1,
                               nullptr, &offset, &count, D3D12_TILE_MAPPING_FLAG_NONE);
  }
  if (releases) {
    const auto flag = D3D12_TILE_RANGE_FLAG_NULL;
    queue_->UpdateTileMappings(resource, releases, release.data(), nullptr, nullptr, 1, &flag,
                               nullptr, &releases, D3D12_TILE_MAPPING_FLAG_NONE);
  }
  for (UINT first = 0; first < bindings;) {
    auto end = first + 1;
    while (end < bindings && heaps[end] == heaps[first])
      ++end;
    queue_->UpdateTileMappings(resource, end - first, bind.data() + first, nullptr, heaps[first],
                               end - first, nullptr, offsets.data() + first, counts.data() + first,
                               D3D12_TILE_MAPPING_FLAG_NONE);
    first = end;
  }
  if (releases) {
    D3D12_RESOURCE_BARRIER alias{};
    alias.Type = D3D12_RESOURCE_BARRIER_TYPE_ALIASING;
    alias.Aliasing.pResourceAfter = resource;
    prepare->ResourceBarrier(1, &alias);
  }
  const auto transition = [&](ID3D12GraphicsCommandList *list, D3D12_RESOURCE_STATES before,
                              D3D12_RESOURCE_STATES after) {
    if (before == after)
      return;
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, before, after};
    list->ResourceBarrier(1, &barrier);
  };
  const auto uploadState = useCopy ? D3D12_RESOURCE_STATE_COMMON : D3D12_RESOURCE_STATE_COPY_DEST;
  transition(prepare,
             atlas.live.empty() ? D3D12_RESOURCE_STATE_COMMON
                                : D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
             uploadState);
  atlas.Copies(placement, pitch, [&](const auto &copy) {
    D3D12_TEXTURE_COPY_LOCATION dest{}, src{};
    dest.pResource = resource;
    dest.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    dest.SubresourceIndex = copy.level;
    src.pResource = staging.Get();
    src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    src.PlacedFootprint = {copy.offset, {format, copy.box.width, copy.box.height, 1, copy.pitch}};
    transfer->CopyTextureRegion(&dest, copy.box.x, copy.box.y, 0, &src, nullptr);
  });
  // COPY promotes COMMON to COPY_DEST and decays back at list completion.
  transition(commands_.Get(), uploadState, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
  atlas.independentCopy = useCopy;
  return true;
}
