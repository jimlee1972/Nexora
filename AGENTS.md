# Nexora Codex instructions

## Communication

- Reply in Traditional Chinese.
- Keep code, identifiers and commit messages in English.

## Required validation

All builds, compiled tests and Editor/SDK/CLI packaging run only through manually initiated
GitHub Actions. Do not automatically run local CMake configure/build, CTest or packaging commands, or
`gh workflow run`, after code changes, commits, pushes, tags, or environment startup.
A request to change code/workflows is not a request to start a build. Run relevant static checks;
report compiled/native validation as pending until the user explicitly requests a manual run.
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
- Deliver by direct push. Do not create, wait for or automatically merge a pull request.
- Verify the remote branch after pushing. Report the branch, commit SHA, validation results
  and pending checks. References to past pull requests in evidence describe those runs only.

See [CLAUDE.md](CLAUDE.md) for architecture and milestone guidance.

## Standing project authorization

These instructions apply to `jimlee1972/Nexora` until the user changes them.
Direct delivery supersedes the earlier pull request and auto-merge instructions.

- Start from the latest `origin/main`. After applicable static checks pass, commit the requested
  changes and push directly to `main` unless the user specifies a different branch.
  If the remote advances, fetch and reconcile the changes, then repeat the affected checks.
  Never force-push or overwrite someone else's work.
- Never bypass required checks or branch protection. Release and publication still require
  successful manual full validation of the exact source.
- Synchronize Beads to this repository's existing remote and `refs/dolt/data`. The user
  understands and authorizes that `bd dolt push` synchronizes the full task database, not just
  the current task. Never add secrets, credentials, private personal data, or private notes.
- Verify that Git and Beads destinations belong to `jimlee1972/Nexora` before publishing;
  this authorization does not extend to other repositories or newly selected remotes.
- This records user authorization; it does not disable or override platform approval,
  sandbox, or network policies. If an action remains blocked, preserve the completed work
  and report the action and the stated reason.
