# Selectable release packaging: local verification

Date: 2026-12-02 (Asia/Taipei). Source base: `536cdbb7265b9c8f15251c7ff215d605c7ba175a`.

## Implemented scope

- Manual Showcase Release selects all desktops, Windows x64, Linux x64 or macOS arm64.
  Version-tag runs retain all desktop packages and the existing full Build gate.
- Manual Editor Release reuses the Windows x64 DX12 packaging workflow. Artifact-only runs
  require no version. Draft releases require an existing `editor-v*` tag at the run commit and
  the latest full Build triggered by that tag to have succeeded. Failed/pending/missing Build results
  cannot authorize a draft. The tag is rechecked before creation; existing releases are not replaced.
- The caller downloads the original ZIP/checksum and extracted verification results. Publication
  requires startup, game build, extracted Editor Play and no-argument game acceptance, and keeps
  the existing 32-cycle extracted script-reload gate. It never repacks the tested Editor ZIP.
- Editor configuration remains Development/Modular with testing enabled. Shipping disables Editor
  targets. Linux/macOS Editor packaging, physical-device and independent clean-host acceptance
  remain outside this change. Release drafts require separate publication.

## Local results

Debian 13, GCC 14.2, CMake 3.31.6 and Ninja 1.13.2. Missing tools/development files were supplied
in task-owned temporary directories. Clang 19.1.7 was added to PATH for reflection tests, and
`XDG_STATE_HOME` selected a writable task directory for application logs.

| Command/check | Result |
| --- | --- |
| `cmake --preset linux-development` | PASS |
| `cmake --build --preset linux-development` | PASS |
| `ctest --preset linux-development` | PASS: 269 passed, 18 skipped, 0 failed; final rerun 217.73 seconds |
| `python3 -m unittest discover -s Tools/Editor/tests -v` | PASS: 9 tests |
| `python3 Tools/Build/TestDocumentationCI.py` | PASS: 16 tests |
| `actionlint -shellcheck= .github/workflows/build.yml .github/workflows/release.yml .github/workflows/editor-release.yml .github/workflows/editor-windows-package.yml` | PASS with actionlint 1.7.11; optional ShellCheck disabled |
| Changed Markdown/local links and bilingual roadmap pairs | PASS |
| Temporary harness executing the actual platform-selection script | PASS: tag/all/each desktop and invalid input, 6 cases |
| Temporary harness executing actual Editor preflight with stubbed GitHub responses | PASS: artifact/success, unsupported platform, invalid/missing/mismatched tag, failed/running/missing Build, same-name branch/tag, 10 cases |
| Temporary harness executing actual publication script with fixture artifacts and stubbed GitHub | PASS: success, checksum mismatch, missing receipt, failed startup/Play, moved tag, 6 cases |
| Windows CRLF checksum sidecar checked by Linux `sha256sum --check` | PASS |

The first full CTest attempt failed 11 tests because Clang was missing and the default user log
directory was read-only. After correcting the environment, the full gate above passed without
changing test assertions or deadlines. The 18 skips retain existing display/Vulkan/font admission;
they are not native rendering/font passes. No Shipping linkage boundary changed.

The original `3b90ab84c197` GitHub Build found two existing Windows test compilation failures in
both desktop and mimalloc configurations: MSVC C4389 from comparing `optional<uint32_t>` against
signed literals, and C4267 from passing a four-element array's `size_t` count into a `uint32_t` API.
The tests now use unsigned literals and an explicit count cast, matching surrounding code. No
assertions or `/WX` settings changed. Both touched C++ files were formatted with clang-format
19.1.7. Configure, the full Development build and all 287 registered tests were rerun after the
type corrections; the final result is recorded above. The earlier successful full run took
242.53 seconds; the first type-correction rerun took 176.62 seconds. Windows CI must validate the
corrected test sources before merging.

The subsequent `256a5ddc8aaf` desktop Build found the same C4267 count conversion at two calls in
`PackagedSpriteReimportTests.inl`. Both calls now use the same explicit fixed-array count cast.
Only touched ranges were formatted. The complete `PackagedSpritePlayTests.cpp` translation unit
passed a Clang 19.1.7 syntax check using the configured core target's flags plus its Editor public
include paths and `NEXORA_HAS_2D=1`. This is a syntax check, not MSVC or graphical runtime acceptance.
The complete ordinary Linux gate was rerun after this correction; its final result is above.

Both release source checks resolve `refs/tags/<version>` explicitly. A fixture with a same-name
branch/tag mismatch is rejected by this lookup; the original ambiguous short-ref lookup accepts
the wrong source in the negative control. The real historical tag was also resolved through the
fully qualified GitHub commit endpoint. The publication harness was rerun with CRLF sidecars and
the fully qualified moved-tag check; all six cases passed without GitHub writes.

The `5aab2513b8fd` native Windows package and actual Linux-only Release workflow both passed.
The full Build's Linux Editor suite passed 295/296 cases; its sole failure was the missing
`PIL` import in `editor.linux_game_run_console`, before that case could exercise the Editor.
Both graphical Linux setup paths now install `python3-pil` and check its import before configure.
The Linux display job requires that Console case and includes it in the existing early
packaged-Play preflight; the complete Editor suite and all original deadlines remain intact.
Locally, Pillow 12.3.0 and the real Console test module's imports passed, followed by the full
ordinary configure/build/CTest gate above. Earlier successful full runs took 242.53, 176.62 and
246.37 seconds. This setup correction does not change the packaged Editor or its producer;
Windows package acceptance remains tied to its recorded source, not asserted for a newer SHA.

The historical successful `v0.0.0-rc.4` tag Build was read through the actual GitHub API to confirm
that the new tag-name/head-SHA selection identifies the tag run instead of a branch run at the
same commit. The fixture harnesses made no GitHub releases and executed no Windows binaries.

## Native acceptance boundary

This is a local verification snapshot. Windows extracted-package acceptance must run on a
Windows runner for the actual source version before a downloadable release is admitted. macOS
and Windows native validation did not run in this Linux environment. No release tag or published
GitHub Release was created as part of these local checks.
