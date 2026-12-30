#pragma once
#include "Nexora/Physics2D/Api.h"
#include <compare>
#include <cstdint>
#include <iosfwd>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace nexora::physics2d {
struct Vec2 final {
  float x{}, y{};
  bool operator==(const Vec2 &) const = default;
};
struct Handle final {
  std::uint64_t owner{};
  std::uint32_t index{}, generation{};
  auto operator<=>(const Handle &) const = default;
  explicit operator bool() const noexcept { return owner && generation; }
};
enum class BodyType : std::uint32_t { Static, Kinematic, Dynamic };
enum class ShapeKind : std::uint32_t { Circle, Box, Capsule, Polygon, Chain };
struct Filter final {
  std::uint64_t category{1}, mask{UINT64_MAX};
  std::int32_t group{};
  bool operator==(const Filter &) const = default;
};
struct QueryFilter final {
  Filter collision{};
  Handle exclude{};
  bool includeSensors{true};
};
struct Fixture final {
  ShapeKind kind{ShapeKind::Box};
  Vec2 center{}, halfExtent{.5F, .5F};
  float radius{.5F}, angle{};
  // Capsule: two endpoints. Convex Polygon: 3..8 vertices. Chain: 4..64 vertices.
  std::vector<Vec2> vertices{};
  float density{1}, friction{.6F}, restitution{}, rollingResistance{}, tangentSpeed{};
  Filter filter{};
  bool sensor{}, loop{};
  bool operator==(const Fixture &) const = default;
};
struct BodyDef final {
  BodyType type{BodyType::Dynamic};
  Vec2 position{}, velocity{};
  float angle{}, angularVelocity{}, linearDamping{}, angularDamping{}, gravityScale{1},
      sleepThreshold{.05F};
  bool bullet{}, fixedRotation{}, enableSleep{true}, awake{true}, enabled{true};
  std::vector<Fixture> fixtures{Fixture{}};
  bool operator==(const BodyDef &) const = default;
};
struct BodyState final {
  Vec2 position{}, velocity{}, localCenter{};
  float angle{}, angularVelocity{}, mass{}, inertia{};
  bool awake{}, enabled{};
};
enum class JointKind : std::uint32_t {
  Distance,
  Revolute,
  Prismatic,
  Weld,
  Wheel,
  Motor,
  Mouse,
  Filter
};
struct JointDef final {
  JointKind kind{JointKind::Distance};
  Handle a{}, b{};
  Vec2 anchorA{}, anchorB{}, axis{1, 0}, target{};
  float referenceAngle{}, length{1}, minimum{}, maximum{1}, hertz{5}, dampingRatio{.7F};
  float motorSpeed{}, maxMotorForce{100}, maxMotorTorque{100}, maxForce{1000}, maxTorque{1000};
  float correctionFactor{.3F};
  bool collideConnected{}, spring{}, limit{}, motor{};
};
struct JointState final {
  Vec2 force{};
  float torque{};
};
struct Hit final {
  Handle body{};
  std::uint32_t fixture{};
  Vec2 point{}, normal{};
  float fraction{};
};
enum class EventKind : std::uint32_t { ContactBegin, ContactEnd, SensorBegin, SensorEnd, Hit };
struct ContactEvent final {
  EventKind kind{};
  Handle a{}, b{};
  std::uint32_t fixtureA{}, fixtureB{};
  Vec2 point{}, normal{};
  float speed{};
};
struct WorldDef final {
  Vec2 gravity{0, -9.81F};
  double step{1.0 / 60};
  std::uint32_t substeps{4}, maxSteps{8};
};
[[nodiscard]] NEXORA_PHYSICS2D_API bool ValidateFixture(const Fixture &) noexcept;
[[nodiscard]] NEXORA_PHYSICS2D_API bool ValidateBody(const BodyDef &) noexcept;
[[nodiscard]] NEXORA_PHYSICS2D_API bool ValidateWorld(const WorldDef &) noexcept;

// Single owner thread, no native handle or solver callback escapes. Inputs and outputs own values.
class NEXORA_PHYSICS2D_API World final {
public:
  explicit World(WorldDef = {});
  ~World();
  World(const World &) = delete;
  World &operator=(const World &) = delete;
  [[nodiscard]] std::optional<Handle> CreateBody(const BodyDef &);
  bool DestroyBody(Handle);
  [[nodiscard]] std::optional<BodyDef> Definition(Handle) const;
  [[nodiscard]] std::optional<BodyState> ReadBody(Handle) const;
  bool WriteBody(Handle, const BodyState &);
  bool ReplaceBody(Handle, const BodyDef &);
  bool SetMass(Handle, float mass, float inertia, Vec2 localCenter);
  bool Configure(WorldDef);
  bool ApplyForce(Handle, Vec2 force, Vec2 point, bool impulse = false, bool wake = true);
  bool ApplyTorque(Handle, float torque, bool impulse = false, bool wake = true);
  [[nodiscard]] std::optional<Handle> CreateJoint(const JointDef &);
  bool DestroyJoint(Handle);
  [[nodiscard]] std::optional<JointState> ReadJoint(Handle) const;
  [[nodiscard]] std::optional<JointDef> JointDefinition(Handle) const;
  // Fixed steps, bounded catch-up. Invalid/excessive deltas reject before advancing.
  [[nodiscard]] std::optional<std::uint32_t> Advance(double seconds);
  [[nodiscard]] std::span<const ContactEvent> Events() const;
  [[nodiscard]] std::optional<std::vector<Hit>> Raycast(Vec2 from, Vec2 to, QueryFilter = {}) const;
  [[nodiscard]] std::optional<std::vector<Hit>> Overlap(const Fixture &, Vec2 position = {},
                                                        float angle = 0, QueryFilter = {}) const;
  [[nodiscard]] std::optional<std::vector<Hit>> Sweep(const Fixture &, Vec2 from, Vec2 to,
                                                      float angle = 0, QueryFilter = {}) const;
  [[nodiscard]] std::unique_ptr<World> Fork() const;
  [[nodiscard]] std::optional<std::string> Checkpoint() const;
  // Refuse a logical-only fallback when subsequent solver continuity is required.
  [[nodiscard]] std::optional<std::string> CheckpointWithHistory() const;
  bool RestoreCheckpoint(std::string_view data);
  // Trusted paused replacement only. Refuse identities held by an unrelated live world.
  bool RestorePlayerCheckpoint(std::string_view data);
  [[nodiscard]] WorldDef Settings() const;
  [[nodiscard]] std::size_t BodyCount() const;
  [[nodiscard]] std::size_t JointCount() const;

private:
  bool ReplayHistory(std::string_view);
  bool Restore(std::string_view, bool reclaim);
  bool TransferCheckpoint(std::iostream &, World *, bool reclaim = false) const;
  struct State;
  explicit World(std::unique_ptr<State>);
  std::unique_ptr<State> state_;
};
} // namespace nexora::physics2d
