#ifndef NEXORA_GAMEPLAY_ANIMATOR2D_H
#define NEXORA_GAMEPLAY_ANIMATOR2D_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define NEXORA_2D_EXTENSION_ANIMATOR UINT64_C(2)
typedef struct NexoraTwoDAnimatorTargetV1 {
  uint32_t kind, reserved;
  uint64_t identity;
  uint32_t index, generation; /* Entity=0 (index/generation must be zero); pool instance=1. */
} NexoraTwoDAnimatorTargetV1;
typedef struct NexoraTwoDAnimatorValueV1 {
  uint32_t type,
      reserved; /* Boolean=0, integer=1, float=2, trigger=3. Unused value must be zero. */
  int64_t integer;
  double floating;
} NexoraTwoDAnimatorValueV1;
typedef struct NexoraTwoDAnimatorPlaybackV1 {
  double speed;
  uint32_t flags, reserved; /* Paused=1, automatically advance on host fixed ticks=2. */
} NexoraTwoDAnimatorPlaybackV1;
typedef struct NexoraTwoDAnimatorStateV1 {
  uint32_t state, region;
  uint64_t source_high, source_low;
  uint32_t finished, reserved;
} NexoraTwoDAnimatorStateV1;
/* Every callback serializes on the host owner thread. Inputs are borrowed only during the call.
   Graph bytes are NGA2 v1 (EncodeAnimationGraph). Null graph with size zero removes a binding.
   Save/read_events count probes never mutate. A short output buffer reports required byte count
   and leaves output bytes untouched. Advance publishes the Sprite and clock atomically.
   Event bytes: little endian u32 transition count, transition IDs, u32 event count, then each
   UTF-8 event as u32 byte count followed by bytes. Events describe the last successful advance. */
typedef struct NexoraTwoDAnimatorApiV1 {
  uint32_t struct_size, abi_version;
  void *context;
  int32_t (*bind)(void *, const NexoraTwoDAnimatorTargetV1 *, const void *graph, uint32_t bytes);
  int32_t (*set_parameter)(void *, const NexoraTwoDAnimatorTargetV1 *, uint32_t parameter,
                           const NexoraTwoDAnimatorValueV1 *);
  int32_t (*get_parameter)(void *, const NexoraTwoDAnimatorTargetV1 *, uint32_t parameter,
                           NexoraTwoDAnimatorValueV1 *);
  int32_t (*set_playback)(void *, const NexoraTwoDAnimatorTargetV1 *,
                          const NexoraTwoDAnimatorPlaybackV1 *);
  int32_t (*get_playback)(void *, const NexoraTwoDAnimatorTargetV1 *,
                          NexoraTwoDAnimatorPlaybackV1 *);
  int32_t (*advance)(void *, const NexoraTwoDAnimatorTargetV1 *, double seconds,
                     NexoraTwoDAnimatorStateV1 *);
  int32_t (*read_state)(void *, const NexoraTwoDAnimatorTargetV1 *, NexoraTwoDAnimatorStateV1 *);
  int32_t (*save)(void *, const NexoraTwoDAnimatorTargetV1 *, void *output, uint32_t capacity,
                  uint32_t *bytes);
  int32_t (*restore)(void *, const NexoraTwoDAnimatorTargetV1 *, const void *input, uint32_t bytes);
  int32_t (*read_events)(void *, const NexoraTwoDAnimatorTargetV1 *, void *output,
                         uint32_t capacity, uint32_t *bytes);
} NexoraTwoDAnimatorApiV1;
#ifdef __cplusplus
}
#endif
#endif
