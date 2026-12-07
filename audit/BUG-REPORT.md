# Kinetic Security & Bug Audit (static deep-dive)

Scope: static code review of `master` (Kinetic 0.2.3 snapshot cloned for audit).  
Focus: safety, robustness, and correctness in updater/module/wallpaper install paths, IPC/engine command handling, and Hyprland integration.

No code fixes were applied to the codebase in this PR branch; this report documents findings and includes **suggested patch files** in `audit/suggested-fixes.tar.gz`.

## Findings

### 1) `kinetic wall remove` fails when the wallpaper engine is unavailable (local removal blocked)
- **Severity:** Medium (user-facing data management bug / availability)
- **Location:** `lib/wallman.py:223-228` (`remove()`)
- **What happens:**
  - `remove()` validates input, confirms, then calls `wall_bin()` and runs `kinetic-wall current` / `kinetic-wall next` *before* deleting the wallpaper directory.
  - `wall_bin()` raises `Refused("the wallpaper engine (kinetic-wall) is not installed")` when the engine binary is missing/broken.
- **Impact:** Users cannot remove a previously added wallpaper from `~/.config/kinetic/wallpapers/<id>` in a broken/partial install state, even though removal is just a local directory deletion. The "switch away first" safety step is useful, but it should not be mandatory when the engine cannot be queried.
- **Reproduction (static/functional):**
  1. Add a wallpaper (or create a valid wallpaper dir under `~/.config/kinetic/wallpapers/foo`).
  2. Remove/rename `kinetic-wall` binary so `wall_bin()` cannot find it.
  3. Run `kinetic wall remove foo --yes`.
  4. Command errors with "the wallpaper engine..." and the wallpaper directory remains.
- **Suggested fix:** Make the "switch away if currently shown" step best-effort: if `wall_bin()`/query fails, warn (or skip) and proceed with local removal. Only fail hard on actual filesystem removal errors.

### 2) `wallman.py --json` error path mixes machine JSON with human stderr text
- **Severity:** Low/Medium (CLI contract bug; breaks automation)
- **Location:** `lib/wallman.py:291-295` (`fail()`)
- **What happens:**
  - In JSON mode it prints `{"error": ..., "notWallpaper": ...}` to stdout.
  - It then unconditionally prints `kinetic wall: <msg>` to stderr and returns `1`.
- **Impact:** Callers expecting JSON-only output on stdout in `--json` mode still get extra human error text on stderr (and mixed-mode behavior is inconsistent with a clean machine interface). This complicates scripting/UI wrappers that capture stderr for diagnostics or expect a single structured channel.
- **Reproduction:**
  - Run `python3 lib/wallman.py remove nope --json --yes`
  - Observe JSON on stdout *and* human error text on stderr.
- **Suggested fix:** In JSON mode, emit only the JSON error object (or emit structured error consistently) and suppress the human stderr line; keep human stderr for non-JSON mode.

### 3) `lw_run`/`lw_run_wait` exit-status sentinel parsing can be spoofed or desynced
- **Severity:** Medium (command result integrity bug; potential local command spoofing/confusion)
- **Location:** `modules/wall/src/util.c:241-357` (sentinel emission/parsing), especially `drain()` `271-282`, `finish()` `284-298`, `lw_run_wait()` `331-357`
- **What happens:**
  - Child process wrapper prints `\036exit:<code>\n` after command output (`spawn_piped()`).
  - `finish()` searches for the marker with `strstr(out, "\036exit:")` (first match) and trims output at that point.
  - `drain()` keeps only a sliding tail window when output exceeds 4096 bytes (`memmove` keeps last half), so the real marker can be split/discarded in edge cases.
- **Impact:**
  - A command can intentionally include the sentinel string in its stdout/stderr to spoof/truncate the parsed output and influence the parsed exit status seen by the engine.
  - Large/malformed output near buffer boundaries can cause marker loss, yielding fallback `-1` status / incorrect "no answer" style behavior.
  - This affects internal command execution semantics (`lw_run_wait` is used for Hyprland queries in `mod_hyprland.c`).
- **Reproduction (conceptual):**
  - Run a command through `lw_run_wait` that prints `\036exit:0` in its output before failing; parser will treat first marker as status and discard remainder.
  - Or produce output that forces the 4096-byte sliding window to split the final marker.
- **Suggested fix:** Parse the *last* valid sentinel marker (e.g. `strrstr`-style scan), validate numeric status format, and prefer a delimiter strategy that cannot be confused by command output (or track sentinel separately from captured output). Also make truncation marker-safe.

### 4) Updater can delete local untracked file during rollback path
- **Severity:** Medium (local data loss during failed update)
- **Location:** `lib/update.py:296-313` (`move_checkout()`)
- **What happens:**
  - Before `git checkout -B <branch> <latest>`, the updater removes untracked files that "clash" with the incoming update but are byte-identical to the target version (`os.remove(os.path.join(KINETIC_HOME, f))`, line 305).
  - If validation fails after checkout (`validate()` returns error), it rolls back the git branch/HEAD (lines 307-313) but does **not** restore the removed untracked file.
- **Impact:** A local untracked file (that matched the target commit content) is silently deleted even though the update was rejected/rolled back. The code comment says "set aside for it", but the implementation deletes.
- **Reproduction (scenario):**
  1. In a checkout-mode Kinetic plugin dir, create an untracked file that exists with identical contents in the target update commit.
  2. Make the target commit fail `omarchy-plugin-validate` (or force validator failure).
  3. Run update apply; updater removes the untracked file, checkout succeeds, validation fails, git rolls back, but the untracked file is gone.
- **Suggested fix:** Move conflicting-but-identical untracked files to a temp backup location and restore them on any rollback/error path; only delete the backup after successful update.

### 5) IPC `params` response builder can overflow its fixed buffer on truncation
- **Severity:** High (memory corruption/crash in local daemon process)
- **Location:** `modules/wall/src/ipc.c:73-107` (`params` command handler), response sent in `on_accept()` `148-179`
- **What happens:**
  - `params` uses a fixed `out[262144]` buffer and appends with repeated `snprintf(...)`, accumulating `n += (size_t)snprintf(...)`.
  - It checks `n + 256 < len` before a block, but then performs multiple unchecked `snprintf` calls (options/range/presets/final line) that can advance `n` past `len`.
  - Once `n > len`, subsequent `snprintf(out + n, len - n, ...)` computes `len - n` as a huge `size_t` underflow and writes past the buffer.
  - `on_accept()` clamps the *send length* later, but only after `handle()` has already overflowed the buffer.
- **Impact:** A local IPC client can trigger memory corruption / crash of `kinetic-wall` by causing a large `params` response (many params/options/presets, long strings, or future expansion).
- **Reproduction (conceptual):**
  - Load/run a wallpaper with many params/options or craft params metadata that pushes output near 256KB.
  - Request `params` over the local socket; handler continues formatting past buffer end.
- **Suggested fix:** Track remaining space safely: clamp `n` to `len-1` after each append, stop writing once full, and/or use a small helper that checks remaining capacity before every `snprintf`. Never pass `len - n` when `n >= len`.

## Notes / non-findings (validated during review)
- `lib/update.py:256-265` `lock()` discards the OS fd integer but in CPython this keeps the fd open for process lifetime (leak, but lock still held) — not reported as a race condition.
- Archive/module fetch path (`lib/modman.py`) has multiple size/bounds checks and uses kernel-limited extraction helpers for archives; no bypass was confirmed in this pass.

## Suggested patches
See `audit/suggested-fixes.tar.gz` for **unapplied** patch suggestions corresponding to the findings above.
