// Included in VulkanSurface. Only optimal, sampled images share a page.
// Image lifetime, view lifetime and the placement travel together until the
// owning graphics fence completes, including resize and failed submissions.
void DestroyTexture(UiTexture &texture) {
  if (texture.descriptor)
    vkFreeDescriptorSets(device_, uiDescriptorPool_, 1, &texture.descriptor);
  if (texture.srgbView)
    vkDestroyImageView(device_, texture.srgbView, nullptr);
  if (texture.view)
    vkDestroyImageView(device_, texture.view, nullptr);
  if (texture.image)
    vkDestroyImage(device_, texture.image, nullptr);
  if (texture.memory)
    FreeMemory(device_, texture.memory, nullptr);
  for (const auto &block : texture.extensions)
    FreeMemory(device_, block.memory, nullptr);
  texture = {};
}

Pages::Slice AllocateTexture(detail::TextureKey key, std::uint32_t type,
                             const VkMemoryRequirements &requirements) {
  return texturePages_.Allocate(
      key, type, requirements.size, requirements.alignment, gpuMemory_.Usage(),
      [&](TextureHeap &page, VkDeviceSize capacity) -> std::uint64_t {
        if (!gpuMemory_.Reserve(capacity, page.charge, sampledTypes_[type]))
          return 0;
        const VkMemoryAllocateInfo allocate{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr,
                                            capacity, type};
        VkDeviceMemory memory{};
        if (vkAllocateMemory(device_, &allocate, nullptr, &memory) != VK_SUCCESS)
          return 0;
        page.device = device_;
        page.memory = memory;
        return page.charge->id;
      });
}

bool CreateSampledImage(UiTexture &out, detail::TextureKey key) {
  const bool moving = !!out.slice;
  const bool dual = key.domain == detail::TextureKey::Scene;
  bool pack = canQueryDedicated_ && gpuMemory_.Enabled() &&
              (key.domain != detail::TextureKey::Sprite || out.immutable);
  const std::uint32_t families[]{queueFamily_, copyFamily_};
  VkImageCreateInfo desc{};
  desc.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
  desc.imageType = VK_IMAGE_TYPE_2D;
  desc.flags = dual ? VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT : 0;
  desc.format = out.format;
  desc.extent = {out.width, out.height, 1};
  desc.mipLevels = out.mipLevels;
  desc.arrayLayers = 1;
  desc.samples = VK_SAMPLE_COUNT_1_BIT;
  desc.tiling = VK_IMAGE_TILING_OPTIMAL;
  desc.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
  if (pack) {
    VkFormatProperties properties{};
    vkGetPhysicalDeviceFormatProperties(physical_, desc.format, &properties);
    pack = (properties.optimalTilingFeatures & VK_FORMAT_FEATURE_TRANSFER_SRC_BIT) != 0;
    if (pack)
      desc.usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
  }
  if (out.shared) {
    desc.sharingMode = VK_SHARING_MODE_CONCURRENT;
    desc.queueFamilyIndexCount = 2;
    desc.pQueueFamilyIndices = families;
  }
  VkImage image{};
  if (vkCreateImage(device_, &desc, nullptr, &image) != VK_SUCCESS) {
    if (!pack || moving)
      return false;
    pack = false;
    desc.usage &= ~VkImageUsageFlags(VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
    if (vkCreateImage(device_, &desc, nullptr, &image) != VK_SUCCESS)
      return false;
  }
  out.image = image;
  VkMemoryRequirements requirements{};
  VkMemoryDedicatedRequirements dedicated{};
  dedicated.sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS;
  if (canQueryDedicated_) {
    const VkImageMemoryRequirementsInfo2 info{VK_STRUCTURE_TYPE_IMAGE_MEMORY_REQUIREMENTS_INFO_2,
                                              nullptr, image};
    VkMemoryRequirements2 result{};
    result.sType = VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2;
    result.pNext = &dedicated;
    vkGetImageMemoryRequirements2(device_, &info, &result);
    requirements = result.memoryRequirements;
  } else
    vkGetImageMemoryRequirements(device_, image, &requirements);
  const auto type =
      FindMemoryType(requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
  if (type == UINT32_MAX)
    return false;
  const bool separate =
      dedicated.requiresDedicatedAllocation || dedicated.prefersDedicatedAllocation;
  if (moving) {
    if (!pack || separate || out.slice->page->type != type ||
        requirements.size > out.slice->bytes || !requirements.alignment ||
        out.slice->offset % requirements.alignment)
      return false;
  } else if (pack && !separate)
    out.slice = AllocateTexture(key, type, requirements);
  if (out.slice) {
    if (vkBindImageMemory(device_, image, out.slice->page->backing.memory, out.slice->offset) !=
        VK_SUCCESS)
      return false;
  } else {
    const VkMemoryDedicatedAllocateInfo ownership{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO,
                                                  nullptr, image, VK_NULL_HANDLE};
    const VkMemoryAllocateInfo allocate{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
                                        separate ? &ownership : nullptr, requirements.size, type};
    VkDeviceMemory memory{};
    if (AllocateMemory(device_, &allocate, nullptr, &memory) != VK_SUCCESS)
      return false;
    out.memory = memory;
    if (vkBindImageMemory(device_, image, memory, 0) != VK_SUCCESS)
      return false;
  }
  return CreateSampledViews(out, key);
}
bool CreateSampledViews(UiTexture &out, detail::TextureKey key) {
  const bool dual = key.domain == detail::TextureKey::Scene;
  VkImageViewCreateInfo view{};
  view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
  view.image = out.image;
  view.viewType = VK_IMAGE_VIEW_TYPE_2D;
  view.format = out.format;
  view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, out.mipLevels, 0, 1};
  VkImageView handle{};
  if (vkCreateImageView(device_, &view, nullptr, &handle) != VK_SUCCESS)
    return false;
  out.view = handle;
  if (dual) {
    view.format = VK_FORMAT_R8G8B8A8_SRGB;
    if (vkCreateImageView(device_, &view, nullptr, &handle) != VK_SUCCESS)
      return false;
    out.srgbView = handle;
  }
  VkDescriptorSetAllocateInfo allocation{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr,
                                         uiDescriptorPool_, 1, &uiDescriptorLayout_};
  VkDescriptorSet descriptor{};
  if (vkAllocateDescriptorSets(device_, &allocation, &descriptor) != VK_SUCCESS)
    return false;
  out.descriptor = descriptor;
  const VkDescriptorImageInfo imageInfo{
      key.domain == detail::TextureKey::Sprite && out.nearest ? uiNearestSampler_ : uiSampler_,
      out.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
  VkWriteDescriptorSet write{};
  write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
  write.dstSet = descriptor;
  write.descriptorCount = 1;
  write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
  write.pImageInfo = &imageInfo;
  vkUpdateDescriptorSets(device_, 1, &write, 0, nullptr);
  return true;
}
UiTexture *CurrentTexture(const Pages::Slice &slice) {
  auto &textures = slice->key.domain == detail::TextureKey::Sprite   ? uiTextures_
                   : slice->key.domain == detail::TextureKey::Linear ? linearSceneTextures_
                                                                     : sceneTextures_;
  const auto it = textures.find(slice->key.id);
  return it != textures.end() && it->second.slice == slice ? &it->second : nullptr;
}

void CompactTextures(Frame &frame, Pages::Clock::duration meshTime) {
  texturePages_.BeginFrame(
      meshTime, [&](const auto &slice) { return CurrentTexture(slice) != nullptr; },
      [&](const auto &source, const auto &destination) {
        auto &live = *CurrentTexture(source);
        std::array<VkImageCopy, 32> regions{};
        if (live.mipLevels > regions.size())
          return false;
        frame.retiredTextures.reserve(frame.retiredTextures.size() + 1);
        UiTexture next;
        next.width = live.width;
        next.height = live.height;
        next.format = live.format;
        next.mipLevels = live.mipLevels;
        next.nearest = live.nearest;
        next.immutable = live.immutable;
        next.shared = live.shared;
        next.slice = destination;
        if (!CreateSampledImage(next, source->key)) {
          DestroyTexture(next);
          return false;
        }
        frame.retiredTextures.push_back(live);
        VkImageMemoryBarrier barriers[2]{};
        auto &from = barriers[0];
        from.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        from.srcAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
        from.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
        from.oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        from.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        from.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        from.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        from.image = live.image;
        from.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, live.mipLevels, 0, 1};
        auto &to = barriers[1];
        to = from;
        to.image = next.image;
        to.srcAccessMask = 0;
        to.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        to.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        to.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        vkCmdPipelineBarrier(frame.commands, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                             VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 2,
                             barriers);
        for (std::uint32_t i = 0; i < live.mipLevels; ++i) {
          auto &copy = regions[i];
          copy.srcSubresource = copy.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, i, 0, 1};
          copy.extent = {std::max(1U, live.width >> i), std::max(1U, live.height >> i), 1};
        }
        vkCmdCopyImage(frame.commands, live.image, from.newLayout, next.image, to.newLayout,
                       live.mipLevels, regions.data());
        to.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        to.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        to.oldLayout = to.newLayout;
        to.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        vkCmdPipelineBarrier(frame.commands, VK_PIPELINE_STAGE_TRANSFER_BIT,
                             VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                             &to);
        live = std::move(next);
        return true;
      });
}
