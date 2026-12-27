# Explicit self-play episode reuse validation

✅ Status: selected Linux explicit episode reuse accepted in authorized manual cloud acceptance.
Physical acceptance is deferred;
full V2-M7 remains open. No local configure/compiler/build/CTest/model code generation is executed.

See the [ownership, lifetime, epoch, clock and refusal contract](../../Engine/AI/README.md#explicit-self-play-episode-reuse).
BeginEpisode is explicit and nonallocating: terminal + no actual work + all owning data consumed.
The exact host seed and a strictly newer nonreserved epoch are published with PendingReset, retaining
world/environment/model identities. Policy invalidation reserves episode+1; the next episode must
exceed that fence. Host/submission clocks persist; host MAX and epoch0/MAX are refused. Initial
epoch1/seed and default one-episode behavior, public data layouts, enum ordinals and NXSPv1 stay intact.
Provider-private recurrent state is not reset by the common epoch operation.

## Native cases

- `ai.self_play_episodes`:64 three-world cohorts ×8 explicit episodes,1,536 resets and5,376 actual
  steps/6,912 owning records. Repeated recorded/default co-running phases and all job counters match;
  independent synchronous bridges check complete reset/before/applied-action/after/reward/done and
  truncation data. Vary fair budgets/actual work caps, preserve the initial legacy mixed seed, use
  exact caller seeds/epochs later, verify source clocks, nonallocating restarts, resource lifetime,
  no callback replay/new IDs, all common action columns and owning NXSP roundtrip after teardown.
- `ai.self_play_episodes_limits`: poison caller allocation during admission/refusal, exact snapshot/
  counter/fence preservation on unknown/active/pending/terminal-unconsumed/old/reserved epoch refusal,
  same-pool worker refusal, stopped-pool later-tick progress, maximum usable epoch and exhausted host
  clock; queued cancellation, actual blocked running environment and inference keep their charges
  until terminal collection/reaping. A real collected-result publication allocation failure blocks
  restart until resolved/cancelled. Ready data cancellation and environment/policy failure recover on
  explicitly newer episodes without rebinding, replay or destruction of the owned provider.
- `ai.self_play_episodes_process`:128 inputs ×4 episodes per world,6,912 exact NXSP packets from the
  actual coordinator. The independent Python scalar seed/action/environment/reward/phase/round-robin/
  job-cap/backpressure oracle advances each world only after consumer delivery and compares the full
  source/epoch/seed/LE/IEEE/CRC transcript. Epochs1/5/9/13, source-clock retention, independently delayed
  consumers, Done and Truncated paths are required. No engine code is imported by the oracle.
- `ai.self_play_episodes_onnx`:16 three-world cohorts ×4 episodes reuse exactly48 real CPU ONNX
  sessions,192 resets and672 inference/step jobs/864 records. Actual common actions/rewards and all
  output columns compare scalar/synchronous/default controls, with exact epochs/seeds/source clocks,
  owning codec and eventual teardown; no session is recreated for a new episode.

The existing eight actual configured graph cases additionally check the exported episode API in the
Core-only coordinator and retain headless/optional ONNX boundaries. No module/SDK edge is added.
All previous tests and exact proof dictionaries remain mandatory. All13 selected manual jobs passed
1,722 executions:1,288 regular (423 client+221 headless per link mode),398 retained focused,
36 retained Monolithic faults. New cases run only in four Linux regular profiles; retained other
host/GPU/offline Metal/fault scopes do not certify this API on those platforms. A source-bound receipt
and four original-job registry/raw-log audits gate accepted documentation. Production/distributed
training, provider-private reset, model rollout, physical devices, non-Linux new API, Shipping trainer
stripping and full V2-M7 remain separate gates.

## Source-bound acceptance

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

Four frozen read-only audit groups verify original successful source/run/jobs, exact required
registries and raw-log SHA256 digests for the final documentation revision. They do not rebuild or broaden
the original native scope.
