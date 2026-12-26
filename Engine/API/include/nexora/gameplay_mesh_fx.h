#ifndef NEXORA_GAMEPLAY_MESH_FX_H
#define NEXORA_GAMEPLAY_MESH_FX_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define NEXORA_2D_EXTENSION_MESH_FX UINT64_C(5)
/* Same table and frame as kind 5. Consecutive draws with identical layer, order
   and sort_y share triangle ordering. Coplanar faces retain submission order. */
#define NEXORA_2D_EXTENSION_MESH_FX_SHARED_DEPTH UINT64_C(6)
#define NEXORA_2D_EXTENSION_MESH_FX_INSTANCES UINT64_C(7)
#define NEXORA_MESH_FX_UNLIT 1u
#define NEXORA_MESH_FX_INDEPENDENT 2u
#define NEXORA_MESH_FX_MAX_DRAWS 1024u
#define NEXORA_MESH_FX_MAX_VERTICES 49152u

/* World XY, positive Z rises on screen. Region-local UV, straight 0xAABBGGRR. */
typedef struct NexoraMeshFxVertexV1 {
  float x, y, z, u, v;
  uint32_t rgba;
} NexoraMeshFxVertexV1;
typedef struct NexoraMeshFxDrawV1 {
  uint64_t atlas_high, atlas_low;
  uint32_t region;
  int32_t layer, order;
  float sort_y;
  const NexoraMeshFxVertexV1 *vertices;
  uint32_t vertex_count;
} NexoraMeshFxDrawV1;
typedef struct NexoraMeshFxApiV1 {
  uint32_t struct_size, abi_version;
  void *context;
  /* Variable Update only. Replace this frame atomically. Borrowed triangle lists are
     copied before return. Count zero clears. A failed call keeps the last valid list. */
  int32_t (*submit)(void *, const NexoraMeshFxDrawV1 *, uint32_t count);
} NexoraMeshFxApiV1;

/* Reuse the same local triangle list across instances. sort_y stays in world space.
   Optional normals have one local XYZ triple per vertex. Null uses flat faces.
   Rotation is a nonzero XYZW quaternion. Scale is positive and uniform.
   Light points toward a world light source. A zero vector disables directional shading.
   Emission is linear RGB and intensity, masked by the region's red channel. */
typedef struct NexoraMeshFxInstanceV1 {
  NexoraMeshFxDrawV1 draw;
  const float *normals;
  uint32_t normal_count; /* Number of XYZ triples, zero when normals is null. */
  float translation[3], rotation[4], scale;
  float light[3], ambient, emission[4];
  uint32_t flags;
} NexoraMeshFxInstanceV1;
typedef struct NexoraMeshFxInstanceApiV1 {
  uint32_t struct_size, abi_version;
  void *context;
  int32_t (*submit)(void *, const NexoraMeshFxInstanceV1 *, uint32_t count);
} NexoraMeshFxInstanceApiV1;
#ifdef __cplusplus
}
#endif
#endif
