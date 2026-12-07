# Real CPU ONNX policy runtime

`Nexora::AIInference` is optional (`NEXORA_ENABLE_AI_ONNX=OFF` by default) and links AI plus an
explicit CPU ONNX Runtime SDK. AI keeps its Core-only dependency and no Runtime/Renderer linkage
is introduced. The option works in client, Shipping Minimal/Full/Dedicated and renderer-free
headless configurations. OFF omits the target, source and SDK discovery entirely; ON without a
valid SDK fails configuration. External CPU SDK distribution remains a host/package responsibility.

Set `NEXORA_ONNXRUNTIME_ROOT` to a consistent SDK with `include/onnxruntime_cxx_api.h` and
`lib/onnxruntime` for the host platform. API23 or newer is required. The selected Linux cloud
profile pins Microsoft's official `Microsoft.ML.OnnxRuntime` NuGet1.23.2 archive by SHA256.
[The preparation script](../../Tools/AI/PrepareOnnxRuntime.py) verifies the archive before extracting
only the Linux x64 CPU headers/libraries/license and records their hashes. It never runs binaries.
The SONAME alias is supplied alongside the library. Engine Monolithic builds still use this
external dynamic CPU SDK; this is not a fully static or GPU provider package.

`CreateOnnxPolicyRuntime(model_bytes, config)` validates/copies an immutable policy ID/version,
action table and model, then creates an actual ONNX session from memory. It requires exactly one
float32 input `[dynamic_batch, observation_dimensions]` and one float32 output
`[dynamic_batch, action_count]`. Both batch dimensions must be dynamic. Policy IDs are 1–128 bytes,
without embedded NUL; versions are nonzero. Observation dimensions/action columns are 1–256;
configured maximum batch is 1–1024 and maximum admitted model is at most64MiB. Each action ID must
be nonzero/unique, direction/facing components finite within [-1,1], speed finite within [0,1000],
and movement mode known. The host owns column meaning, coordinate axes and model/schema identity.
Direction normalization remains a gameplay-consumer decision.

Each evaluation requires nonzero distinct agent IDs, exact-width finite observations and a batch
within the configured bound. It creates a real CPU float tensor, executes the supplied graph and
validates actual output type/shape and every score before publishing. Each row selects the first
maximum score in configured column order, including exact ties, and returns the corresponding
common `AIAction` in input order. Scores are not assumed to be probabilities. Empty input publishes
an empty Ready batch without calling ONNX. Failed input/output checks return Invalid; an ONNX run
exception returns Unavailable. Existing output remains unchanged in either case. Standard allocation
exceptions may propagate before publication. Failed creation returns null; the host chooses its
existing common fallback when no model/session was admitted.

Session execution is synchronous and sequential with one intra/inter-op thread, CPU provider only,
no graph optimization, CPU arena or memory-pattern caching. No application jobs, model reload,
network requests, filesystem model lookup, callbacks, world mutation or GPU work are added. Model
and configuration storage outlive the session, and caller bytes may be released after creation.
PolicyId borrows immutable storage until destruction. The object is caller-owned, externally
synchronized and not thread-safe. Calls through the common driver/self-play path preserve gameplay
control through AIAction rather than creating a second transform authority.

The host must admit trusted models. Byte/IO/batch quotas do not sandbox arbitrary internal ONNX
graph memory or computation, and inference cost remains model-dependent. Cross-platform bitwise
score equality, GPU/mobile providers, trained model quality, production model
signing/deployment and distributed training remain separate gates.

✅ Selected Linux native acceptance passed at `27ca7485` across four profiles (114 required executions). See [source-bound graph, fallback and self-play evidence](../../Tests/AI/onnx-policy-validation.md).
Fixture generation uses pinned [Python model tooling](../../Tools/AI/onnx-fixture-requirements.txt)
only inside manually requested native CI. Production consumers with BUILD_TESTING=OFF need no
Python ONNX package. For tests, install the pinned fixture requirements in an isolated virtualenv
and explicitly pass `-DPython3_EXECUTABLE=<venv>/bin/python3`; changing PATH alone does not override
a parent `Python3_ROOT_DIR`. The cloud workflow also retains each verified SDK receipt beside its
native summary/JUnit. No SDK/model binary is committed to this repository.


The Core-only [JobPolicyRuntime adapter](../AI/README.md#background-policy-inference-and-source-time)
can exclusively own this synchronous session for background execution. Only the worker calls the
session; observations/model ownership survive the owner and late results retain their capture tick.
Epoch reset and bounded retirement suppress cancelled/replaced outputs without forcibly interrupting
ONNX. ✅ Actual job tests passed in all four selected Linux profiles; see [native acceptance](../../Tests/AI/policy-jobs-validation.md).


The owning [self-play environment job adapter](../AI/README.md#background-self-play-environment-execution)
can consume copied common actions from `JobPolicyRuntime` on the same host-managed Core pool.
The host collects a policy result at its capture tick before submitting the ordered action batch to
the environment session. Policy and environment epochs are explicit host identities; neither adapter
implicitly resets the other. Environment cancellation/failure requires a newer environment reset
because simulation mutations cannot be rolled back. AI does not acquire an inference dependency.
Actual CPU model → policy job → environment job acceptance passed ✅ in all four selected Linux
regular profiles. See [the loop and bounded validation](../../Tests/AI/self-play-jobs-validation.md).

Selected Linux native acceptance passed ✅ at `c5797d9baf11098a9c606f0f526436abfcac3749` in manual
[run 47710262206](https://github.com/jimlee1972/Nexora/actions/runs/47710262206):1,674 required executions
(1,240 regular +398 retained focused +36 retained Monolithic faults),13 selected successful jobs.
All13 ZIP/source/recipe/JUnit/registry/raw-log/SDK/compiler identities and old/new proofs were
independently verified. The [receipt](../../Tests/Hardening/self-play-jobs-native-acceptance-2026-12-06.json) retains460 canonical source hashes,24 domain inputs
and five acceptance controls. The four new cases passed in all four Linux regular profiles;
other host/GPU/fault scopes retain their existing boundaries. Physical/non-Linux new API/production/
distributed training/full V2-M7 remain open.


The [owning asynchronous multi-world coordinator](../AI/README.md#owning-asynchronous-self-play-orchestration)
can own a distinct CPU ONNX session per environment through JobPolicyRuntime. It holds the policy
capture clock until ready, applies owning common actions through environment jobs, and bounds actual
charged work across its registrations. Sessions/model schema and environment semantics remain host
choices; no reverse AI dependency, shared mutable session, fallback trainer or distributed service is
added. Cancellation retains actual work charges through nonblocking retirement. Native acceptance
of this new coordinator passed ✅ in all four selected Linux regular profiles; see [scope](../../Tests/AI/self-play-orchestration-validation.md).

Selected Linux orchestration acceptance passed ✅ at `b815ea8a57e7b9cd37bc390b775b31b3084d667f` in manual
[run 47715332710](https://github.com/jimlee1972/Nexora/actions/runs/47715332710):1,690 required executions
(1,256 regular +398 retained focused +36 retained Monolithic faults),13 selected successful jobs.
All13 ZIP/source/recipe/JUnit/registry/raw-log/SDK/compiler identities and old/new proofs were
independently verified. The [receipt](../../Tests/Hardening/self-play-orchestration-native-acceptance-2026-12-06.json) retains464 canonical source hashes,28 domain inputs
and five controls, plus the prior environment-job receipt by exact hash. The four new cases passed
in all four Linux regular profiles. Retained other host/GPU/offline Metal/fault scopes are separate.
Physical/non-Linux new API/production/distributed training/full V2-M7 remain open.


Optional [self-play experience recording](../AI/README.md#owning-self-play-experience-delivery)
exports exact applied common actions from each owned CPU policy job with the preceding observations,
actual environment result/rewards, cached policy identity/version and three logical source clocks.
An unconsumed record pauses its own world before another inference. Copies failing after native
collection retry delivery from the same owning result without rerunning ONNX or simulation.
NXSP v1 packets retain owning values; the host owns policy schema/session/agent/reward meaning and
transport authentication. This adds no reverse AI dependency, trainer, signing or model deployment.
The appended C++ recording configuration requires consumer rebuilds; recording defaults OFF.
Native acceptance of the new data handoff passed ✅ in all four selected Linux regular profiles; see [scope](../../Tests/AI/self-play-experience-validation.md).

Selected Linux experience acceptance passed ✅ at `0416c3d1460ce92f1fc380285b6d6fe7faf55ede` in manual
[run 47721889445](https://github.com/jimlee1972/Nexora/actions/runs/47721889445):1,706 required executions
(1,272 regular +398 retained focused +36 retained Monolithic faults),13 selected successful jobs.
All13 ZIP/source/recipe/JUnit/registry/raw-log/SDK/compiler identities and old/new proofs were
independently verified. The [receipt](../../Tests/Hardening/self-play-experience-native-acceptance-2026-12-07.json) retains468 canonical source hashes,32 domain inputs
and five controls, plus the prior orchestration receipt by exact hash. The four new cases passed in
all four Linux regular profiles. C++ consumers must rebuild for the appended config; the exact
default pipeline/snapshot-stats-phase layouts and stable C ABI remain as scoped above.
Retained other host/GPU/offline Metal/fault scopes, physical/non-Linux new API, production/distributed
training, Shipping trainer stripping and full V2-M7 remain separate gates.


Optional [explicit episode reuse](../AI/README.md#explicit-self-play-episode-reuse) retains each
world's existing owned CPU ONNX provider/session across new environment resets. BeginEpisode changes
the common policy epoch/cache and supplied environment seed without rebinding or invoking inference;
later actual jobs retain strict input clocks and emit the same common actions and owning experiences.
Providers with private recurrent state retain responsibility for their own reuse semantics. This
does not add a provider reset hook, learned-quality claim, model deployment or reverse AI edge.
Native repeated-session inference passed ✅ in all four selected Linux regular profiles; see [scope](../../Tests/AI/self-play-episodes-validation.md).

Selected Linux explicit episode reuse passed ✅ at `f1f43601eb71d59c5941d6cc59f4d8baca00d8b2` in manual
[run 47725709668](https://github.com/jimlee1972/Nexora/actions/runs/47725709668):1,722 required executions
(1,288 regular +398 retained focused +36 retained Monolithic faults),13 selected successful jobs.
All13 ZIP/source/recipe/JUnit/registry/raw-log/SDK/compiler identities and all old/new exact proofs
were independently verified. The [receipt](../../Tests/Hardening/self-play-episodes-native-acceptance-2026-12-07.json) retains470 canonical source hashes,34 domain
inputs and five controls, plus the prior experience receipt by exact hash. The four new cases passed
in all four Linux regular profiles, including48 actual CPU ONNX sessions each reused across four
episodes. Current public data layouts, old enum ordinals, NXSPv1 and stable C ABI are unchanged;
the default one-episode pipeline is preserved. Retained other host/GPU/offline Metal/fault scopes,
physical/non-Linux new API, production/distributed training, Shipping trainer stripping and full
V2-M7 remain separate gates.


Optional [episode-boundary policy replacement](../AI/README.md#episode-boundary-policy-replacement)
accepts a host-prepared new CPU policy/session through the coordinator's four-argument BeginEpisode.
The old session stays usable if binding fails; a successful quiescent binding releases its ownership
before later environment/policy jobs. Same ID/version with changed weights still uses the new model
and epoch; new identity/version metadata is recorded exactly when provided. The unchanged retaining
overload can reuse that replacement in subsequent episodes. Session/model creation is still explicit
host work; CpuPolicy itself remains immutable. No download/signing/deployment, GPU provider, universal
recurrent reset, trained-quality or reverse AI edge is added. Native replacement acceptance passed ✅
in all four selected Linux regular profiles;
see [scope](../../Tests/AI/self-play-policy-validation.md).

Selected Linux episode-boundary policy replacement passed ✅ at `c0daaf0fd9c9b4b55b611409c08d9f0ff24bdf64` in manual
[run 47729426990](https://github.com/jimlee1972/Nexora/actions/runs/47729426990):1,738 required executions
(1,304 regular +398 retained focused +36 retained Monolithic faults),13 selected successful jobs.
All13 ZIP/source/recipe/JUnit/registry/raw-log/SDK/compiler identities and all old/new exact proofs
were independently verified. The [receipt](../../Tests/Hardening/self-play-policy-native-acceptance-2026-12-07.json) preserves472 canonical source hashes,36 domain
inputs and five controls, plus the prior episode-reuse receipt by exact hash. Four new cases passed
in all four Linux regular profiles, including144 actual CPU ONNX sessions using two distinct weight
models, same-ID/version replacement, retaining that replacement and later changed ID/version.
The old retaining API/pipeline, public data layouts/old enum ordinals/NXSPv1/stable C ABI remain
unchanged. Retained other host/GPU/offline Metal/fault scopes, physical/non-Linux new API, production
model provisioning/signing/deployment, distributed training, Shipping trainer stripping and full
V2-M7 remain separate gates.
