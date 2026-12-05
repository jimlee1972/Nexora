#pragma once

#include "Nexora/Animation/Pose.h"

namespace nexora::animation {
struct AdditivePoseLayer final {
  std::uint64_t id{};
  AnimationPoseStorage poses;
  std::vector<JointPose> reference;
  // Empty means one at every joint. Joint order and skeleton correspondence are authored.
  std::vector<float> mask;
};
struct AdditivePoseSample final {
  std::uint64_t layer{};
  double frame{};
  float weight{1};
};

// Owning, stateless CPU evaluation over caller-provided base poses and sample coordinates.
// No clocks, skeleton hierarchy, root-motion/event authority, Runtime or GPU dependencies.
class NEXORA_ANIMATION_API AdditivePoseMixer final {
public:
  static constexpr std::size_t MaximumLayers = 16;
  static constexpr std::size_t MaximumSamples = AnimationPoseStorage::MaximumSamples;
  AdditivePoseMixer() = default;
  AdditivePoseMixer(const AdditivePoseMixer &) = default;
  AdditivePoseMixer &operator=(const AdditivePoseMixer &other);
  AdditivePoseMixer(AdditivePoseMixer &&other) noexcept;
  AdditivePoseMixer &operator=(AdditivePoseMixer &&other) noexcept;
  // Copies clips, references and masks in authored composition order. Failure preserves binding.
  bool Bind(std::uint64_t skeleton, std::span<const AdditivePoseLayer> layers);
  // Unlisted layers are inactive. Sample order cannot change authored composition order.
  // Unknown/duplicate IDs, invalid frames/weights/poses or unrepresentable results reject all.
  [[nodiscard]] std::optional<std::vector<JointPose>>
  Evaluate(std::uint64_t skeleton, std::span<const JointPose> base,
           std::span<const AdditivePoseSample> samples = {}) const;
  [[nodiscard]] std::uint64_t Skeleton() const noexcept { return skeleton_; }
  [[nodiscard]] std::uint32_t JointCount() const noexcept { return joints_; }
  [[nodiscard]] std::size_t LayerCount() const noexcept { return layers_.size(); }

private:
  std::uint64_t skeleton_{};
  std::uint32_t joints_{};
  std::vector<AdditivePoseLayer> layers_;
};
} // namespace nexora::animation
