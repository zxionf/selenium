# Changelog

All notable changes to `sele` are recorded here. The `.sele` on-disk structure is
versioned separately: 0.22.x only accepts the current v2 layout and rejects
anything else with exit code 4.

## 0.22.x — structural hardening

### 0.22.41
- Split the monolithic command files: `task.cpp` and `step.cpp` now only declare the
  command group and its view; subcommands live in `task_commands.cpp` /
  `step_commands.cpp`, with shared structs/helpers in `task_shared.hpp` /
  `step_shared.hpp`.
- `task.cpp` is 171 lines and `step.cpp` is 164 lines.

### 0.22.40
- M2-5 closed: `util/view` (`Row`, `text`, `list_text`, `to_json`) backs the
  plan/line/task/step list output, so text and JSON come from one row model.

### 0.22.38–0.22.39
- Added `util/view`; migrated `plan/line/task list`; `step list` now prints one
  line per step and marks the current step with `*`.

### 0.22.36
- Removed the redundant `src/cli/commands.hpp`; command declarations live in
  `src/cli/common.hpp`.

### 0.22.35
- `make_context` no longer calls `std::exit`; compatibility failures throw
  `SeleError` and go through the unified error path (still exit code 4).

### 0.22.34
- End-to-end suite passes 83/83 with `jq` available; version assertion no longer
  hard-codes a release number.

### 0.22.33
- `fail` now throws `cli::SeleError`; `add_command` and `main` catch it and print
  `Error`/`Suggestion` with the original exit code (1/2/3/4).
- Added `src/cli/error.hpp`.

### 0.22.32
- Migrated all `git` write commands to the command wrapper: `commit`, `stash`,
  `stash pop`, `branch create`, `branch switch`, `reconcile`.

### 0.22.29–0.22.31
- Migrated `status`, `next`, `tree`, `log`, `check`, `log compact`, and
  `decision record`.

### 0.22.22–0.22.28
- Completed the `task`, `step`, `plan`, and `line` command groups on top of
  `cli::add_command`.

### 0.22.7–0.22.21
- Added `core/status.hpp` and migrated every status literal.
- Introduced `cli/spec.hpp` (`add_command`, `SeleError`) and migrated commands
  incrementally while keeping exit codes and JSON fields stable.

### 0.22.4–0.22.6
- `SELE_LOCK_TIMEOUT_MS` for lock waits; `--quiet`, `SELE_NO_HINTS`,
  `sele help [command]`, colored `config`, and improved `log`/`tree` output.

### 0.22.0–0.22.3
- Unified refs/context helpers, tolerant status transitions, cross-platform git
  execution without a shell, optimistic `Task.rev` concurrency, `.sele` lock,
  full color support, shell completion, contextual command defaults, and
  empty-state guidance.

## Compatibility promises

- Exit codes: `0` ok, `1` usage, `2` state conflict, `3` check failed,
  `4` environment.
- JSON output only grows: existing fields are not renamed or removed.
- `.sele` is not migrated. Unsupported layouts are rejected.
- `git` is read-only for agents; `sele git commit` and friends require explicit
  user approval.
