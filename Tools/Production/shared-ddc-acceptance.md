# Shared DDC reference-service acceptance

Cloud Linux reference scope, 2026-12-02. This implements an authenticated persistent service and
production commandlet client. It does not certify externally hosted availability, a production HTTPS
proxy, multi-tenant authorization, remote job scheduling or shader/HLOD compiler execution.

`build.shared_ddc_service` starts a real service process on an ephemeral loopback port and checks:

- Two independent cook processes with separate local caches produce matching deterministic keys,
  artifact hashes and bytes through the service; a cold remote hit fills local storage without
  spawning the import worker.
- Sixteen concurrent identical remote writes coalesce. A conflicting write returns failure and
  preserves the original bytes. Conflicting concurrent local writes publish one complete winner
  without replacing it or leaving temporary files.
- Restart preserves committed content. Offline warm reads and cold local import remain available.
- Wrong authentication, duplicate authentication/length headers, traversal/query paths, chunked
  requests, wrong digests and declared oversized bodies are rejected. Full storage returns 507
  without publishing a new key. Deliberately corrupted disk content returns 500 instead of data.
- HTTP redirects are refused without forwarding credentials. Non-loopback HTTP, URL credentials,
  queries and path prefixes are invalid client configuration.

Validation:

| Commands | Result |
| --- | --- |
| `cmake --preset linux-development` | PASS |
| `cmake --build --preset linux-development` | PASS |
| `CTEST_PARALLEL_LEVEL=4 ctest --preset linux-development` | PASS: 288 registered, 270 passed, 18 environment skips, zero failures |
| `python3 Tools/Production/TestSharedDdc.py` | PASS, including final cache-hit and duplicate-header checks |
| `python3 Tools/Production/TestNexoraTool.py` | PASS |
| `python3 -m py_compile Tools/Production/SharedDdc.py Tools/Production/TestSharedDdc.py Tools/Production/NexoraTool.py` | PASS |
| Changed Markdown links and `git diff --check` | PASS |

The full Development gate uses the latest main baseline 33aeba3f, independently of the pending
navigation, animation and native-network PRs. Its 18 skips concern unavailable display/Vulkan tests
and the optional font-bake tool; the DDC test has no skipped cases. This change adds no native linkage
or third-party dependency, and modifies no tracked presets or workflow triggers. Linux Cloud uses
Python 3.12.14, GCC14.2, CMake4.5.1, task-local Clang/X11/Vulkan tooling and a writable XDG_STATE_HOME.
HTTPS certificate validation uses the standard Python HTTPS client defaults; an external TLS proxy
and non-Linux service/filesystem execution have not been exercised by these loopback tests.
