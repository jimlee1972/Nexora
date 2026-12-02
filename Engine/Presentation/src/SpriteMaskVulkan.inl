// Included inside VulkanSurface after Frame/UiTexture. Pass storage is retired with its fence.
VkDescriptorSetLayout spriteMaskLayout_{};
bool CreateSpriteMaskLayout() {
  if (spriteMaskLayout_)
    return true;
  const VkDescriptorSetLayoutBinding bindings[]{
      {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
      {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, kMaximumSpriteMaskLayers,
       VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};
  const VkDescriptorSetLayoutCreateInfo create{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
                                               nullptr, 0, 2, bindings};
  return vkCreateDescriptorSetLayout(device_, &create, nullptr, &spriteMaskLayout_) == VK_SUCCESS;
}
void DestroySpriteMaskPass(SpriteMaskPass &pass) {
  if (pass.pool)
    vkDestroyDescriptorPool(device_, pass.pool, nullptr);
  if (pass.buffer)
    vkDestroyBuffer(device_, pass.buffer, nullptr);
  if (pass.memory)
    vkFreeMemory(device_, pass.memory, nullptr);
  pass = {};
}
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
SpriteMaskPass *CreateSpriteMaskPass(Frame &frame, std::span<const UiDrawCommand> commands) {
  if (frame.spriteMasks.size() >= 2 || !CreateSpriteMaskLayout())
    return nullptr;
  if (uiTextures_.empty()) {
    static constexpr std::byte white[]{std::byte{255}, std::byte{255}, std::byte{255},
                                       std::byte{255}};
    if (!UploadUiTexture(frame, {UINT64_MAX - 1, 1, 1, 4, white, true, true}))
      return nullptr;
  }
  SpriteMaskPass pass;
  pass.descriptors.emplace(nullptr, VK_NULL_HANDLE);
  for (const auto &command : commands)
    if (command.spriteMask)
      pass.descriptors.emplace(command.spriteMask.get(), VK_NULL_HANDLE);
  const auto count = static_cast<std::uint32_t>(pass.descriptors.size());
  if (count > kMaximumSpriteMaskStacks + 1)
    return nullptr;
  const auto fail = [&]() -> SpriteMaskPass * {
    DestroySpriteMaskPass(pass);
    return nullptr;
  };
  VkPhysicalDeviceProperties properties{};
  vkGetPhysicalDeviceProperties(physical_, &properties);
  const auto alignment = properties.limits.minUniformBufferOffsetAlignment;
  const VkDeviceSize stride =
      ((sizeof(SpriteMaskConstants) + alignment - 1) / alignment) * alignment;
  const VkDeviceSize bytes = stride * count;
  VkBufferCreateInfo buffer{};
  buffer.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
  buffer.size = bytes;
  buffer.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
  buffer.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  if (vkCreateBuffer(device_, &buffer, nullptr, &pass.buffer) != VK_SUCCESS)
    return fail();
  VkMemoryRequirements requirements{};
  vkGetBufferMemoryRequirements(device_, pass.buffer, &requirements);
  const auto type =
      FindMemoryType(requirements.memoryTypeBits,
                     VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
  const VkMemoryAllocateInfo allocate{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr,
                                      requirements.size, type};
  if (type == UINT32_MAX ||
      vkAllocateMemory(device_, &allocate, nullptr, &pass.memory) != VK_SUCCESS ||
      vkBindBufferMemory(device_, pass.buffer, pass.memory, 0) != VK_SUCCESS)
    return fail();
  const VkDescriptorPoolSize sizes[]{
      {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, count},
      {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, count * kMaximumSpriteMaskLayers}};
  const VkDescriptorPoolCreateInfo pool{
      VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0, count, 2, sizes};
  if (vkCreateDescriptorPool(device_, &pool, nullptr, &pass.pool) != VK_SUCCESS)
    return fail();
  std::vector<VkDescriptorSetLayout> layouts(count, spriteMaskLayout_);
  std::vector<VkDescriptorSet> sets(count);
  const VkDescriptorSetAllocateInfo descriptor{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
                                               nullptr, pass.pool, count, layouts.data()};
  if (vkAllocateDescriptorSets(device_, &descriptor, sets.data()) != VK_SUCCESS)
    return fail();
  void *mapped{};
  if (vkMapMemory(device_, pass.memory, 0, bytes, 0, &mapped) != VK_SUCCESS)
    return fail();
  std::size_t index{};
  for (auto &[mask, set] : pass.descriptors) {
    set = sets[index];
    const auto constants = SpriteMaskUniform(mask);
    std::memcpy(static_cast<std::byte *>(mapped) + index * stride, &constants, sizeof(constants));
    const VkDescriptorBufferInfo uniform{pass.buffer, index * stride, sizeof(constants)};
    std::array<VkDescriptorImageInfo, kMaximumSpriteMaskLayers> images{};
    for (unsigned layer = 0; layer < kMaximumSpriteMaskLayers; ++layer) {
      const auto &texture = mask && layer < mask->count ? uiTextures_.at(mask->textures[layer])
                                                        : uiTextures_.begin()->second;
      images[layer] = {texture.nearest ? uiNearestSampler_ : uiSampler_, texture.view,
                       VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    }
    VkWriteDescriptorSet writes[2]{};
    writes[0].sType = writes[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[0].dstSet = writes[1].dstSet = set;
    writes[0].dstBinding = 0;
    writes[0].descriptorCount = 1;
    writes[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    writes[0].pBufferInfo = &uniform;
    writes[1].dstBinding = 1;
    writes[1].descriptorCount = kMaximumSpriteMaskLayers;
    writes[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    writes[1].pImageInfo = images.data();
    vkUpdateDescriptorSets(device_, 2, writes, 0, nullptr);
    ++index;
  }
  vkUnmapMemory(device_, pass.memory);
  frame.spriteMasks.push_back(std::move(pass));
  return &frame.spriteMasks.back();
}
void BindSpriteMask(VkCommandBuffer commands, VkPipelineLayout layout, const SpriteMaskPass &pass,
                    const SpriteMaskStack *stack) {
  const auto set = pass.descriptors.at(stack);
  vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 3, 1, &set, 0,
                          nullptr);
}
