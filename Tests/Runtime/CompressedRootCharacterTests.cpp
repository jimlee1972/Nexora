#include "Nexora/AnimationIntegration/AuthoredCharacterStateMachine.h"
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <numbers>
#include <stdexcept>
using namespace nexora;
using namespace nexora::animation;
using namespace nexora::animation::integration;
using namespace nexora::runtime;
namespace {
void Require(bool ok, const char *message) {
  if (!ok)
    throw std::runtime_error(message);
}
void Near(double actual, double expected) {
  Require(std::isfinite(actual) && std::abs(actual - expected) <= 2e-5 * (1 + std::abs(expected)),
          "compressed-root actual motor displacement differs");
}
const std::array<std::int32_t, 2> Parents{-1, 0};
const std::array<math::Matrix4, 2> Inverse{};
AuthoredCharacterClip Clip(std::uint64_t id, bool loop, unsigned frames = 5) {
  AuthoredCharacterClip clip;
  clip.id = id;
  clip.duration = 1;
  clip.looping = loop;
  clip.root_source = AuthoredRootSource::CompressedPoseTranslation;
  std::vector<JointPose> source(frames * 2);
  for (unsigned f = 0; f < frames; ++f) {
    const float t = frames == 1 ? 0 : float(f) / float(frames - 1);
    source[f * 2].translation = {100 + (id == 2 ? -3 * t * t : 2 * t), 3, 0};
    source[f * 2 + 1].translation = {0, 1 + t, 0};
  }
  Require(clip.poses.Build(2, source), "owned compressed character input");
  ClipEventTrack events;
  const std::array keys{ClipEventKey{.25, 1, 77}, ClipEventKey{.75, 2, 88}};
  Require(events.Build(1, loop, keys), "existing event authority");
  clip.events = events;
  return clip;
}
bool Bind(AuthoredCharacterPlayer &player, std::span<const AuthoredCharacterClip> clips,
          std::uint64_t generation = 1) {
  return player.Bind(generation, 77, Parents, Inverse, clips);
}
std::vector<AuthoredCharacterClip> Reference(std::span<const AuthoredCharacterClip> clips) {
  std::vector<AuthoredCharacterClip> result(clips.begin(), clips.end());
  for (auto &clip : result) {
    std::vector<RootTranslationKey> keys;
    for (unsigned f = 0; f < clip.poses.FrameCount(); ++f)
      keys.push_back({double(f) / (clip.poses.FrameCount() - 1),
                      clip.poses.Sample(f).value().front().translation});
    RootTranslationTrack root;
    Require(root.Build(1, keys), "independent existing authored-track reference");
    clip.root = root;
    clip.root_source = AuthoredRootSource::SeparateTrack;
  }
  return result;
}
void Floor(PhysicsWorld &world) {
  Require(world.AddBody({1, {-10000, -1, -10000}, {10000, 0, 10000}, false, false, {}}),
          "real supporting collision floor");
}
void Same(const AuthoredCharacterFrame &a, const AuthoredCharacterFrame &b,
          const CharacterState &actor, const CharacterState &reference) {
  Require(a.tick == b.tick && a.clip == b.clip && a.clip_seconds == b.clip_seconds &&
              a.events == b.events && a.switched == b.switched && a.completed == b.completed &&
              a.streaming_pending == b.streaming_pending &&
              a.pose.skinning_matrices == b.pose.skinning_matrices &&
              a.world_root_motion == b.world_root_motion && actor.position == reference.position &&
              actor.velocity == reference.velocity && actor.ground == reference.ground,
          "compressed extraction preserves existing actual playback/motor/event/history semantics");
  Require(a.pose.root_motion.x == 0 && a.pose.root_motion.y == 0 && a.pose.root_motion.z == 0 &&
              a.pose.joints[0].translation.x == 0 && a.pose.joints[0].translation.y == 0 &&
              a.pose.joints[0].translation.z == 0,
          "visual root stays in place and cannot apply movement a second time");
}
void ReplayAndOwnership() {
  std::vector<AuthoredCharacterClip> clips{Clip(1, true), Clip(2, false)};
  auto manual = Reference(clips);
  AuthoredCharacterPlayer player, reference;
  Require(Bind(player, clips) && Bind(reference, manual), "bind both root authority paths");
  clips.clear();
  manual.clear();
  PhysicsWorld world;
  Floor(world);
  CharacterController controller;
  CharacterState a, b;
  auto first = player.Tick(a, {1}, 1, 0, 0, world, controller);
  auto other = reference.Tick(b, {1}, 1, 0, 0, world, controller);
  Require(first && other, "zero-time bootstrap does not move nonzero authored origin");
  Same(*first, *other, a, b);
  for (unsigned step = 0; step < 2048; ++step) {
    const bool ready = step % 31 != 7;
    const double seconds = step % 17 == 0 ? 0 : .0625;
    const double yaw = step % 3 == 0 ? std::numbers::pi / 2 : 0;
    const auto id = step % 64 < 40 ? 1U : 2U;
    const AuthoredClipCommand command{id, .125, .25, step % 59 == 0};
    const auto oldTime = player.CurrentTime();
    const auto oldPosition = a.position;
    first = player.Tick(a, command, step + 2, seconds, yaw, world, controller, ready, {.1, 0, .2});
    other =
        reference.Tick(b, command, step + 2, seconds, yaw, world, controller, ready, {.1, 0, .2});
    Require(first && other, "actual compressed-root loop/switch/interruption replay");
    Same(*first, *other, a, b);
    if (!ready)
      Require(player.CurrentTime() == oldTime && a.position == oldPosition && first->events.empty(),
              "streaming hold freezes extracted root time without queued events or movement");
  }
  auto clone = player.Clone();
  const auto savedActor = a;
  player.Reset();
  auto cloneActor = savedActor;
  auto expected = reference.Tick(b, {1}, 3000, .125, 0, world, controller);
  auto actual = clone->Tick(cloneActor, {1}, 3000, .125, 0, world, controller);
  Require(actual && expected,
          "clone retains private extracted immutable tracks after source reset");
  Same(*actual, *expected, cloneActor, b);
}
void CollisionAndRefusal() {
  std::vector<AuthoredCharacterClip> clips{Clip(1, true), Clip(3, true, 1)};
  AuthoredCharacterPlayer player;
  Require(Bind(player, clips), "one-frame and moving extraction catalog");
  PhysicsWorld world;
  Floor(world);
  CharacterController controller;
  CharacterState actor;
  Require(player.Tick(actor, {1}, 1, 0, 0, world, controller).has_value(), "bootstrap");
  auto turned = player.Tick(actor, {1}, 2, .5, std::numbers::pi / 2, world, controller);
  Require(turned.has_value(), "yaw transforms only extracted displacement");
  Near(turned->world_root_motion.z, -1);
  Near(actor.position.z, -1);
  Near(actor.position.x, 0);
  auto stationary = player.Tick(actor, {3}, 3, .5, 0, world, controller);
  Require(stationary.has_value(), "one-frame extraction supplies zero motion");
  Near(actor.position.z, -1);
  player.Reset();
  actor = {};
  Require(player.Tick(actor, {1}, 4, 0, 0, world, controller).has_value(), "wall bootstrap");
  Require(world.AddBody({2, {.8, 0, -1}, {1, 3, 1}, false, false, {}}), "actual blocking wall");
  auto hit = player.Tick(actor, {1}, 5, .5, 0, world, controller);
  Require(hit && actor.position.x == 0 && hit->movement.actual_motion.x == 0,
          "real controller owns collision-shortened extracted motion");
  Near(hit->movement.motion_error.x, 1);
  Require(world.RemoveBody(2), "remove wall");
  auto resumed = player.Tick(actor, {1}, 6, .125, 0, world, controller);
  Require(resumed.has_value(), "resume without replaying blocked root displacement");
  Near(actor.position.x, .25);
  const auto saved = actor;
  for (unsigned invalid = 0; invalid < 3; ++invalid) {
    auto bad = clips;
    if (invalid == 0) {
      RootTranslationTrack root;
      Require(root.BuildFromPoseStorage(1, bad[0].poses), "ambiguous authority fixture");
      bad[0].root = root;
    } else if (invalid == 1) {
      bad[0].root_source = static_cast<AuthoredRootSource>(255);
    } else {
      bad[0].poses = {};
    }
    Require(!Bind(player, bad, 2) && player.Generation() == 1 &&
                player.LastTick() == std::uint64_t{6} && player.CurrentTime() == .625 &&
                actor.position == saved.position,
            "ambiguous/unknown/empty extraction refuses without publishing the catalog");
  }
  actor.position.x = std::numeric_limits<double>::max();
  const auto invalidActor = actor;
  Require(!player.Tick(actor, {1}, 7, .125, 0, world, controller, true,
                       {std::numeric_limits<double>::max(), 0, 0}) &&
              actor.position == invalidActor.position && player.LastTick() == std::uint64_t{6},
          "actual motor refusal keeps extracted playback and tick unchanged");
  actor = saved;
  Require(player.Tick(actor, {1}, 7, .125, 0, world, controller).has_value(),
          "same-tick retry after real motor refusal");
  Near(actor.position.x, .5);
  Require(player.Seek(.25) && player.Tick(actor, {1}, 8, 0, 0, world, controller).has_value(),
          "seek rebootstrap suppresses skipped compressed root prefix");
  Near(actor.position.x, .5);
  auto defaultClip = clips[0];
  Require(AuthoredCharacterClip{}.root_source == AuthoredRootSource::SeparateTrack,
          "default clip retains separate root authority");
  defaultClip.root_source = AuthoredRootSource::SeparateTrack;
  AuthoredCharacterPlayer inPlace;
  CharacterState other;
  Require(Bind(inPlace, std::span(&defaultClip, 1)) &&
              inPlace.Tick(other, {1}, 1, 0, 0, world, controller).has_value() &&
              inPlace.Tick(other, {1}, 2, .5, 0, world, controller).has_value() &&
              other.position.x == 0,
          "default missing root does not silently enable compressed extraction");
  CharacterAnimationProgram program;
  program.initial_state = 10;
  program.states = {{10, 1, 0}};
  AuthoredCharacterStateMachine machine;
  CharacterState stateActor;
  Require(machine.Bind(1, 77, Parents, Inverse, clips, program) &&
              machine.Tick(stateActor, 1, 0, 0, world, controller).has_value() &&
              machine.Tick(stateActor, 2, .25, 0, world, controller).has_value(),
          "typed state machine reuses the same explicitly selected compressed-root catalog");
  Near(stateActor.position.x, .5);
}
} // namespace
int main() {
  try {
    ReplayAndOwnership();
    CollisionAndRefusal();
    std::cout
        << "CHARACTER_COMPRESSED_ROOT replay2048=1 extracted=1 actual_motor=1 root_once=1 "
           "yaw=1 events=1 interruption=1 streaming_hold=1 collision=1 ownership=1 "
           "clone=1 rollback=1 same_tick=1 seek=1 one_frame=1 default_off=1 state_machine=1\n";
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
