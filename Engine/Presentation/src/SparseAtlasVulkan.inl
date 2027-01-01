// Included in VulkanSurface. Sparse binding may use a different family.
// Only graphics and an eligible Copy queue access the image contents.
detail::SparseAtlasCache sparseAtlases_;
VkQueue sparseQueue_{};
std::array<VkPipeline, 4> tilePipelines_{}, mapPipelines_{};
bool tileAtomics_{};
VkDescriptorSetLayout tileSetLayout_{};
std::array<VkPipelineLayout, 2> mapLayouts_{};
bool EnsureMapLayout(unsigned world) {
  if (!tileAtomics_)
    return false;
  if (mapLayouts_[world])
    return true;
  if (!tileSetLayout_) {
    VkDescriptorSetLayoutBinding binding{0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1,
                                         VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
                                         nullptr, 0, 1, &binding};
    VkDescriptorSetLayout layout{};
    if (vkCreateDescriptorSetLayout(device_, &info, nullptr, &layout) != VK_SUCCESS)
      return false;
    tileSetLayout_ = layout;
  }
  // Keep sets 0..2 and the push range compatible. The next ordinary
  // draw always restores its mask at set 3.
  const VkDescriptorSetLayout layouts[]{uiDescriptorLayout_,
                                        world ? twoDLightingLayout_ : uiDescriptorLayout_,
                                        uiDescriptorLayout_, tileSetLayout_};
  const VkPushConstantRange range{VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                                  16 + sizeof(Visibility::Constants)};
  VkPipelineLayoutCreateInfo info{
      VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 4, layouts, 1, &range};
  VkPipelineLayout layout{};
  if (vkCreatePipelineLayout(device_, &info, nullptr, &layout) != VK_SUCCESS)
    return false;
  mapLayouts_[world] = layout;
  return true;
}
void DestroyTileStorage(Frame &frame) {
  if (frame.tilePool)
    vkDestroyDescriptorPool(device_, frame.tilePool, nullptr);
  if (frame.tileBits)
    vkDestroyBuffer(device_, frame.tileBits, nullptr);
  if (frame.tileMemory)
    FreeMemory(device_, frame.tileMemory, nullptr);
  frame.tilePool = VK_NULL_HANDLE;
  frame.tileSet = VK_NULL_HANDLE;
  frame.tileBits = VK_NULL_HANDLE;
  frame.tileMemory = VK_NULL_HANDLE;
}
bool PrepareTileStorage(Frame &frame) {
  const auto size = Visibility::Bytes(gpuTimingEnabled_);
  if (frame.tileSet) {
    void *data{};
    if (vkMapMemory(device_, frame.tileMemory, 0, size, 0, &data) != VK_SUCCESS)
      return false;
    std::memset(data, 0, size);
    vkUnmapMemory(device_, frame.tileMemory);
    return true;
  }
  VkDescriptorPoolSize poolSize{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1};
  VkDescriptorPoolCreateInfo info{
      VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0, 1, 1, &poolSize};
  VkDescriptorPool pool{};
  if (vkCreateDescriptorPool(device_, &info, nullptr, &pool) != VK_SUCCESS)
    return false;
  frame.tilePool = pool;
  VkDescriptorSetAllocateInfo allocation{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr,
                                         pool, 1, &tileSetLayout_};
  VkDescriptorSet set{};
  if (vkAllocateDescriptorSets(device_, &allocation, &set) != VK_SUCCESS ||
      !StageTextureBuffer(
          size, frame.tileBits, frame.tileMemory, [&](void *p) { std::memset(p, 0, size); },
          VK_BUFFER_USAGE_STORAGE_BUFFER_BIT)) {
    DestroyTileStorage(frame);
    return false;
  }
  VkDescriptorBufferInfo buffer{frame.tileBits, 0, size};
  VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set,     0,      0, 1,
                             VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,      nullptr, &buffer, nullptr};
  vkUpdateDescriptorSets(device_, 1, &write, 0, nullptr);
  frame.tileSet = set;
  return true;
}
void CreateTilePipeline([[maybe_unused]] VkGraphicsPipelineCreateInfo pipeline,
                        [[maybe_unused]] unsigned index) {
#if defined(NEXORA_SPARSE_TILE_SPIRV)
  if (!sparseAtlases_.Supported() || tilePipelines_[index])
    return;
  VkShaderModuleCreateInfo shader{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, nullptr, 0,
                                  sizeof(nexoraSparseTileSpirv), nexoraSparseTileSpirv};
  VkShaderModule fragment{};
  if (vkCreateShaderModule(device_, &shader, nullptr, &fragment) != VK_SUCCESS)
    return;
  auto stages = std::array{pipeline.pStages[0], pipeline.pStages[1]};
  stages[1].module = fragment;
  pipeline.pStages = stages.data();
  auto blend = *pipeline.pColorBlendState;
  std::array<VkPipelineColorBlendAttachmentState, 2> disabled{};
  blend.pAttachments = disabled.data();
  pipeline.pColorBlendState = &blend;
  if (vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &pipeline, nullptr,
                                &tilePipelines_[index]) != VK_SUCCESS)
    tilePipelines_[index] = VK_NULL_HANDLE;
  vkDestroyShaderModule(device_, fragment, nullptr);
  if (!tilePipelines_[index] || !EnsureMapLayout(index / 2))
    return;
  shader.codeSize = sizeof(nexoraSparseMapSpirv);
  shader.pCode = nexoraSparseMapSpirv;
  if (vkCreateShaderModule(device_, &shader, nullptr, &fragment) != VK_SUCCESS)
    return;
  stages[1].module = fragment;
  pipeline.layout = mapLayouts_[index / 2];
  if (vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &pipeline, nullptr,
                                &mapPipelines_[index]) != VK_SUCCESS)
    mapPipelines_[index] = VK_NULL_HANDLE;
  vkDestroyShaderModule(device_, fragment, nullptr);
#endif
}
void DestroyTilePipelines(unsigned first) {
  for (unsigned i = first; i < first + 2; ++i) {
    if (tilePipelines_[i])
      vkDestroyPipeline(device_, tilePipelines_[i], nullptr);
    tilePipelines_[i] = VK_NULL_HANDLE;
    if (mapPipelines_[i])
      vkDestroyPipeline(device_, mapPipelines_[i], nullptr);
    mapPipelines_[i] = VK_NULL_HANDLE;
  }
  auto &layout = mapLayouts_[first / 2];
  if (layout)
    vkDestroyPipelineLayout(device_, layout, nullptr);
  layout = VK_NULL_HANDLE;
}
void ReplayAtlas(Frame &frame, const UiDrawCommand &command) {
  if (command.instanceCount)
    vkCmdDraw(frame.commands, 6, command.instanceCount, 0, command.firstInstance);
  else
    vkCmdDrawIndexed(frame.commands, command.elementCount, 1, command.indexOffset,
                     command.vertexOffset, 0);
}
void ProbeTile(Frame &frame, const UiDrawData &data, const UiDrawCommand &command, bool world,
               bool tracked, const TwoDLightingStyle *style = nullptr) {
  auto &batch = frame.visibility;
  if (gpuTimingEnabled_) {
    auto map = mapPipelines_[(world ? 2 : 0) + (command.instanceCount ? 1 : 0)];
    sparseAtlases_.MapDraw(
        batch, diagnostics_.acquiredFrames, data, command, style, false,
        [&](unsigned index, std::uint64_t id, Visibility::Constants params) {
          if (!map)
            return false;
          if (!batch.replays && !PrepareTileStorage(frame)) {
            batch.storageFailed = true;
            return false;
          }
          const auto layout = mapLayouts_[world];
          vkCmdBindDescriptorSets(frame.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1,
                                  &uiTextures_.at(id).descriptor, 0, nullptr);
          vkCmdBindDescriptorSets(frame.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 3, 1,
                                  &frame.tileSet, 0, nullptr);
          vkCmdBindPipeline(frame.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, map);
          params.rectangle[0] = static_cast<float>(index);
          vkCmdPushConstants(frame.commands, layout,
                             VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 16,
                             sizeof(params), &params);
          ReplayAtlas(frame, command);
          return true;
        });
    if (batch.replays)
      return;
  }
  if (!tracked)
    return;
  auto pipeline = tilePipelines_[(world ? 2 : 0) + (command.instanceCount ? 1 : 0)];
  if (!pipeline)
    return;
  auto constants = sparseAtlases_.Probe(frame.visibility, command);
  if (!constants)
    return;
  const auto id = frame.visibility.draws[frame.visibility.probeIndex - 1].id;
  if (id != command.textureId)
    vkCmdBindDescriptorSets(frame.commands, VK_PIPELINE_BIND_POINT_GRAPHICS,
                            world ? twoDLinearLayout_ : uiPipelineLayout_, 0, 1,
                            &uiTextures_.at(id).descriptor, 0, nullptr);
  const auto mapped = mapPipelines_[(world ? 2 : 0) + (command.instanceCount ? 1 : 0)];
  if (!gpuTimingEnabled_ && mapped && constants->FitsMap() && PrepareTileStorage(frame)) {
    constants->rectangle[0] = 0;
    vkCmdBindDescriptorSets(frame.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, mapLayouts_[world], 3,
                            1, &frame.tileSet, 0, nullptr);
    frame.visibility.mapRecorded = true;
    pipeline = mapped;
  }
  vkCmdBindPipeline(frame.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
  vkCmdPushConstants(frame.commands, world ? twoDLinearLayout_ : uiPipelineLayout_,
                     VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 16,
                     sizeof(*constants), &*constants);
  vkCmdBeginQuery(frame.commands, frame.visibilityPool, frame.visibility.probeIndex, 0);
  ReplayAtlas(frame, command);
  EndVisibility(frame);
}
bool PrepareSparseAtlases(const TwoDLinearDrawData &draw) {
  auto &frame = frames_[frame_];
  return sparseAtlases_.Prepare(
      draw, diagnostics_.acquiredFrames, uiTextures_,
      [&](auto &atlas) { return CreateSparseAtlas(frame, atlas, draw); },
      [&](auto &atlas) {
        return CopySparseAtlas(frame, atlas, uiTextures_.at(atlas.source.textureId), {});
      },
      [&](auto source) { return UploadUiTexture(frame, source, false, 1, false, true); });
}

bool CreateSparseAtlas(Frame &frame, detail::SparseAtlas &atlas, const TwoDLinearDrawData &draw) {
  const auto &item = atlas.source;
  if (item.blockBytes && !bcTextures_)
    return false;
  VkImageCreateInfo desc{};
  desc.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
  desc.imageType = VK_IMAGE_TYPE_2D;
  desc.flags = VK_IMAGE_CREATE_SPARSE_BINDING_BIT | VK_IMAGE_CREATE_SPARSE_RESIDENCY_BIT;
  desc.format = item.blockBytes == 8    ? VK_FORMAT_BC1_RGBA_UNORM_BLOCK
                : item.blockBytes == 16 ? VK_FORMAT_BC3_UNORM_BLOCK
                                        : VK_FORMAT_R8G8B8A8_UNORM;
  desc.extent = {item.width, item.height, 1};
  desc.mipLevels = item.ValidLevels();
  desc.arrayLayers = 1;
  desc.samples = VK_SAMPLE_COUNT_1_BIT;
  desc.tiling = VK_IMAGE_TILING_OPTIMAL;
  desc.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
  const std::uint32_t families[]{queueFamily_, copyFamily_};
  if (copyQueue_ && copyFamily_ != queueFamily_) {
    desc.sharingMode = VK_SHARING_MODE_CONCURRENT;
    desc.queueFamilyIndexCount = 2;
    desc.pQueueFamilyIndices = families;
  }
  std::uint32_t count{};
  vkGetPhysicalDeviceSparseImageFormatProperties(physical_, desc.format, desc.imageType,
                                                 desc.samples, desc.usage, desc.tiling, &count,
                                                 nullptr);
  VkImageFormatProperties limits{};
  if (!count ||
      vkGetPhysicalDeviceImageFormatProperties(physical_, desc.format, desc.imageType, desc.tiling,
                                               desc.usage, desc.flags, &limits) != VK_SUCCESS ||
      item.width > limits.maxExtent.width || item.height > limits.maxExtent.height ||
      desc.mipLevels > limits.maxMipLevels)
    return false;
  auto [slot, inserted] = uiTextures_.try_emplace(item.textureId);
  if (!inserted)
    return false;
  auto &next = slot->second;
  const auto fail = [&]() {
    DestroyTexture(next);
    uiTextures_.erase(slot);
    return false;
  };
  try {
    VkImage image{};
    if (vkCreateImage(device_, &desc, nullptr, &image) != VK_SUCCESS)
      return fail();
    next.image = image;
    next.shared = desc.sharingMode == VK_SHARING_MODE_CONCURRENT;
    next.format = desc.format;
    next.mipLevels = desc.mipLevels;
    next.width = item.width;
    next.height = item.height;
    next.nearest = item.nearest;
    next.immutable = true;
    SparseBindings bindings;
    if (!AllocateSparseAtlas(atlas, draw, next, bindings) ||
        !CreateSampledViews(next, detail::TextureKey::For(item.textureId, false, false)) ||
        !CopySparseAtlas(frame, atlas, next, std::move(bindings)))
      return fail();
  } catch (...) {
    fail();
    throw;
  }
  ++diagnostics_.nativeUiTextureUploads;
  return true;
}

bool AllocateSparseAtlas(detail::SparseAtlas &atlas, const TwoDLinearDrawData &draw,
                         UiTexture &next, SparseBindings &bindings) {
  VkMemoryRequirements memory{};
  vkGetImageMemoryRequirements(device_, next.image, &memory);
  const auto type = FindMemoryType(memory.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
  if (type == UINT32_MAX || !memory.alignment || memory.alignment >= atlas.source.pixels.size())
    return false;
  std::uint32_t count{};
  vkGetImageSparseMemoryRequirements(device_, next.image, &count, nullptr);
  if (!count)
    return false;
  std::vector<VkSparseImageMemoryRequirements> ranges(count);
  vkGetImageSparseMemoryRequirements(device_, next.image, &count, ranges.data());
  bool color{};
  VkDeviceSize offset{};
  for (const auto &range : ranges) {
    const auto &format = range.formatProperties;
    const bool metadata = format.aspectMask == VK_IMAGE_ASPECT_METADATA_BIT;
    if (!metadata) {
      auto tile = format.imageGranularity;
      if (color || format.aspectMask != VK_IMAGE_ASPECT_COLOR_BIT || !range.imageMipTailFirstLod ||
          tile.depth != 1 ||
          !atlas.Begin(draw, tile.width, tile.height, range.imageMipTailFirstLod))
        return false;
      color = true;
      for (unsigned level = atlas.tiledLevels;
           level < next.mipLevels && level < range.imageMipTailFirstLod; ++level) {
        const auto w = std::max(1U, next.width >> level), h = std::max(1U, next.height >> level);
        bindings.tiles.push_back({{VK_IMAGE_ASPECT_COLOR_BIT, level, 0},
                                  {0, 0, 0},
                                  {w, h, 1},
                                  VK_NULL_HANDLE,
                                  offset,
                                  0});
        offset += memory.alignment * ((w + tile.width - 1) / tile.width) *
                  ((h + tile.height - 1) / tile.height);
      }
    }
    if (metadata || range.imageMipTailFirstLod < next.mipLevels) {
      if (!range.imageMipTailSize || range.imageMipTailSize >= atlas.source.pixels.size())
        return false;
      bindings.opaque.push_back(
          {range.imageMipTailOffset, range.imageMipTailSize, VK_NULL_HANDLE, offset,
           metadata ? VkSparseMemoryBindFlags(VK_SPARSE_MEMORY_BIND_METADATA_BIT) : 0U});
      offset +=
          (range.imageMipTailSize + memory.alignment - 1) / memory.alignment * memory.alignment;
    }
    if (offset >= atlas.source.pixels.size())
      return false;
  }
  atlas.pageBytes = memory.alignment;
  atlas.pageOffset = offset / memory.alignment;
  atlas.backingBytes = offset + atlas.pages.capacity * memory.alignment;
  if (!color || atlas.backingBytes >= atlas.source.pixels.size() ||
      atlas.backingBytes > memory.size)
    return false;
  VkMemoryAllocateInfo allocate{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, atlas.backingBytes,
                                type};
  VkDeviceMemory backing{};
  if (AllocateMemory(device_, &allocate, nullptr, &backing) != VK_SUCCESS)
    return false;
  next.memory = backing;
  for (auto &bind : bindings.tiles)
    bind.memory = backing;
  for (auto &bind : bindings.opaque)
    bind.memory = backing;
  return true;
}

bool CopySparseAtlas(Frame &frame, detail::SparseAtlas &atlas, UiTexture &texture,
                     SparseBindings bindings) {
  if (!frame.sparseReady || frame.sparseBindings.size() >= 64)
    return false;
  bindings.image = texture.image;
  const auto append = [&](auto box, unsigned level, VkDeviceMemory memory, VkDeviceSize offset) {
    bindings.tiles.push_back({{VK_IMAGE_ASPECT_COLOR_BIT, level, 0},
                              {static_cast<int>(box.x), static_cast<int>(box.y), 0},
                              {box.width, box.height, 1},
                              memory,
                              offset,
                              0});
  };
  for (const auto &patch : atlas.patches)
    if (!patch.release.Full())
      append(patch.release, patch.releaseLevel, VK_NULL_HANDLE, 0);
  bindings.tiles.reserve(bindings.tiles.size() + atlas.patches.size());
  if (atlas.GrowthBytes())
    texture.extensions.reserve(texture.extensions.size() + 1);
  std::vector<VkBufferImageCopy> copies;
  const auto bytes = atlas.Copies(1, 1, [&](const auto &copy) {
    copies.push_back({copy.offset,
                      0,
                      0,
                      {VK_IMAGE_ASPECT_COLOR_BIT, copy.level, 0, 1},
                      {static_cast<int>(copy.box.x), static_cast<int>(copy.box.y), 0},
                      {copy.box.width, copy.box.height, 1}});
  });
  frame.sparseBindings.reserve(frame.sparseBindings.size() + 1);
  frame.retiredBuffers.reserve(frame.retiredBuffers.size() + 1);
  frame.retiredBufferMemory.reserve(frame.retiredBufferMemory.size() + 1);
  VkBuffer staging{};
  VkDeviceMemory memory{};
  if (!StageTextureBuffer(bytes, staging, memory, [&](void *mapped) { atlas.Write(mapped, 1, 1); }))
    return false;
  if (atlas.GrowthBytes()) {
    VkMemoryRequirements requirements{};
    vkGetImageMemoryRequirements(device_, texture.image, &requirements);
    const auto type =
        FindMemoryType(requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    VkMemoryAllocateInfo allocate{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr,
                                  atlas.GrowthBytes(), type};
    VkDeviceMemory extension{};
    if (type == UINT32_MAX ||
        AllocateMemory(device_, &allocate, nullptr, &extension) != VK_SUCCESS) {
      vkDestroyBuffer(device_, staging, nullptr);
      FreeMemory(device_, memory, nullptr);
      return false;
    }
    texture.extensions.push_back({extension, atlas.pageOffset + atlas.pages.capacity});
  }
  for (const auto &patch : atlas.patches) {
    auto backing = texture.memory;
    const auto page = atlas.pageOffset + patch.page - 1;
    auto local = page;
    for (const auto &block : texture.extensions) {
      if (block.first > page)
        break;
      backing = block.memory;
      local = page - block.first;
    }
    append(patch.region, patch.level, backing, local * atlas.pageBytes);
  }
  frame.sparseBindings.push_back(std::move(bindings));
  frame.retiredBuffers.push_back(staging);
  frame.retiredBufferMemory.push_back(memory);
  // The fixed tail copies in full. Check every dynamic tile before selecting
  // the batch recorder. BindSparseAtlases orders both paths after old readers.
  const bool copy =
      frame.copy &&
      std::ranges::all_of(atlas.patches,
                          [&](const auto &patch) {
                            const auto &box = patch.region;
                            return transferGrid_.Allows(
                                (std::max)(1U, texture.width >> patch.level),
                                (std::max)(1U, texture.height >> patch.level), box.x, box.y,
                                box.width, box.height, atlas.source.blockBytes != 0);
                          }) &&
      BeginTextureCopy(frame);
  frame.sparseCopy = frame.sparseCopy || copy;
  const auto commands = copy ? frame.copy : frame.commands;
  VkImageMemoryBarrier barrier{};
  barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
  barrier.srcAccessMask = copy || atlas.live.empty() ? 0 : VK_ACCESS_SHADER_READ_BIT;
  barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
  barrier.oldLayout =
      atlas.live.empty() ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
  barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
  barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  barrier.image = texture.image;
  barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0,
                              atlas.live.empty() ? texture.mipLevels : atlas.tiledLevels, 0, 1};
  vkCmdPipelineBarrier(
      commands, copy ? VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT : VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
      VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
  vkCmdCopyBufferToImage(commands, staging, texture.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                         static_cast<std::uint32_t>(copies.size()), copies.data());
  barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
  barrier.dstAccessMask = copy ? 0 : VK_ACCESS_SHADER_READ_BIT;
  barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
  barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
  vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT,
                       copy ? VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT
                            : VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                       0, 0, nullptr, 0, nullptr, 1, &barrier);
  atlas.independentCopy = copy;
  return true;
}

// Sparse queue submissions have no implicit dependency on earlier graphics
// reads, even for a single queue. Bracket the complete batch with GPU signals.
bool BindSparseAtlases(const Frame &frame) {
  std::array<VkSparseImageMemoryBindInfo, 64> images{};
  std::array<VkSparseImageOpaqueMemoryBindInfo, 64> opaque{};
  VkBindSparseInfo bind{};
  bind.sType = VK_STRUCTURE_TYPE_BIND_SPARSE_INFO;
  for (const auto &entry : frame.sparseBindings) {
    images[bind.imageBindCount++] = {entry.image, static_cast<std::uint32_t>(entry.tiles.size()),
                                     entry.tiles.data()};
    if (!entry.opaque.empty())
      opaque[bind.imageOpaqueBindCount++] = {
          entry.image, static_cast<std::uint32_t>(entry.opaque.size()), entry.opaque.data()};
  }
  bind.pImageBinds = images.data();
  bind.pImageOpaqueBinds = opaque.data();
  bind.waitSemaphoreCount = bind.signalSemaphoreCount = 1;
  bind.pWaitSemaphores = &frame.sparseAfter;
  bind.pSignalSemaphores = &frame.sparseReady;
  VkSubmitInfo after{};
  after.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
  after.signalSemaphoreCount = 1;
  after.pSignalSemaphores = &frame.sparseAfter;
  return vkQueueSubmit(queue_, 1, &after, VK_NULL_HANDLE) == VK_SUCCESS &&
         vkQueueBindSparse(sparseQueue_, 1, &bind, VK_NULL_HANDLE) == VK_SUCCESS;
}
