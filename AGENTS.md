# Nexora Codex instructions

## Communication

- Reply in Traditional Chinese.
- Keep code, identifiers, commit messages, and pull-request titles in English.

## Required validation

PR compilation is the sole automatic build exception: `pr-compile.yml` compiles and links
Windows/Linux/macOS code for pull requests, with tests disabled and no packaging or acceptance.
All other builds, compiled tests and Editor/SDK/CLI packaging run only through manually initiated
GitHub Actions. Do not automatically run local CMake configure/build, CTest or packaging commands, or
`gh workflow run`, after code changes, commits, pushes, tags, PR updates or environment startup.
A request to change code/workflows is not a request to start a build. Run relevant static checks;
report PR compilation from actual hosted results and other compiled/native validation as pending
until the user explicitly requests a manual run.
Keep underlying build scripts and CLI entry points needed by Actions and Editor game-building.
Do not claim platform validation without actual evidence.

## Repository conventions

- Read the relevant README and roadmap document before changing an architectural boundary.
- Keep `Roadmap/en/` and `Roadmap/zh-TW/` synchronized.
- After every content change, review all roadmap documents for affected delivered functionality.
  Mark every newly completed item with the green `✅` symbol (never `[x]`), keep incomplete items
  unmarked, and record detailed completion status and acceptance evidence in the relevant roadmap,
  module documentation, or evidence files. Do not claim completion without acceptance evidence.
- Keep the repository-root `README.md` (the GitHub README) concise and reader-facing. Roadmap
  coverage there must stay at the level of a brief overall progress or major milestone summary,
  with links to `Roadmap/` for details. Update that summary only when the overall progress or a
  major milestone changes; completing a supporting task does not require a README update.
  Do not append per-task completion entries, implementation histories, test counts/timings,
  CI build numbers, commit hashes, or detailed acceptance logs to the GitHub README. Put those
  details in the relevant roadmap, module documentation, or evidence files instead. Before
  finishing a documentation change, check that the GitHub README has not accumulated such
  detailed progress entries. Follow this rule unless the user explicitly requests otherwise.
- Declare module dependencies in `Config/Modules/modules.json`; optional modules require a feature
  option.
- Update the applicable contract README when ownership, lifetime, threading, error, or deferred-work
  behavior changes.
- Format only touched C++ files with `.clang-format`; do not reformat unrelated files.
- Do not commit `CMakeUserPresets.json` or generated build output.

## Editor interface conventions

- Follow Unity Editor layout and interaction conventions for equivalent supported Editor features.
- Keep Scene/Game viewports focused on content. Use compact icon toolbars for common actions;
  tooltips must name each action and show its shortcut when available. Put detailed guidance
  and secondary settings in contextual menus or popups.
- Present active tools, unsaved changes and read-only access with compact, discoverable indicators.
  Keep actionable errors and warnings visible; place routine confirmations in contextual feedback
  rather than permanent viewport text rows.
- Keep debug counters, runtime/build internals and implementation notes in dedicated diagnostics
  views or the Console. Normal editing surfaces should describe user tasks and current state.
- Preserve command availability, permissions, focus/modal ownership, gesture cancellation and
  keyboard shortcuts when simplifying a layout.
- Make controls usable in narrow docks and at different DPI scales. Wrap or provide an overflow
  entry for toolbars instead of clipping actions. Check representative narrow layouts and 1x/2x
  interaction when changing viewport controls, and inspect the actual rendered Editor.
- Update the Editor controls documentation when moving actions, settings or status feedback.

## Beads Issue Tracker

Use Beads (`bd`) for durable task tracking in this repository. Follow the project skill at
`.agents/skills/beads/SKILL.md` for the required external task paths, bootstrap, pull, prime,
and push workflow.

### Quick Reference

```bash
bd dolt pull             # Synchronize before context or task-graph reads
bd prime                 # Refresh Beads context after a successful pull
bd ready                 # Find available work
bd show <id>             # View issue details
bd update <id> --claim   # Claim work
bd close <id>            # Complete work
```

### Rules

- Follow the Beads skill for every task. Pull before prime and before every task-graph read.
- If any checkout lacks the local database, use the verified bootstrap procedure in the skill.
  Never initialize or replace shared history.
- After changing tasks, dependencies, or shared memory, run `bd dolt push`.
- This GitHub repository is public. Beads tasks and shared memory on `refs/dolt/data` are public
  too: never store secrets, personal private information, or private notes.
- Track configuration and integration files only. Never commit embedded Dolt databases, runtime
  data, or machine-specific settings.
- Keep `DOLT_ROOT_PATH` and `BEADS_DIR` in task-specific paths outside the repository.

## Delivery

- Inspect the final diff and validation results before committing.
- Use an English conventional commit message.
- After committing, prepare a pull request with an English title and a body that summarizes the
  change and lists the exact validation commands and results.

See `CLAUDE.md` for the longer architecture and milestone guidance shared by cloud coding agents.

## Automated Pull Request Workflow

### Standing project authorization

The user granted the following ongoing authorization on 2026-10-14 for
`jimlee1972/Nexora`. Apply it to subsequent tasks in this project unless the user revokes
or narrows it; do not ask the user to repeat authorization for actions within this scope.

- After the applicable local validation passes, automatically commit the requested changes,
  push a feature branch to this repository, and create a PR targeting `main`.
- After local validation passes and the PR is created, enable squash auto-merge for PRs
  created by this agent's work when GitHub's required-check protection gates the actual merge.
  Actual merging must wait for all applicable CI checks and required reviews to pass at the
  current PR head. After those gates pass, automatically squash-merge the agent's own PR
  without asking for another merge confirmation. If required-check protection is absent or
  cannot be verified, do not enable auto-merge while checks are pending: verify successful
  applicable CI and required reviews, recheck the head SHA and merge automatically afterward.
  Never bypass required CI checks or branch protection, merge after failed validation, or
  automatically merge another contributor's PR.
- Synchronize Beads to this repository's existing remote and `refs/dolt/data`. The user
  understands and authorizes that `bd dolt push` synchronizes the full task database, not just
  the current task. Never add secrets, credentials, private personal data, or private notes.
- Verify that Git and Beads destinations belong to `jimlee1972/Nexora` before publishing;
  this authorization does not extend to other repositories or newly selected remotes.
- This records user authorization; it does not disable or override platform approval,
  sandbox, or network policies. If an action remains blocked, preserve the completed work
  and report the action and the stated reason.

For every development task in this repository:

1. Follow all existing AGENTS.md and CLAUDE.md instructions.
2. Start from the latest remote main branch.
3. Implement the requested changes.
4. Run applicable static validation; compiled builds/tests require a user-requested manual Action.
5. Update related documentation when necessary.
6. Commit changes to a feature branch.
7. Push the branch and create a PR targeting main.
8. Automatically complete squash merging for the agent's own PR, subject to the standing
   authorization's CI/review/protection gates above. When verified required-check protection
   prevents premature merging, enable `gh pr merge --auto --squash`. Otherwise, wait for all
   applicable gates, recheck the current head SHA, then squash-merge without another confirmation.
9. Never bypass required CI checks or branch protection.
10. Never automatically merge PRs created by other contributors.
11. If GitHub auto-merge is unavailable, use the verified post-CI merge path above. Report the
    PR URL and the specific remaining blocker only when merging cannot safely proceed.
12. Report the PR URL, test results, and merge status.

Do not require the user to repeat these instructions.

Only create or merge PRs for tasks that actually change
repository files. Do not merge if validation fails.

## Manual build policy (2026-12-02)

The user superseded the earlier release-tag/recovery exceptions: all Editor, SDK, CLI and related
build/package/publish workflows must be manual-only (`workflow_dispatch`). Reusable workflows
may run only under a manually initiated caller. No push, tag, PR, schedule, workflow_run or
repository_dispatch build triggers. Do not add startup/configure or debugger pre-launch builds.
This narrows the standing PR automation authorization: commit/push/PR remain authorized after
applicable static checks, but never dispatch additional builds automatically. Under the
2026-12-07 PR policy below,
merge requires successful current-head PR compilation and required reviews; full-validation
success remains mandatory for release/publication and for any explicitly requested acceptance.
Do not bypass checks or branch protection.
The user reaffirmed automatic own-PR merging on 2026-12-02. A manual-build request and merge
authorization are separate: request missing build authorization only; do not ask for another
merge confirmation after the authorized manual CI and required reviews pass at the current head.

## PR compilation and separate full validation (2026-12-07)

The user's later instruction supersedes the manual-only PR trigger and full-validation merge
requirement above. Pull requests to `main` automatically run **PR Compile** (`pr-compile.yml`):
configure, compile and link the three desktop Development profiles with `BUILD_TESTING=OFF`.
PR checks do not execute tests, documentation audits, sanitizer runs, packaging or native acceptance.
The stable aggregate is `PR compile result`; failure, cancellation or skipped compilation fails it.

**Full Validation** retains `build.yml` and all its existing test, sanitizer, native display,
package and evidence jobs as a separate manual Action. Focused validation/audit and publication
entries remain manual. Full validation is independent of the routine PR merge gate; release and
publication still require their existing successful exact-source manual full-validation gates.
Own-PR merging still waits for successful current-head PR compilation, required reviews and all
configured GitHub protection gates. Never alter protection to bypass an existing requirement.
Local native builds and extra manual dispatches still require an explicit user run request.
