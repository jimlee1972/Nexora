// Included inside MetalSurface. setFragmentBytes copies this bounded 528-byte uniform into
// the encoder; the existing immutable texture cache/slot retirements retain sampled images.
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
bool EnsureSpriteMaskFallback() {
  if (!uiTextures_.empty())
    return true;
  static constexpr std::byte white[]{std::byte{255}, std::byte{255}, std::byte{255},
                                     std::byte{255}};
  return UploadUiTexture({UINT64_MAX - 1, 1, 1, 4, white, true, true});
}
void BindSpriteMask(id<MTLRenderCommandEncoder> encoder, const SpriteMaskStack *stack) {
  const auto constants = SpriteMaskUniform(stack);
  [encoder setFragmentBytes:&constants length:sizeof(constants) atIndex:2];
  [encoder setFragmentSamplerState:uiSampler_ atIndex:4];
  [encoder setFragmentSamplerState:uiNearestSampler_ atIndex:5];
  for (unsigned i = 0; i < kMaximumSpriteMaskLayers; ++i) {
    const auto texture = stack && i < stack->count ? uiTextures_.at(stack->textures[i])
                                                   : uiTextures_.begin()->second;
    [encoder setFragmentTexture:texture atIndex:8 + i];
  }
}
