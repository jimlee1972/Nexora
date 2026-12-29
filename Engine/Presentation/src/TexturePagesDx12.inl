// Included in Dx12Surface. Each published texture owns distinct shader views.
Pages::Slice AllocateTexture(detail::TextureKey key, const D3D12_RESOURCE_DESC &desc) {
  if (!gpuMemory_.Enabled())
    return {};
  const auto requirements = device_->GetResourceAllocationInfo(0, 1, &desc);
  return texturePages_.Allocate(key, 0, requirements.SizeInBytes, requirements.Alignment,
                                gpuMemory_.Usage(),
                                [&](TextureHeap &page, UINT64 capacity) -> UINT64 {
                                  D3D12_HEAP_DESC heap{};
                                  heap.SizeInBytes = capacity;
                                  heap.Properties.Type = D3D12_HEAP_TYPE_DEFAULT;
                                  heap.Properties.CreationNodeMask = 1;
                                  heap.Properties.VisibleNodeMask = 1;
                                  heap.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_NON_RT_DS_TEXTURES;
                                  if (!gpuMemory_.Reserve(capacity, page.charge) ||
                                      FAILED(device_->CreateHeap(&heap, IID_PPV_ARGS(&page.heap))))
                                    return 0;
                                  return page.charge->id;
                                });
}
bool PlaceTexture(const Pages::Slice &slice, const D3D12_RESOURCE_DESC &desc,
                  D3D12_RESOURCE_STATES state, ComPtr<ID3D12Resource> &out) {
  ComPtr<ID3D12Resource> resource;
  if (!slice ||
      FAILED(device_->CreatePlacedResource(slice->page->backing.heap.Get(), slice->offset, &desc,
                                           state, nullptr, IID_PPV_ARGS(&resource))) ||
      FAILED(Hold(resource.Get(), slice)))
    return false;
  out = std::move(resource);
  return true;
}
void CreateTextureViews(UiTexture &texture) {
  auto allocate = [&]() {
    if (freeUiDescriptors_.empty())
      return nextUiDescriptor_++;
    const auto result = freeUiDescriptors_.back();
    freeUiDescriptors_.pop_back();
    return result;
  };
  auto bind = [&](UINT descriptor, DXGI_FORMAT format) {
    auto cpu = uiDescriptors_->GetCPUDescriptorHandleForHeapStart();
    cpu.ptr += static_cast<SIZE_T>(descriptor) * uiDescriptorIncrement_;
    D3D12_SHADER_RESOURCE_VIEW_DESC view{};
    view.Format = format;
    view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    view.Texture2D.MipLevels = texture.mipLevels;
    device_->CreateShaderResourceView(texture.resource.Get(), &view, cpu);
  };
  const auto format = texture.resource->GetDesc().Format;
  const bool dual = format == DXGI_FORMAT_R8G8B8A8_TYPELESS;
  texture.descriptor = allocate();
  bind(texture.descriptor, dual ? DXGI_FORMAT_R8G8B8A8_UNORM : format);
  texture.srgbDescriptor = dual ? allocate() : texture.descriptor;
  if (dual)
    bind(texture.srgbDescriptor, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB);
}
void RetireTexture(const UiTexture &texture) {
  retired_[frame_].push_back(texture.resource);
  retiredUiDescriptors_[frame_].push_back(texture.descriptor);
  if (texture.srgbDescriptor != texture.descriptor)
    retiredUiDescriptors_[frame_].push_back(texture.srgbDescriptor);
}
UiTexture *CurrentTexture(const Pages::Slice &slice) {
  auto &textures = slice->key.domain == detail::TextureKey::Sprite   ? uiTextures_
                   : slice->key.domain == detail::TextureKey::Linear ? linearSceneTextures_
                                                                     : sceneTextures_;
  const auto it = textures.find(slice->key.id);
  return it != textures.end() && it->second.slice == slice ? &it->second : nullptr;
}
void CompactTextures(Pages::Clock::duration meshTime) {
  texturePages_.BeginFrame(
      meshTime, [&](const auto &slice) { return CurrentTexture(slice) != nullptr; },
      [&](const auto &source, const auto &destination) {
        auto &live = *CurrentTexture(source);
        const UINT count = live.srgbDescriptor == live.descriptor ? 1U : 2U;
        if (freeUiDescriptors_.size() + 4096U - nextUiDescriptor_ < count)
          return false;
        auto next = live;
        next.slice = destination;
        if (!PlaceTexture(destination, live.resource->GetDesc(), D3D12_RESOURCE_STATE_COPY_DEST,
                          next.resource))
          return false;
        retired_[frame_].reserve(retired_[frame_].size() + 1);
        retiredUiDescriptors_[frame_].reserve(retiredUiDescriptors_[frame_].size() + count);
        CreateTextureViews(next);
        RetireTexture(live);
        // The source remains in the frame's retirement list. The graphics
        // timeline orders all of its earlier reads before this whole-image copy.
        D3D12_RESOURCE_BARRIER barriers[2]{};
        barriers[0].Type = D3D12_RESOURCE_BARRIER_TYPE_ALIASING;
        barriers[0].Aliasing.pResourceAfter = next.resource.Get();
        auto &transition = barriers[1];
        transition.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        transition.Transition = {live.resource.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                                 D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                                 D3D12_RESOURCE_STATE_COPY_SOURCE};
        commands_->ResourceBarrier(2, barriers);
        commands_->CopyResource(next.resource.Get(), live.resource.Get());
        transition.Transition = {next.resource.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                                 D3D12_RESOURCE_STATE_COPY_DEST,
                                 D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
        commands_->ResourceBarrier(1, &transition);
        live = std::move(next);
        return true;
      });
}
