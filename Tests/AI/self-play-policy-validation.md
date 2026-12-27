# Episode-boundary policy replacement validation

✅ Status: selected Linux episode-boundary policy replacement accepted in authorized manual cloud acceptance.
Physical acceptance is deferred;
full V2-M7 remains open. No local configure/compiler/build/CTest/model code generation is executed.

See the [ownership, allocation, failure, threading and epoch contract](../../Engine/AI/README.md#episode-boundary-policy-replacement).
The new four-argument BeginEpisode consumes a host-prepared owned candidate on every outcome. Gates
precede binding; prepared identity/model allocation precedes nonthrowing clean PendingReset/seed/epoch
publication. Failed binding retains the old world and usable provider; the same requested new epoch
is available for a retaining retry. Existing three-argument code remains nonallocating and unchanged.
No automatic model deployment, provider-private reset, data layout, NXSPv1 or module/SDK edge is added.

## Native cases

- `ai.self_play_policy_replacement`:64 three-world cohorts ×4 episodes,768 resets and2,688 actual
  steps/3,456 owning records. Replace under the same ID/version with inverted policy behavior, retain
  that provider for a later episode, then replace with a different ID/version. Recorded/default
  phases/all work counters and direct synchronous bridges compare complete ordered before/applied
  actions/after/rewards, Done/Truncated, epoch/seed/source clocks, cached identities and all action
  columns. New inverted actions must differ from the old policy on the very same input. Count old
  provider construction/destruction, preserve one environment/world ID, verify saved NXSP records
  through later replacements and teardown. Vary fair budgets and actual work caps.
- `ai.self_play_policy_replacement_limits`: candidate consumption on unknown/pending/active/old/
  reserved epoch/exhausted host/worker/unconsumed-terminal/staged/ready refusal, with allocation
  poisoned before pre-bind gates and no candidate identity/evaluation calls. Null/empty/overlength/
  zero-version providers refuse without world mutation. Exhaustively count actual128-byte identity
  and model-ownership Bind allocation failures, preserve full old snapshot/counters/binding, then
  execute that old provider at the same new epoch. Successful MAX-version/128-byte ID binding,
  stopped-pool retry, maximum usable epoch, queued and actual blocked running environment/policy
  cancellation retirement, private publication failure/ready cancellation and failed-provider
  replacement verify ownership, exact metadata, charges, no callback replay and old records.
- `ai.self_play_policy_replacement_process`:128 inputs ×4 episodes per world,6,912 exact owning
  NXSP packets from the actual coordinator. The independent Python scalar seed/signed-weight
  argmax/environment/reward/phase/round-robin/cap/backpressure/clock/LE/IEEE/CRC oracle compares every
  byte across replacement/retention epochs1/5/9/13, same and changed identity/version, independently
  delayed consumers, Done and Truncated outcomes. No engine code is imported by the oracle.
- `ai.self_play_policy_replacement_onnx`:16 three-world cohorts ×4 episodes create144 actual CPU
  sessions for two distinct original/inverted-weight model byte streams,192 resets and672
  inference/step jobs/864 records. Same ID/version replacement changes actual actions; the next
  episode retains that session, then a different identity/version binds a new provider. Independent
  scalar/direct/default controls compare all actions/rewards/source/identity data and owning codec.
  All action columns and the exact constructor count are required. Only the manual native fixture
  generator creates the additional inverted graph; old default projection/model cases are retained.

The existing eight actual configured graph profiles require both retaining and replacement APIs
while preserving Core-only/headless/optional inference boundaries. All old tests and exact proof
dictionaries stay mandatory. All13 selected manual jobs passed1,738 executions:1,304
regular (427 client+225 headless per link mode),398 retained focused and36 retained Monolithic faults.
New cases execute only in four Linux regular profiles. Retained other host/GPU/offline Metal/fault
scopes, non-Linux new API, physical devices, production model provisioning/signing/deployment,
distributed training, Shipping trainer stripping and full V2-M7 remain separate gates. Source-bound
receipt and four original-job/registry/raw-log audits gate accepted documentation.

## Source-bound acceptance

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

Four frozen read-only audit groups verify original successful source/run/jobs, exact required
registries and raw-log SHA256 digests for the final documentation revision. They do not rebuild or broaden
the original native scope.
