#pragma once

#include "Nexora/RHI/TextureSource.h"
#include <functional>
#include <optional>
#include <utility>

namespace nexora::rhi {

// Indices are stable across epochs, native handles are not.
struct RestoredResources {
  std::vector<BufferHandle> buffers;
  std::vector<TextureHandle> textures;
  std::vector<PipelineHandle> pipelines;
};
// Owned CPU inputs for a fresh device. Discard the entire candidate on error.
struct ResourcePlan {
  struct Buffer {
    BufferDescriptor descriptor;
    std::vector<std::byte> initial;
  };
  struct Texture {
    TextureDescriptor descriptor;
    std::vector<std::byte> rgba;
    // Empty for ordinary textures, own index for a heap root, earlier root for an alias.
    std::optional<std::size_t> heap;
    TextureEncoding encoding{TextureEncoding::Raw};
    void Validate() const {
      if (heap || descriptor.initial_state != ResourceState::ShaderRead)
        throw std::invalid_argument("expected ordinary shader texture");
      if (encoding == TextureEncoding::Raw)
        Device::ColorPitch(descriptor, rgba.size());
      else
        detail::CheckBlocks(descriptor, encoding, rgba.size());
    }
    std::span<const std::byte> Pixels(std::vector<std::byte> &scratch) const {
      Validate();
      if (encoding == TextureEncoding::Raw)
        return rgba;
      scratch = detail::ExpandBlocks(descriptor, encoding, rgba);
      return scratch;
    }
    void Write(Device &device, TextureHandle handle) const {
      std::vector<std::byte> scratch;
      auto pixels = Pixels(scratch);
      const auto pitch = Device::ColorPitch(descriptor, pixels.size());
      if (descriptor.format == TextureFormat::Rgba16Float)
        device.WriteTextureRgba16Float(handle, pixels, pitch);
      else
        device.WriteTextureRgba8(handle, pixels, pitch);
    }
  };
  std::vector<Buffer> buffers;
  std::vector<Texture> textures;
  std::vector<PipelineDescriptor> pipelines;
  // Replay deterministic GPU producers against the replacement handles before publication.
  std::function<void(CommandList &, const RestoredResources &)> regenerate;

  [[nodiscard]] std::unique_ptr<RestoredResources> operator()(Device &device) const {
    auto result = std::make_unique<RestoredResources>();
    for (const auto &item : buffers) {
      if (item.initial.size() > item.descriptor.size)
        throw std::invalid_argument("initial buffer content exceeds capacity");
      auto buffer = device.CreateBuffer(item.descriptor);
      if (!buffer.IsValid())
        throw std::runtime_error("invalid restored buffer");
      if (!item.initial.empty())
        device.WriteBuffer(buffer, 0, item.initial);
      result->buffers.push_back(buffer);
    }
    for (const auto &item : textures) {
      const auto &desc = item.descriptor;
      const auto index = result->textures.size();
      TextureHandle texture;
      if (item.heap) {
        const auto root = *item.heap;
        if (item.encoding != TextureEncoding::Raw || root > index || textures[root].heap != root ||
            !item.rgba.empty() || desc.initial_state != ResourceState::Undefined ||
            textures[root].descriptor.width != desc.width ||
            textures[root].descriptor.height != desc.height ||
            textures[root].descriptor.format != desc.format)
          throw std::invalid_argument("invalid recovery alias group");
        texture = device.CreateHeapTexture(desc, root == index ? TextureHandle{}
                                                               : result->textures[root]);
      } else {
        texture = device.CreateTexture(desc);
        if (!item.rgba.empty() || item.encoding != TextureEncoding::Raw)
          item.Write(device, texture);
      }
      if (!texture.IsValid())
        throw std::runtime_error("invalid restored texture");
      result->textures.push_back(texture);
    }
    for (const auto &descriptor : pipelines) {
      auto pipeline = device.CreatePipeline(descriptor);
      if (!pipeline.IsValid())
        throw std::runtime_error("invalid restored pipeline");
      result->pipelines.push_back(pipeline);
    }
    if (regenerate) {
      auto commands = device.CreateCommandList(QueueType::Graphics);
      if (!commands)
        throw std::runtime_error("missing regeneration command list");
      regenerate(*commands, *result);
      (void)device.Submit(*commands);
    }
    return result;
  }
};

// Coordinator only. The factory owns its inputs and must rebuild every dependent cache.
// Scope command lists and execution owners inside the replayable operation.
template <class Resources = RestoredResources> class DeviceSession final {
  using Builder = std::function<std::unique_ptr<Resources>(Device &)>;
  Backend backend_;
  DeviceCreationOptions options_;
  Builder build_;
  std::unique_ptr<Device> device_;
  std::unique_ptr<Resources> resources_;
  std::uint64_t epoch_{};
  bool active_{};

  struct Guard {
    bool &active;
    explicit Guard(bool &busy) : active(busy) {
      if (active)
        throw std::logic_error("recursive device session operation");
      active = true;
    }
    ~Guard() { active = false; }
  };
  void Close() noexcept {
    if (device_) {
      try {
        device_->WaitIdle();
      } catch (...) { /* native teardown owns uncertain submissions */
      }
    }
    resources_.reset();
    device_.reset();
  }
  void Open() {
    if (epoch_ == UINT64_MAX)
      throw std::overflow_error("device epoch exhausted");
    auto device = CreateDeviceWithOptions(backend_, options_);
    auto resources = build_(*device);
    if (!resources)
      throw std::runtime_error("resource rebuild returned no resources");
    device->WaitIdle();
    if (device->RequiresRecreation())
      throw DeviceLostError("device failed while restoring resources");
    device_ = std::move(device);
    resources_ = std::move(resources);
    ++epoch_;
  }

public:
  DeviceSession(Backend backend, DeviceCreationOptions options, Builder build)
      : backend_(backend), options_(options), build_(std::move(build)) {
    Open();
  }
  ~DeviceSession() { Close(); }
  DeviceSession(const DeviceSession &) = delete;
  DeviceSession &operator=(const DeviceSession &) = delete;
  std::uint64_t Epoch() const noexcept { return epoch_; }
  bool Online() const noexcept { return device_ != nullptr; }
  // Release old quota before constructing a replacement. A failed rebuild stays offline.
  void Rebuild() {
    Guard guard(active_);
    Close();
    Open();
  }
  // At most one replacement per call. Never retry an unrelated error on a healthy device.
  template <class Operation> void Execute(Operation &&operation) {
    Guard guard(active_);
    if (!device_)
      throw std::logic_error("offline device session requires Rebuild");
    for (unsigned attempt = 0;; ++attempt) {
      try {
        if (device_->RequiresRecreation())
          throw DeviceLostError("device lost before recording");
        operation(*device_, *resources_);
        if (device_->RequiresRecreation())
          throw DeviceLostError("device lost after recording");
        return;
      } catch (const DeviceLostError &) {
        Close();
        if (attempt)
          throw;
      } catch (...) {
        if (!device_->RequiresRecreation())
          throw;
        Close();
        if (attempt)
          throw;
      }
      Open();
    }
  }
};
} // namespace nexora::rhi
