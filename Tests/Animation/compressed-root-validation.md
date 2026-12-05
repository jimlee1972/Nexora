# Compressed root translation and character acceptance

Native acceptance is pending.

- `animation.v2_m8_compressed_root_translation` independently decodes the NPS1 root translation
  bytes and compares 2048 unwrapped/split intervals with the owning track. It checks quantized
  endpoints, joint-zero selection, source/copy/move independence, stationary one-frame clips,
  4096 frames, 512 joints and the complete 1,048,576-sample source budget, both duration edges,
  one-million-cycle seams, transactional refusals, float displacement overflow, and the existing
  translation-warp consumer. Required in both client link modes; headless retains its existing
  Animation/bridge stripping and configured graph proofs.
- `runtime.v2_m8_compressed_root_character` compares 2048 actual physics/motor/playback ticks with
  an independently supplied existing separate-track catalog. It covers clip switching/restart,
  inertial interruption, looping/nonlooping, incoming events, streamed holds, yaw, source/catalog
  cloning, one-frame zero motion and in-place defaults. Actual wall collision, no blocked-motion
  replay, motor-overflow rollback/same-tick retry, seek bootstrap, ambiguous/unknown/empty source
  refusal and typed state-machine reuse are independently required in both clients.

The clip source selector is explicit and defaults to the old separate-track semantics. Supplying
both a compressed source and a separate curve refuses before publication. Uniform compressed
frames include endpoints and their existing quantization; this does not reconstruct pre-compression
motion or infer frame rate/authoring quality. Root rotation/scale, reverse playback policy, GPU root
extraction, production authoring/cook, physical performance and full animation milestones remain open.
No local configure/build/CTest, hardware/device acceptance, stable C ABI or serialized-format change.
