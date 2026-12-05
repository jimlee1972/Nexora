#include "Nexora/GpuSkinning/SynchronizedSkinning.h"

#include <algorithm>
#include <type_traits>
#include <utility>

namespace nexora::gpu_skinning {

static_assert(std::is_nothrow_move_assignable_v<animation::SyncGroup>);

struct SynchronizedSkinningPlayer::State final {
  std::array<animation::PoseGraphClip, 2> clips;
  std::vector<float> mask;
  animation::SyncGroup group;
};

struct SynchronizedSkinningPlayer::Prepared final {
  animation::SyncGroup next;
  SynchronizedSkinningSample sample;
};

SynchronizedSkinningPlayer::SynchronizedSkinningPlayer() = default;
SynchronizedSkinningPlayer::~SynchronizedSkinningPlayer() = default;

bool SynchronizedSkinningPlayer::Bind(std::span<const animation::PoseGraphClip> clips,
                                      std::span<const float> mask) {
  if (clips.size() != 2 || clips.front().skeleton == 0 || mask.empty() ||
      mask.size() > rhi::pose_sampling::MaximumJoints)
    return false;
  std::size_t samples = 0;
  for (const auto &clip : clips) {
    if (clip.skeleton != clips.front().skeleton || clip.poses.JointCount() != mask.size() ||
        !clip.poses.FrameCount())
      return false;
    const auto count = std::size_t(clip.poses.JointCount()) * clip.poses.FrameCount();
    if (count > animation::AnimationPoseStorage::MaximumSamples - samples)
      return false;
    samples += count;
    if (!PackPose(clip.skeleton, clip.poses, 0))
      return false;
  }
  if (!PackPoseBlend(clips.front().skeleton, mask))
    return false;
  const std::array clocks{clips[0].clock, clips[1].clock};
  animation::SyncGroup group;
  if (!group.SetMembers(clocks))
    return false;
  auto next = std::make_unique<State>();
  std::ranges::copy(clips, next->clips.begin());
  std::ranges::sort(next->clips, {}, [](const auto &clip) { return clip.clock.clip; });
  next->mask.assign(mask.begin(), mask.end());
  next->group = std::move(group);
  state_ = std::move(next);
  return true;
}

bool SynchronizedSkinningPlayer::SetWeight(animation::ResourceId clip, float weight) {
  if (!state_ || !state_->group.SetWeight(clip, weight))
    return false;
  const auto member =
      std::ranges::find(state_->clips, clip, [](const auto &entry) { return entry.clock.clip; });
  member->clock.weight = weight;
  return true;
}

bool SynchronizedSkinningPlayer::SetMask(std::span<const float> mask) {
  if (!state_ || mask.size() != state_->mask.size() ||
      !PackPoseBlend(state_->clips[0].skeleton, mask))
    return false;
  std::vector<float> owned(mask.begin(), mask.end());
  state_->mask = std::move(owned);
  return true;
}

void SynchronizedSkinningPlayer::Reset() noexcept { state_.reset(); }

std::unique_ptr<SynchronizedSkinningPlayer::Prepared>
SynchronizedSkinningPlayer::Prepare(double seconds) const {
  if (!state_)
    return {};
  auto next = state_->group;
  const auto clocks = next.Update(seconds);
  if (!clocks)
    return {};
  const auto &a = state_->clips[0];
  const auto &b = state_->clips[1];
  auto primary = PackPose(a.skeleton, a.poses,
                          ((*clocks)[0].time / a.clock.duration) * (a.poses.FrameCount() - 1));
  auto secondary = PackPose(b.skeleton, b.poses,
                            ((*clocks)[1].time / b.clock.duration) * (b.poses.FrameCount() - 1));
  const double total = double(a.clock.weight) + double(b.clock.weight);
  auto blend = PackPoseBlend(a.skeleton, state_->mask, float(double(b.clock.weight) / total));
  if (!primary || !secondary || !blend)
    return {};
  return std::make_unique<Prepared>(Prepared{std::move(next),
                                             {{(*clocks)[0], (*clocks)[1]},
                                              std::move(*primary),
                                              std::move(*secondary),
                                              std::move(*blend)}});
}

std::optional<SynchronizedSkinningSample>
SynchronizedSkinningPlayer::Preview(double seconds) const {
  auto prepared = Prepare(seconds);
  if (!prepared)
    return std::nullopt;
  return std::move(prepared->sample);
}

std::optional<SynchronizedSkinnedFrame>
SynchronizedSkinningPlayer::Update(AnimatedSkinningPass &pass, const PackedAnimatedMesh &mesh,
                                   double seconds) {
  auto prepared = Prepare(seconds);
  if (!prepared)
    return std::nullopt;
  auto &sample = prepared->sample;
  auto result = pass.DispatchBlended(mesh, sample.primary, sample.secondary, sample.blend);
  state_->group = std::move(prepared->next);
  return SynchronizedSkinnedFrame{sample.clocks, std::move(result)};
}

} // namespace nexora::gpu_skinning
