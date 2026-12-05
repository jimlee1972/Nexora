# Completion-aware RenderGraph texture pool validation

Selected cloud reference accepted ✅ at `7ad04fb751504185c167079ef3eb159181def5dd` in
[manual Action 47494490358](https://github.com/jimlee1972/Nexora/actions/runs/47494490358):376 regular plus172 focused,548 required executions, zero selected
skips/failures/errors. Four actual Vulkan/lavapipe and DX12/WARP profiles and two macOS C++/ObjC++/
offline Metal profiles passed. Ten ZIP metadata digests, exact source/recipes/JUnit/SDK/shader/proof
identities and106 selected canonical source hashes (17 shared inputs) independently checked.
[PR963](https://github.com/jimlee1972/Nexora/pull/963) merged as `483b96716477d834f29fe2f49ed21014565c5590` with identical tested tree.
The [source-bound receipt](../Hardening/texture-pool-native-acceptance-2026-12-05.json) preserves ten original successful jobs and hashes.

- `renderer.texture_pool_model`: existing default owned graph model remains required. Exact64
  simultaneous leases, logical-byte and count quotas, exact extent/format keys, wrong-device/sync/
  descriptor/first-read/import admission, owner-thread refusal before native work, completed but
  uncollected capacity pressure, prefix completion, Collect failure/retry, native allocation and
  accepted-prefix callback/submission errors, facade-before-execution teardown, Trim failure/retry
  and failed-wait/failed-drain quarantine with host-only device teardown must preserve lifetime.
- `renderer.texture_pool_native`: eight frames with four textures, alternating draw/clear contents,
  RenderTarget→ShaderRead final states and actual handle reuse. Ordinary fresh synchronous images
  are compared exactly with serial and forced-overlapping parallel GPU ordered pooled executions.
  Three modes execute192 lists/48 draws;65536 bytes compared, two pools create only8 native images
  and hit56 times, final completion returns all leases before idle-only Trim. Each pooled frame
  requires zero intermediate native wait requests and zero production readbacks. Graph/callback
  teardown precedes final owner completion. Four actual Vulkan/lavapipe and DX12/WARP profiles are
  required. Test-only RHI readback probes restore logical/native state and do not authorize product
  code to retain a returned pool handle.

Two macOS profiles provide C++/ObjC++ compilation, ownership models and actual offline Metal shader
compilation only. All prior required regular/focused source/SDK/proof oracles remain selected.
No heap aliasing, physical GPU/memory/performance, full parallel/GFX or device-loss recovery claim.
