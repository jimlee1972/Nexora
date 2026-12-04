# Background policy jobs — native acceptance pending

`JobPolicyRuntime` submits exclusively owned synchronous policies to Core jobs and publishes common
AIAction batches through the clocked IPolicyRuntime contract. The selected implementation and tests
are authored; no native acceptance is claimed until the exact-source manual cloud matrix passes.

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

The recipe now requires40 client and21 headless cases per link mode (122 executions). Historical
[114-case ONNX evidence](../Hardening/onnx-policy-native-acceptance-2026-12-04.json) retains its own
source and recipe and does not accept these new requirements. No local configure, build, CTest or
inference is run. Physical/device/GPU acceptance is deferred; trusted model deployment, distributed
training and full V2-M7 acceptance remain open.
