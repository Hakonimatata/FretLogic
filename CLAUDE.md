# FretLogic – notes for Claude

Guitar transcription and tab studio in C++20 / Qt 6 (MinGW, Windows). Personal project, shared free with friends.
Overview: [README.md](README.md) (features), [ARCHITECTURE.md](ARCHITECTURE.md) (modules), [DEVELOPMENT.md](DEVELOPMENT.md) (build, tests, smoke tests), [ROADMAP.md](ROADMAP.md).

## Talking to the user
- Answer in Norwegian. The GUI, code, comments and commit messages are in English.
- Deliver working, runnable code, not just plans. After each step: what was built, which tests ran (with results), what was not tested, and how to start the program.

## Build and test
- The toolchain lives in `.toolchain/` (no admin, no MSVC). In Git Bash: `source tools/env.sh`, then
  `cmake --build build --target FretLogic fl_tests`. Use those targets: `fl_bench.exe` may be running and fail to link.
- Run the tests from `build/`: `cd build && ./fl_tests.exe`. From the repo root, the SoundFont tests are skipped.
- The user runs `.\build.cmd` (build + tests), `.\build.cmd run`, `.\build.cmd package` (installer in `dist/`) from PowerShell.
- Only `build/` (dev) and `build-release/` (packaging) may exist. The user often has `build/FretLogic.exe` open, so
  linking it can fail. A temporary build folder for a smoke test is fine, but delete it afterwards.
- GUI checks are `--smoke-*` options in `src/main.cpp` (listed in DEVELOPMENT.md). They send real mouse events and save screenshots. Add one for new interaction work.
- Python is not on PATH. Research scripts under `research/` use `uv`. Python is only for research, never in the app.

## Workflow
- `main` is always releasable. Work on a branch: one per Description.md round, bug fix or experiment. Merge into `main` when it builds and the tests pass.
- One Claude session per branch. For parallel sessions, use separate git worktrees.
- Commit only when the user asks. Never push or create GitHub releases without asking.
- Description.md holds the user's work rounds ("Runde N").
  - Each round's result goes in `ideas/rundeN-resultat.md`. The numbering is one ahead: Runde 12 → `runde13-resultat.md`.
  - Also add the user-visible changes under `## Unreleased` in CHANGELOG.md.
  - Update README, DEVELOPMENT (test table, smoke tests) and ARCHITECTURE where they are affected.
- Releases: semantic versioning (MAJOR.MINOR.PATCH).
  - The version is set only in `CMakeLists.txt`; the app, the zip and the installer read it from there.
  - `.\build.cmd release X.Y.Z` runs `tools/release.sh` on a clean `main`. It sets the version, dates the changelog, builds, tests and packages, then commits and tags `vX.Y.Z`.
  - A minor version is typically one round, a patch is bug fixes only.

## Rules that are easy to break
- **Recognition decisions:**
  - Thresholds are tuned only on `army_dreamers` and `loneliness`. The other benchmark songs are held out (`test_rubato` guards them).
  - Never report a song as an independent score if anything was tuned on it.
  - A new model or algorithm must be at least 5 F1 points better on held-out songs to become the default.
- **Theme colours** belong in the global stylesheet in `src/gui/theme.cpp`, never in a per-widget `setStyleSheet` with `colors()`.
- A `QSplitter` adopts every new child widget as a column. Put overlays on the window.
- Animations go through `src/gui/motion.h` and must respect *View › Animations*.
- Every project change goes through `Controller::edit` so it can be undone. Pure editing logic goes in `src/app/` with unit tests.
- **Licences:** non-commercial (CC BY-NC) models and data are fine. Ask before adding GPL code. Respect terms that need signed agreements.
- **Big files** (guitar model ONNX, SoundFont, benchmark media) are gitignored and fetched by `tools/fetch_*.sh`. Never commit them.
- The user's FL Studio habits matter in the piano roll: right-click deletes, Shift+right-click mutes, Ctrl+drag selects, and there are no context menus on notes.
