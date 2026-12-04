# ONNX CPU learned policy — native validation pending

The optional [AIInference module](../../Engine/AIInference/README.md) supplies a real CPU ONNX
session behind existing IPolicyRuntime; AI and the common action interface remain independent.

`ai.onnx_policy_cpu` authors actual generated ONNX MatMul/Add/Relu inference over batches with
independent expected action selection, exact ties and reordered agent inputs. It checks owned model
bytes/config/identity, repeat batches, empty input, dimensions/IDs/quota/finite admission,
truncated/malformed and incompatible tensor models, runtime NaN/overflow output, actual ORT run
failure and transactional output. Real model actions drive independent self-play environments
through the common driver. A deferred wrapper around real inference verifies cache identity.
Fixtures are generated and checked by pinned official Python ONNX tooling during a manual build;
fixture generation itself does not run inference. Native tests call the actual CPU shared library.

The existing `ai.v2_m7_navigation_crowd_policy` regression now checks deferred cache reuse against
exact ordered agent IDs plus policy ID/version. Reordered or changed same-size agent batches and
changed model identity/version must receive the common fallback rather than another cached batch.
The original bounded-age and per-world-cache tests remain in place.

`build.onnx_policy_profiles` inspects actual CMake File API/source graphs in eight configurations:
default OFF, explicit ON/OFF, Shipping Minimal/Full Monolithic/Dedicated, headless ON/OFF. It checks
target/source stripping, linkage, SDK isolation, Core-only AI boundaries and renderer-free headless
closure. A ninth configure explicitly requires missing-SDK rejection. The model ABI uses dynamic
batch rank2 float32 tensors; no unavailable SDK/provider can silently pass the selected native gate.

The strict cloud recipe requires38 client and19 headless cases per link mode (114 required
executions). Both profiles explicitly enable the backend, obtain the SHA256-pinned official SDK and
install pinned model-generation tooling in an isolated virtualenv. Existing native/navigation/text/
media/distributed-build/liveops/character reference requirements remain. Historical102-case
[character prediction acceptance](../Hardening/character-prediction-native-acceptance-2026-12-04.json)
is tied to its earlier source/recipe and does not accept these new requirements.

Current native validation is pending. No local configure/build/CTest or model inference ran.
GPU/async inference, trained-policy quality, production model provisioning, distributed training,
non-Linux/device and full V2-M7 acceptance remain open.
