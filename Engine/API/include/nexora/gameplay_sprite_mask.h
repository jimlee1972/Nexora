#ifndef NEXORA_GAMEPLAY_SPRITE_MASK_H
#define NEXORA_GAMEPLAY_SPRITE_MASK_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define NEXORA_2D_EXTENSION_MASK UINT64_C(3)
struct NexoraTwoDInstanceHandle;
typedef struct NexoraTwoDMaskV1 {
  uint64_t source_high, source_low;
  float cutoff, opacity;
  uint32_t flags, reserved; /* Soft alpha=1, exclude=2, enabled=4, flip X=8, flip Y=16. */
} NexoraTwoDMaskV1;
typedef struct NexoraTwoDMaskReceiverV1 {
  uint64_t root;
  uint32_t interaction, reserved; /* None=0, inside=1, outside=2. Root zero inherits hierarchy. */
} NexoraTwoDMaskReceiverV1;
/* Masks use independent Sprite-source alpha and exact World poses. The hierarchy supplies nested
   intersections/exclusions, at most eight enabled layers per receiver. Inside with no enabled
   layers is invisible; outside is fully visible. Mask writers do not emit color. Null descriptors
   remove/reset components. Removing an explicitly referenced root rejects; entity teardown clears
   those references. Arrays are borrowed during the call; pool writes validate before publication.
 */
typedef struct NexoraTwoDMaskApiV1 {
  uint32_t struct_size, abi_version;
  void *context;
  int32_t (*set_mask)(void *, uint64_t entity, const NexoraTwoDMaskV1 *);
  int32_t (*get_mask)(void *, uint64_t entity, NexoraTwoDMaskV1 *);
  int32_t (*set_receiver)(void *, uint64_t entity, const NexoraTwoDMaskReceiverV1 *);
  int32_t (*get_receiver)(void *, uint64_t entity, NexoraTwoDMaskReceiverV1 *);
  int32_t (*read_instances)(void *, const struct NexoraTwoDInstanceHandle *, uint32_t count,
                            NexoraTwoDMaskReceiverV1 *);
  int32_t (*write_instances)(void *, const struct NexoraTwoDInstanceHandle *,
                             const NexoraTwoDMaskReceiverV1 *, uint32_t count);
} NexoraTwoDMaskApiV1;
#ifdef __cplusplus
}
#endif
#endif
