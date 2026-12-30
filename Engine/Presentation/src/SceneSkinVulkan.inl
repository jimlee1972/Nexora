// Included by VulkanSurface. Each set lives as long as the device and is rewritten
// only after the frame fence retires both views.
static constexpr std::uint32_t kSkinSetCount =
    kMaxFrames * detail::SceneViewAdmission::kMaximumViews;
using SkinParameters = std::array<std::uint32_t, 3>;
std::array<VkDescriptorSet, kSkinSetCount> skinSets_{};
VkDescriptorSetLayout skinSetLayout_{};
VkDescriptorPool skinPool_{};
VkPipelineLayout skinLayout_{};
VkPipeline skinPipeline_{};
bool skinCompute_{}, skinAttempted_{};

void DestroySkin() noexcept {
  if (skinPipeline_)
    vkDestroyPipeline(device_, skinPipeline_, nullptr);
  if (skinPool_)
    vkDestroyDescriptorPool(device_, skinPool_, nullptr);
  if (skinLayout_)
    vkDestroyPipelineLayout(device_, skinLayout_, nullptr);
  if (skinSetLayout_)
    vkDestroyDescriptorSetLayout(device_, skinSetLayout_, nullptr);
  skinPipeline_ = {};
  skinPool_ = {};
  skinLayout_ = {};
  skinSetLayout_ = {};
}

bool CreateSkin(std::span<const std::uint32_t> words) {
  const VkDescriptorSetLayoutBinding binding{0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1,
                                             VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
  const VkDescriptorSetLayoutCreateInfo setInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
                                                nullptr, 0, 1, &binding};
  if (vkCreateDescriptorSetLayout(device_, &setInfo, nullptr, &skinSetLayout_) != VK_SUCCESS)
    return false;
  const VkPushConstantRange parameters{VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(SkinParameters)};
  const VkPipelineLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
                                              nullptr,
                                              0,
                                              1,
                                              &skinSetLayout_,
                                              1,
                                              &parameters};
  if (vkCreatePipelineLayout(device_, &layoutInfo, nullptr, &skinLayout_) != VK_SUCCESS)
    return false;
  const VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, kSkinSetCount};
  const VkDescriptorPoolCreateInfo poolInfo{
      VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0, kSkinSetCount, 1, &size};
  if (vkCreateDescriptorPool(device_, &poolInfo, nullptr, &skinPool_) != VK_SUCCESS)
    return false;
  std::array<VkDescriptorSetLayout, kSkinSetCount> layouts;
  layouts.fill(skinSetLayout_);
  const VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
                                             nullptr, skinPool_, kSkinSetCount, layouts.data()};
  if (vkAllocateDescriptorSets(device_, &allocate, skinSets_.data()) != VK_SUCCESS)
    return false;
  VkShaderModule module{};
  const VkShaderModuleCreateInfo shader{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, nullptr, 0,
                                        words.size_bytes(), words.data()};
  if (vkCreateShaderModule(device_, &shader, nullptr, &module) != VK_SUCCESS)
    return false;
  VkComputePipelineCreateInfo info{};
  info.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
  info.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
                nullptr,
                0,
                VK_SHADER_STAGE_COMPUTE_BIT,
                module,
                "main",
                nullptr};
  info.layout = skinLayout_;
  const auto status =
      vkCreateComputePipelines(device_, VK_NULL_HANDLE, 1, &info, nullptr, &skinPipeline_);
  vkDestroyShaderModule(device_, module, nullptr);
  return status == VK_SUCCESS;
}

bool RecordSkin(Frame &frame, VkDeviceSize bytes, VkDeviceSize vertexBytes,
                const SkinParameters &parameters) {
  if (!skinPipeline_)
    return false;
  if (frame.compute && !frame.skinDispatched) {
    VkCommandBufferBeginInfo begin{};
    begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (vkResetCommandBuffer(frame.compute, 0) != VK_SUCCESS ||
        vkBeginCommandBuffer(frame.compute, &begin) != VK_SUCCESS)
      return false;
    frame.computing = true;
    if (frame.computeStats) {
      vkCmdResetQueryPool(frame.compute, frame.computeStats, 0, 1);
      vkCmdBeginQuery(frame.compute, frame.computeStats, 0, 0);
    }
    if (frame.timestamps && computeTimestampBits_) {
      vkCmdResetQueryPool(frame.compute, frame.timestamps, 8, 4);
      vkCmdWriteTimestamp(frame.compute, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, frame.timestamps, 8);
    }
  }
  if (!frame.computing && !twoDComputeQueue_)
    return false;
  const auto recorder = frame.computing ? frame.compute : frame.commands;
  const auto set = skinSets_[frame_ * detail::SceneViewAdmission::kMaximumViews + sceneViewSlot_];
  const VkDescriptorBufferInfo buffer{Scene(frame).sceneUpload, 0, bytes};
  VkWriteDescriptorSet write{};
  write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
  write.dstSet = set;
  write.descriptorCount = 1;
  write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
  write.pBufferInfo = &buffer;
  vkUpdateDescriptorSets(device_, 1, &write, 0, nullptr);
  vkCmdBindPipeline(recorder, VK_PIPELINE_BIND_POINT_COMPUTE, skinPipeline_);
  vkCmdBindDescriptorSets(recorder, VK_PIPELINE_BIND_POINT_COMPUTE, skinLayout_, 0, 1, &set, 0,
                          nullptr);
  vkCmdPushConstants(recorder, skinLayout_, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(parameters),
                     parameters.data());
  const auto first = frame.computing ? 10u : 2u;
  const bool sample =
      frame.timestamps && !frame.skinDispatched && (!frame.computing || computeTimestampBits_);
  if (sample)
    vkCmdWriteTimestamp(recorder, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, frame.timestamps, first);
  vkCmdDispatch(recorder, (parameters[0] + 63) / 64, 1, 1);
  if (sample)
    vkCmdWriteTimestamp(recorder, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, frame.timestamps,
                        first + 1);
  frame.skinDispatched = true;
  // The semaphore supplies the memory dependency across queues, including
  // concurrently shared per-view buffers on a distinct compute family.
  if (frame.computing)
    return true;
  const VkBufferMemoryBarrier barrier{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER,
                                      nullptr,
                                      VK_ACCESS_SHADER_WRITE_BIT,
                                      VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT,
                                      VK_QUEUE_FAMILY_IGNORED,
                                      VK_QUEUE_FAMILY_IGNORED,
                                      buffer.buffer,
                                      0,
                                      vertexBytes};
  vkCmdPipelineBarrier(frame.commands, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                       VK_PIPELINE_STAGE_VERTEX_INPUT_BIT, 0, 0, nullptr, 1, &barrier, 0, nullptr);
  return true;
}
