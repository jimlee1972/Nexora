#ifndef NEXORA_GAMEPLAY_PHYSICS2D_H
#define NEXORA_GAMEPLAY_PHYSICS2D_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define NEXORA_2D_EXTENSION_PHYSICS UINT64_C(4)
struct NexoraTwoDInstanceHandle;
typedef struct NexoraPhysics2DVec2 {
  float x, y;
} NexoraPhysics2DVec2;
typedef struct NexoraPhysics2DHandle {
  uint64_t owner;
  uint32_t index, generation;
} NexoraPhysics2DHandle;
typedef struct NexoraPhysics2DFixtureV1 {
  uint32_t kind,
      flags; /* Circle=0, Box=1, Capsule=2, convex Polygon=3, Chain=4; sensor=1, loop=2. */
  NexoraPhysics2DVec2 center, half_extent;
  float radius, angle, density, friction, restitution, rolling_resistance, tangent_speed;
  uint64_t category, mask;
  int32_t group;
  uint32_t vertex_count;
  NexoraPhysics2DVec2 vertices[64];
} NexoraPhysics2DFixtureV1;
typedef struct NexoraPhysics2DBodyV1 {
  uint32_t type,
      flags; /* Static=0, Kinematic=1, Dynamic=2. Bullet=1, fixed rotation=2,
               sleeping allowed=4, awake=8, enabled=16. Entity/pool pose stays host-owned. */
  NexoraPhysics2DVec2 velocity;
  float angular_velocity, linear_damping, angular_damping, gravity_scale, sleep_threshold;
  uint32_t fixture_count;
  const NexoraPhysics2DFixtureV1 *fixtures;
} NexoraPhysics2DBodyV1;
typedef struct NexoraPhysics2DBodyStateV1 {
  NexoraPhysics2DVec2 position, velocity, local_center;
  float angle, angular_velocity, mass, inertia;
  uint32_t flags, reserved; /* awake=1, enabled=2. Mass/inertia/center are read-only here. */
} NexoraPhysics2DBodyStateV1;
typedef struct NexoraPhysics2DJointV1 {
  uint32_t kind, flags; /* Distance=0, Revolute=1, Prismatic=2, Weld=3, Wheel=4, Motor=5,
                          Mouse=6, Filter=7. collide connected=1, spring=2, limits=4, motor=8. */
  NexoraPhysics2DHandle a, b;
  NexoraPhysics2DVec2 anchor_a, anchor_b, axis, target;
  float reference_angle, length, minimum, maximum, hertz, damping_ratio, motor_speed;
  float max_motor_force, max_motor_torque, max_force, max_torque, correction_factor;
} NexoraPhysics2DJointV1;
typedef struct NexoraPhysics2DJointStateV1 {
  NexoraPhysics2DVec2 force;
  float torque;
  uint32_t reserved;
} NexoraPhysics2DJointStateV1;
typedef struct NexoraPhysics2DWorldV1 {
  NexoraPhysics2DVec2 gravity;
  double step; /* Host fixed timestep; set_settings must preserve this value. */
  uint32_t substeps, max_steps;
} NexoraPhysics2DWorldV1;
typedef struct NexoraPhysics2DQueryV1 {
  NexoraPhysics2DFixtureV1
      geometry; /* Ignored for raycast. Otherwise geometry is in local space. */
  NexoraPhysics2DVec2 from, to;
  float angle;
  uint32_t flags; /* include sensors=1 */
  uint64_t category, mask;
  int32_t group;
  uint32_t reserved;
  NexoraPhysics2DHandle exclude;
} NexoraPhysics2DQueryV1;
typedef struct NexoraPhysics2DHitV1 {
  NexoraPhysics2DHandle body;
  uint32_t fixture, reserved;
  NexoraPhysics2DVec2 point, normal;
  float fraction;
  uint32_t reserved2;
} NexoraPhysics2DHitV1;
typedef struct NexoraPhysics2DEventV1 {
  uint32_t kind, fixture_a, fixture_b,
      reserved; /* Contact begin/end=0/1, sensor begin/end=2/3, hit=4. */
  NexoraPhysics2DHandle a, b;
  NexoraPhysics2DVec2 point, normal;
  float speed;
  uint32_t reserved2;
} NexoraPhysics2DEventV1;
typedef struct NexoraPhysics2DOwnerV1 {
  uint32_t kind, reserved; /* entity=0, pool instance=1, baked Tilemap=2 */
  uint64_t entity, instance_owner;
  uint32_t instance_index, instance_generation;
} NexoraPhysics2DOwnerV1;
/* Fixed independent wires; arrays and descriptors borrow caller storage only for the call.
   Context belongs to its gameplay generation. Host fixed updates own stepping.
   Query/event count probes and short buffers publish only count; no partial hit/event output. */
typedef struct NexoraPhysics2DApiV1 {
  uint32_t struct_size, abi_version;
  void *context;
  int32_t (*set_entity_body)(void *, uint64_t, const NexoraPhysics2DBodyV1 *,
                             NexoraPhysics2DHandle *);
  int32_t (*get_entity_body)(void *, uint64_t, NexoraPhysics2DHandle *);
  int32_t (*set_instance_body)(void *, const struct NexoraTwoDInstanceHandle *,
                               const NexoraPhysics2DBodyV1 *, NexoraPhysics2DHandle *);
  int32_t (*get_instance_body)(void *, const struct NexoraTwoDInstanceHandle *,
                               NexoraPhysics2DHandle *);
  int32_t (*read_body)(void *, NexoraPhysics2DHandle, NexoraPhysics2DBodyStateV1 *);
  int32_t (*write_body)(void *, NexoraPhysics2DHandle, const NexoraPhysics2DBodyStateV1 *);
  int32_t (*set_mass)(void *, NexoraPhysics2DHandle, float, float, NexoraPhysics2DVec2);
  int32_t (*apply_force)(void *, NexoraPhysics2DHandle, NexoraPhysics2DVec2, NexoraPhysics2DVec2,
                         uint32_t);
  int32_t (*apply_torque)(void *, NexoraPhysics2DHandle, float, uint32_t); /* impulse=1, wake=2 */
  int32_t (*create_joint)(void *, const NexoraPhysics2DJointV1 *, NexoraPhysics2DHandle *);
  int32_t (*destroy_joint)(void *, NexoraPhysics2DHandle);
  int32_t (*read_joint)(void *, NexoraPhysics2DHandle, NexoraPhysics2DJointStateV1 *);
  int32_t (*get_settings)(void *, NexoraPhysics2DWorldV1 *);
  int32_t (*set_settings)(void *, const NexoraPhysics2DWorldV1 *);
  int32_t (*raycast)(void *, const NexoraPhysics2DQueryV1 *, NexoraPhysics2DHitV1 *, uint32_t,
                     uint32_t *);
  int32_t (*overlap)(void *, const NexoraPhysics2DQueryV1 *, NexoraPhysics2DHitV1 *, uint32_t,
                     uint32_t *);
  int32_t (*sweep)(void *, const NexoraPhysics2DQueryV1 *, NexoraPhysics2DHitV1 *, uint32_t,
                   uint32_t *);
  int32_t (*read_events)(void *, NexoraPhysics2DEventV1 *, uint32_t, uint32_t *);
  int32_t (*describe_body)(void *, NexoraPhysics2DHandle, NexoraPhysics2DOwnerV1 *);
} NexoraPhysics2DApiV1;
#ifdef __cplusplus
}
#endif
#endif
