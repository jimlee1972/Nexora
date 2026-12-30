// Included inside Dx12Surface. Resident textures keep the original 4096-entry inventory.
// Mask descriptor regions and uploads belong to the existing swapchain-slot fence.
static constexpr UINT kSpriteMaskPassesPerFrame = 2;
static constexpr UINT kSpriteMaskDescriptorsPerFrame =
    kSpriteMaskPassesPerFrame * (kMaximumSpriteMaskStacks + 1) * kMaximumSpriteMaskLayers;
static constexpr UINT kUiDescriptorHeapSize =
    4096 + kMaximumFrames * kSpriteMaskDescriptorsPerFrame;
struct SpriteMaskBinding {
  D3D12_GPU_VIRTUAL_ADDRESS uniform{};
  D3D12_GPU_DESCRIPTOR_HANDLE textures{};
};
struct SpriteMaskPass {
  ComPtr<ID3D12Resource> upload;
  std::size_t capacity{};
  std::map<const SpriteMaskStack *, SpriteMaskBinding> bindings;
};
std::array<std::vector<SpriteMaskPass>, kMaximumFrames> spriteMasks_;
std::array<UINT, kMaximumFrames> spriteMaskDescriptorUse_{};
bool SpriteMaskTexturesAvailable(std::span<const UiDrawCommand> commands) const {
  std::unordered_set<const SpriteMaskStack *> unique;
  for (const auto &command : commands) {
    if (!command.spriteMask)
      continue;
    unique.insert(command.spriteMask.get());
    if (unique.size() > kMaximumSpriteMaskStacks)
      return false;
    for (unsigned i = 0; i < command.spriteMask->count; ++i)
      if (!uiTextures_.contains(command.spriteMask->textures[i]))
        return false;
  }
  return true;
}
SpriteMaskPass *CreateSpriteMaskPass(std::span<const UiDrawCommand> commands) {
  if (spriteMasks_[frame_].size() >= kSpriteMaskPassesPerFrame)
    return nullptr;
  if (uiTextures_.empty()) {
    static constexpr std::byte white[]{std::byte{255}, std::byte{255}, std::byte{255},
                                       std::byte{255}};
    if (!UploadUiTexture({UINT64_MAX - 1, 1, 1, 4, white, true, true}))
      return nullptr;
  }
  SpriteMaskPass pass;
  pass.bindings.emplace(nullptr, SpriteMaskBinding{});
  for (const auto &command : commands)
    if (command.spriteMask)
      pass.bindings.emplace(command.spriteMask.get(), SpriteMaskBinding{});
  const auto count = static_cast<UINT>(pass.bindings.size());
  const UINT descriptors = count * kMaximumSpriteMaskLayers;
  if (count > kMaximumSpriteMaskStacks + 1 ||
      descriptors > kSpriteMaskDescriptorsPerFrame - spriteMaskDescriptorUse_[frame_])
    return nullptr;
  constexpr std::size_t stride = (sizeof(SpriteMaskConstants) + 255) & ~std::size_t(255);
  if (!CreateUploadAllocation(pass.upload, pass.capacity, count * stride))
    return nullptr;
  void *mapped{};
  const D3D12_RANGE noRead{0, 0};
  if (FAILED(pass.upload->Map(0, &noRead, &mapped)))
    return nullptr;
  const UINT first =
      4096 + frame_ * kSpriteMaskDescriptorsPerFrame + spriteMaskDescriptorUse_[frame_];
  std::size_t index{};
  for (auto &[mask, binding] : pass.bindings) {
    const auto constants = SpriteMaskUniform(mask);
    std::memcpy(static_cast<std::byte *>(mapped) + index * stride, &constants, sizeof(constants));
    binding.uniform = pass.upload->GetGPUVirtualAddress() + index * stride;
    binding.textures = uiDescriptors_->GetGPUDescriptorHandleForHeapStart();
    binding.textures.ptr +=
        UINT64(first + index * kMaximumSpriteMaskLayers) * uiDescriptorIncrement_;
    for (unsigned layer = 0; layer < kMaximumSpriteMaskLayers; ++layer) {
      const auto &texture = mask && layer < mask->count ? uiTextures_.at(mask->textures[layer])
                                                        : uiTextures_.begin()->second;
      D3D12_SHADER_RESOURCE_VIEW_DESC view{};
      const auto format = texture.resource->GetDesc().Format;
      view.Format = format == DXGI_FORMAT_R8G8B8A8_TYPELESS ? DXGI_FORMAT_R8G8B8A8_UNORM : format;
      view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
      view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
      view.Texture2D.MipLevels = texture.mipLevels;
      auto destination = uiDescriptors_->GetCPUDescriptorHandleForHeapStart();
      destination.ptr +=
          SIZE_T(first + index * kMaximumSpriteMaskLayers + layer) * uiDescriptorIncrement_;
      device_->CreateShaderResourceView(texture.resource.Get(), &view, destination);
    }
    ++index;
  }
  pass.upload->Unmap(0, nullptr);
  spriteMaskDescriptorUse_[frame_] += descriptors;
  spriteMasks_[frame_].push_back(std::move(pass));
  return &spriteMasks_[frame_].back();
}
void BindSpriteMask(const SpriteMaskPass &pass, const SpriteMaskStack *mask, UINT uniformSlot,
                    UINT textureSlot) {
  const auto &binding = pass.bindings.at(mask);
  commands_->SetGraphicsRootConstantBufferView(uniformSlot, binding.uniform);
  commands_->SetGraphicsRootDescriptorTable(textureSlot, binding.textures);
}
