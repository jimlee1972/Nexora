# Owning self-play environment jobs validation

✅ Selected Linux native acceptance passed. No local configure, compiler, build, CTest or model generation was run.
This foundation keeps V2-M7 and distributed training open; physical validation is deferred.

`SelfPlayEnvironmentJobs` transfers one independent environment into Core workers, preserving an
owning reset/step result stamped with the accepted epoch and source tick. See the
[ownership/threading/error contract](../../Engine/AI/README.md#background-self-play-environment-execution).
The existing synchronous bridge and coordinator remain available.

The manual Linux matrix requires four new cases in each Modular/Monolithic client/headless profile:

- `ai.self_play_jobs`:256 deterministic episodes/2048 steps against an independent synchronous bridge,
  full frames, concurrent independent sessions, gated copied actions, worker-only callbacks, source
  stamps, terminal reset requirements and owning output after teardown.
- `ai.self_play_jobs_limits`: queued/running/completed/ready cancellation, cancellation over mutation
  plus exception, charged slot retention, fresh reset recovery, owner-first destruction, environment
  failures, malformed outputs and logical quotas, exact48-byte frame and step limits, constructor
  bounds, poisoned no-allocation input checks, counted caller submission allocation failures with
  same-tick retry, stopped pool, same-pool worker refusal and nonwrapping64-bit fences.
- `ai.self_play_jobs_process`: a separate actual adapter producer accepts256 independent64-bit seeds;
  Python recomputes2304 frames/4608 rows, scalar observations/rewards, ordered action effects,
  termination and epoch/tick/reset requirements without importing engine code or a reference provider.
- `ai.self_play_jobs_onnx`: the existing real generated MatMul/Add/Relu CPU model runs inside an owned
  `JobPolicyRuntime`; its actions feed actual environment jobs for32 episodes/256 steps. Independent
  scalar first-argmax and synchronous environment controls check every action/frame/source stamp.
  This does not evaluate trained policy quality.

`build.onnx_policy_profiles` additionally verifies the new AI source in all eight actual configured
profiles, Core dependency, reverse-edge exclusion, optional inference stripping and renderer-free
headless graphs. This configuration test runs only in the manual Action.

The13 successful selected jobs cover1674 executions:1240 regular cases (411 client and209 headless per
link mode),398 retained focused cases and36 retained Monolithic allocation-fault cases. The four new
cases execute only in the four Linux regular profiles. Other host/focus/GPU scopes retain their
previous evidence boundaries. The logical quotas do not bound arbitrary provider internals, guarantee
forced interruption, rollback simulations or imply a production/distributed trainer.

## Source-bound acceptance

Selected Linux native acceptance passed ✅ at `c5797d9baf11098a9c606f0f526436abfcac3749` in manual
[run 47710262206](https://github.com/jimlee1972/Nexora/actions/runs/47710262206):1,674 required executions
(1,240 regular +398 retained focused +36 retained Monolithic faults),13 selected successful jobs.
All13 ZIP/source/recipe/JUnit/registry/raw-log/SDK/compiler identities and old/new proofs were
independently verified. The [receipt](../../Tests/Hardening/self-play-jobs-native-acceptance-2026-12-06.json) retains460 canonical source hashes,24 domain inputs
and five acceptance controls. The four new cases passed in all four Linux regular profiles;
other host/GPU/fault scopes retain their existing boundaries. Physical/non-Linux new API/production/
distributed training/full V2-M7 remain open.

The owning environment feature was accepted by the original source run. Four subsequent frozen
read-only audit groups verify that original run and its jobs/registries/raw-log digests before the
documentation PR merges; they do not rebuild or broaden the native scope.
