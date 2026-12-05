# Background policy jobs — selected Linux native acceptance ✅

`JobPolicyRuntime` submits exclusively owned synchronous policies to Core jobs and publishes common
AIAction batches through the clocked IPolicyRuntime contract. The selected implementation and tests
passed the exact-source manual Linux cloud matrix at `b67594da`.

`ai.policy_jobs` uses actual Core workers and controlled gates to check owned input snapshots,
nonwaiting publication, newest pending input, queued cancellation, changed-agent and stale-result
rejection, stopped-pool same-tick retry, dispatch budgets, monotonic clocks, reset/epoch isolation,
serial session execution, bounded retired models, failed replacement, provider exceptions/invalid
output/metadata and nonwaiting owner destruction with worker-owned lifetimes. Common-driver tests
check original source time, age expiration, missing/future/stale stamps, reset invalidation and
synchronous provider compatibility.

`ai.onnx_policy_jobs` queues two actual CPU ONNX sessions behind a controlled worker, verifies
independent action selection with the same agent ID in different owners, mutates caller inputs to
check ownership, and passes real background results through the common driver. Reset/fallback,
stopped-pool retry and late actual results are checked using real generated MatMul/Add/Relu graphs.
The existing synchronous CPU, self-play, navigation and eight-profile/missing-SDK cases remain required.

✅ Manual [Cloud Action 47267666841](https://github.com/jimlee1972/Nexora/actions/runs/47267666841) passed at source `b67594da70ab67fd1d9775d1e2c93fba2913c461`:
Linux Development client/headless × Modular/Monolithic, 40 + 40 + 21 + 21 =122 executions,
zero skips/failures/errors. Independently downloaded JSON/JUnit sets matched exact source, recipe
and required case names; all four SDK receipts matched the pinned official archive and extracted
file hashes. Client optional text/media stripping retained Runtime. The unselected 2D diagnostics
job was skipped. [PR865](https://github.com/jimlee1972/Nexora/pull/865) merged as `644eaf5770bd96a1bd1b1ddd0e437279642ff6c5`,
with the same tree as the native source. The [durable source-bound receipt](../Hardening/policy-jobs-native-acceptance-2026-12-04.json)
records original artifacts, evidence hashes and SDK provenance. Historical
[114-case ONNX evidence](../Hardening/onnx-policy-native-acceptance-2026-12-04.json) retains its own
source and recipe and does not accept these new requirements. No local configure, build, CTest or
inference is run. Physical/device/GPU acceptance is deferred; trusted model deployment, distributed
training and full V2-M7 acceptance remain open.
