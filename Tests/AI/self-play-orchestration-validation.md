# Owning asynchronous self-play orchestration validation

Status: implementation pending authorized manual cloud acceptance. No local configure/compiler/
build/CTest or model generation is run. Physical acceptance is deferred; full V2-M7 remains open.

The Core-only coordinator owns separate policy/environment adapters and budgets registered worlds,
actual charged jobs and round-robin service/submission per host tick. Its held policy input clock
is distinct from later environment dispatch time. Cancel retains charges until actual retirement;
ordinary allocation exceptions consume the host tick and can leave earlier work committed.
See the [ownership/threading/error contract](../../Engine/AI/README.md#owning-asynchronous-self-play-orchestration).

Four new cases are required in every Linux client/headless Modular/Monolithic regular profile:

- `ai.self_play_orchestration`:256 three-world cohorts/3072 steps/3840 full frames against synchronous
  bridge controls, legacy seed derivation, independent shifted policies sharing agent/model IDs,
  varying global/service budgets, worker-only callbacks, held source clocks, natural completion,
  explicit retirement and owning snapshots after environment/model/coordinator teardown.
- `ai.self_play_orchestration_limits`: simultaneous gated resets, charged cancellation/registration
  and progress while another worker remains blocked, nonreused IDs, explicit terminal policy reaping
  and worker refusal, owner-first teardown of either callback type, provider identity/output/error/
  Deferred failures and healthy-world isolation, typed environment errors, explicit truncation,
  stopped reset/inference/step retry with independent capture clocks, MAX fences, constructor and
  actual64-world limits, consumed candidates, counted Add admission faults, counted partially
  committed Tick allocation failures, consumed failed tick/later-tick recovery without replay,
  and same-pool lifecycle/snapshot/construction refusal.
- `ai.self_play_orchestration_process`: separate actual-coordinator producer accepts256 independent
  64-bit base seeds. Python independently recomputes SplitMix seeds, finite-state round-robin service,
  charged-job/submission/collection counts, held policy/environment clocks, per-world first-argmax
  action effects, observations/rewards and exact termination;3840 unique frames/7680 rows are checked.
- `ai.self_play_orchestration_onnx`:32 three-world cohorts/384 steps with96 distinct real generated
  CPU MatMul/Add/Relu ONNX sessions behind policy jobs and environment jobs. Scalar first-argmax,
  all action columns, full synchronous frames, budgets and capture stamps are independently checked.

`build.onnx_policy_profiles` additionally verifies the coordinator source in all eight actual configured
profiles with the retained Core-only/headless/optional-inference graph checks. The configuration test
and real fixture generation run only in the manual Action.

The planned13 selected jobs cover1690 cases:1256 regular (415 client+213 headless per link mode),
398 retained focused and36 retained Monolithic fault cases. New cases execute only in four Linux
regular profiles; other hosts/GPU/offline Metal/fault scopes retain their prior evidence boundaries.
All previous cases/proofs remain required. A source-bound receipt and four frozen read-only original-
job/registry/raw-log audits gate accepted documentation. No production/distributed trainer, simulation
rollback, arbitrary provider resource/deadline, physical/non-Linux new API or full-milestone claim.
