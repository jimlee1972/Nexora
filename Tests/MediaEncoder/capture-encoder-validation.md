# CPU capture clip encoder — selected Linux native acceptance ✅

The [optional Core-only contract](../../Engine/MediaEncoder/README.md) accepts authored opaque
CPU RGBA and optional PCM, producing actual memory-only H264/AAC MP4. No capture device, texture
readback, physical audibility or hardware encoder is implied.

`media_encoder.cpu` calls actual native libx264/AAC/MP4 with pure video and44100Hz mono/48000Hz
stereo. It checks copied output metadata/header, B/audio drain, native writer-capacity refusal,
strict frame/alpha/audio/time/count admission and cancellation with no partial clips. Actual linked
component versions print as CAPTURE_FFMPEG_RUNTIME and must match the retained SDK receipt.

```text
CAPTURE_ENCODER_CPU rgba=1 h264_aac=1 native_mux=1 drain=1 quota=1 reject=1 owning=1
```

`media_encoder.jobs` uses an actual occupied Core worker, copied caller input after release,
one active/ready slot, stopped-pool refusal, cancelled-slot retirement, newer epochs, reset after
native completion before collection, ready cancellation, actual writer failure on a worker and
destruction while the gate remains Running. Workers/test gates retain only shared owned state.

```text
CAPTURE_ENCODER_JOBS actual_core=1 copied=1 epochs=1 cancelled_slot=1 late_reject=1 quota_failure=1 teardown=1
```

`media_encoder.round_trip` exports four actual native clips and authored RGBA/PCM, including a
non-SIMD-aligned66×50 row/height case, then invokes
independent ffprobe/ffmpeg. It checks stream count/codecs/LC profile/layout/rates/BT709 range,
eight frames and each exact eighth-second PTS, video duration, authored moving-marker temporal
order and pixel MAE<12. Audio length admits at most one AAC frame of trailing padding; finite PCM,
per-channel correlation>.95 and authored-sample RMSE<.03 reject delay/channel mistakes. Actual MP4,
authored/decoded bytes, probe JSON and a success manifest with SHA256 remain under the cloud
acceptance artifact's encoder directory, alongside existing source/recipe/JUnit/SDK receipts.

```text
CAPTURE_ENCODER_ROUND_TRIP actual_mp4=1 h264=1 aac=1 pts=1 pixels=1 pcm=1 mono_stereo=1 independent_cli=1
```

`build.media_encoder_profiles` configures12 real graphs/refusals: default/off/on/Monolithic,
headless CPU export without Runtime/RHI, Shipping Minimal/Full/Dedicated, texture-boundary-only,
shared decoder SDK, OFF without pkg-config discovery and ON refusing its missing SDK.

```text
CAPTURE_ENCODER_PROFILES graphs=12 core_only=1 headless=1 shared_sdk=1 stripping=1 missing_sdk=1
```

The initial candidate `4d53a0a4` in manual Action `47342217236` failed the configured-feature
preflight because the workflow had not explicitly enabled the new default-OFF module. No encoder
native tests ran in those rejected profiles. The corrected manual workflow enables it in both
client/headless configure entries; existing feature/name/no-skip predicates remain unchanged.
The next candidate `5250b85e` in Action `47343429737` reached encoder compilation and failed
`-Werror=missing-field-initializers`: the result optional lacked an explicit default member
initializer. Adding `output{}` preserves its empty-error-result semantics and strict compiler flags;
no native encoder acceptance is inferred from that failed build.

The manual selected matrix now requires79 client/38 headless cases per mode (234 total), retaining
all prior218 requirements. Both link modes in **both** profiles must pass all four new tests and
actual codec/process/CLI proof.

Native acceptance passed ✅ at exact source `58b899cb5f231305adbbbbcc204398f02140c23b` in
[manual Cloud Action 47344933436](https://github.com/jimlee1972/Nexora/actions/runs/47344933436):234 required executions, zero skips/failures/errors.
[PR897](https://github.com/jimlee1972/Nexora/pull/897) merged as `ac520495a6a39684639bc447b7cd9156d8489a59` with the identical tested tree.
Four downloaded artifacts independently verified exact source/recipe/test names, actual SDK and
linked versions, complete MP4 framing and every retained clip/raw/probe hash, recomputed pixel
MAE/marker/alpha and PCM length/range/RMSE/correlation,12 configured graphs and retained regressions.
CTest truncates successful JUnit output at1024 bytes; the native codec diagnostics exceed this.
Proof markers and linked versions were verified in complete **per-test** `LastTest.log` sections
with `Test Passed.`; the [durable receipt](../Hardening/capture-encoder-native-acceptance-2026-12-04.json) retains each full-log SHA256,
four actual successful jobs and artifact/evidence/SDK identities. No log suppression or test
predicate relaxation was required. Earlier rejected candidates above remain failed evidence.
The unselected native GPU/2D matrices retain their historical acceptance scope.
Static checks are not native execution; no local native configure/build/CTest, codec or fixtures run. Physical/
non-Linux capture, hardware encoders, arbitrary A/V clocks/gapless editing/live/production and full
V2-M9 remain open.
