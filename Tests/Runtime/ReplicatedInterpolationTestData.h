#pragma once
#include "Nexora/NetworkIntegration/ReplicatedInterpolation.h"
#include "ReplicatedWorldTestData.h"
namespace replicated_interpolation_test {
using namespace replicated_world_test;
using Error = ReplicatedInterpolationError;
inline void Publish(ReplicatedTransformWorld &owner, std::uint64_t epoch, std::uint64_t id,
                    NetworkEntityID entity, runtime::Transform transform) {
  auto record = Record(entity, transform);
  record.unknown_fields.clear();
  Require(owner.Apply(EncodeEntityViewFrame(ReplicatedTransformSchema(), {epoch, id, {record}}))
                  .error == ReplicatedWorldError::None,
          "actual typed World publication for capture");
}
inline void Empty(ReplicatedTransformWorld &owner, std::uint64_t epoch, std::uint64_t id) {
  Require(owner.Apply(EncodeEntityViewFrame(ReplicatedTransformSchema(), {epoch, id, {}})).error ==
              ReplicatedWorldError::None,
          "actual empty World publication");
}
inline void Near(double a, double b, const char *what) { Require(std::abs(a - b) < 1e-10, what); }
inline void CheckLatest(const ReplicatedTransformWorld &world,
                        const ReplicatedTransformInterpolation &buffer) {
  const auto before = world.World().SaveScene(world.Scene());
  const auto state = buffer.State();
  const auto sample = buffer.Sample(state.newest_timestamp);
  Require(sample.error == Error::None && sample.epoch == world.Current().epoch &&
              sample.frame == world.Current().id &&
              sample.entities.size() == world.Bindings().size(),
          "actual latest captured Runtime membership");
  const auto poses = world.World().SceneWorldPoses(world.Scene());
  Require(bool(poses), "actual source poses");
  for (const auto &pose : sample.entities) {
    const auto found = std::find_if(poses->begin(), poses->end(), [&](const auto &value) {
      return value.id == pose.binding.local;
    });
    Require(found != poses->end() && world.Resolve(pose.binding.network) == pose.binding.local,
            "render sample only uses live latest local lifetime");
    Near(found->transform.x, pose.transform.x, "latest sample matches actual World x");
  }
  Require(world.World().SaveScene(world.Scene()) == before && buffer.State() == state,
          "sampling never mutates authoritative World or capture history");
}
inline void CheckMidpoint(const ReplicatedTransformWorld &world,
                          const ReplicatedTransformInterpolation &buffer, bool source_server) {
  const auto sample = buffer.Sample(10055);
  Require(sample.error == Error::None && sample.entities.size() == 1 && !sample.snapped_entities &&
              sample.entities[0].binding.network == NetworkEntityID{2, 2},
          "real native captured same-lifetime interpolation bracket");
  Near(sample.entities[0].transform.x, (source_server ? 100.0 : -100.0) + 5.5,
       "real native midpoint presentation x");
  const auto poses = world.World().SceneWorldPoses(world.Scene());
  Require(poses && poses->size() == 1, "actual native authoritative World");
  Near((*poses)[0].transform.x, (source_server ? 100.0 : -100.0) + 6,
       "presentation sampling leaves actual authority at latest x");
}
} // namespace replicated_interpolation_test
