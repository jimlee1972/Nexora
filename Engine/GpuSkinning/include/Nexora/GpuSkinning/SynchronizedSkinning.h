#pragma once

#include "Nexora/Animation/PoseGraph.h"
#include "Nexora/GpuSkinning/AnimatedSkinning.h"

#include <array>

namespace nexora::gpu_skinning {

// Stable ascending clip-ID order, independent of the current clock leader.
struct SynchronizedSkinningSample final {
  std::array<animation::SyncGroupSample, 2> clocks;
  PackedPoseSampling primary;
  PackedPoseSampling secondary;
  PackedPoseBlend blend;
};

struct SynchronizedSkinnedFrame final {
  std::array<animation::SyncGroupSample, 2> clocks;
  std::unique_ptr<AnimatedMesh> mesh;
};

// Owns two compressed clips, masks and visual clocks. Caller serialized; no CPU pose decoding,
// gameplay events, root-motion or world-transform authority. Pass/device lifetime is unchanged.
class NEXORA_GPU_SKINNING_API SynchronizedSkinningPlayer final {
public:
  SynchronizedSkinningPlayer();
  ~SynchronizedSkinningPlayer();
  SynchronizedSkinningPlayer(const SynchronizedSkinningPlayer &) = delete;
  SynchronizedSkinningPlayer &operator=(const SynchronizedSkinningPlayer &) = delete;
  bool Bind(std::span<const animation::PoseGraphClip> clips, std::span<const float> mask);
  bool SetWeight(animation::ResourceId clip, float weight);
  bool SetMask(std::span<const float> mask);
  void Reset() noexcept;
  // Builds owning upload packets without advancing this player's clocks.
  [[nodiscard]] std::optional<SynchronizedSkinningSample> Preview(double seconds) const;
  // Invalid/unbound/all-zero weights return nullopt. Native errors propagate; clocks publish only
  // after DispatchBlended returns an owning result. A failed dispatch never consumes visual time.
  [[nodiscard]] std::optional<SynchronizedSkinnedFrame>
  Update(AnimatedSkinningPass &pass, const PackedAnimatedMesh &mesh, double seconds);

private:
  struct State;
  struct Prepared;
  [[nodiscard]] std::unique_ptr<Prepared> Prepare(double seconds) const;
  std::unique_ptr<State> state_;
};

} // namespace nexora::gpu_skinning
