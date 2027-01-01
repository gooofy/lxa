---
name: lxa-workflow
description: Roadmap-driven development process, version management, and build system instructions.
---

# lxa Workflow Skill

This skill guides you through the project management, versioning, and build processes.

## 1. Roadmap Driven Development
**Source of Truth**: `roadmap.md`

### Workflow
1. **Start**: Consult `roadmap.md`. Identify the active phase under `## Next Phase` (or open a new one if the previous next-phase just landed).
2. **Develop**:
   - Write tests first (TDD).
   - Implement minimum code.
   - Ensure no warnings.
   - **Always** strive towards completing the phase you're working on. Create elaborate TODO lists to achieve that, do **not** stop early.
3. **Finish**:
   - Validate (Tests + Coverage). The full suite must be green — see "Done Definition" below.
   - **If you added tests to a sharded driver**: verify you updated the corresponding FILTER string in `tests/drivers/CMakeLists.txt`. Run `ctest --test-dir build -R shard_coverage_check`.
   - Update `roadmap.md` per the maintenance rules below.
   - If you intentionally defer unfinished work, put it either as a TODO bullet in an existing scheduled phase with the same root cause, or as a new numbered phase with objectives and a test gate. **Never** create pooling sections ("Deferred Test Failures", "Known Limitations", "Backlog", …) — see AGENTS.md §1.
   - Remove or rewrite roadmap items that would incorrectly re-implement third-party libraries; document that those libraries must be loaded from disk instead.
   - **RTG phases (M4, 240–243)**: `Picasso96API.library` and `cybergraphics.library` are disk libraries — never add P96/CGX ROM stubs. They are compiled via `add_disk_library()` in `sys/CMakeLists.txt`. New RTG bitmap code goes in `lxa_graphics.c` (the `BMF_RTG` chunky path); new P96 API code goes in `lxa_p96.c`.
   - **RDD**: expected values come from the reference machine (AGENTS.md §1a). If a phase introduces new behaviour that can be observed on AmigaOS 3.1, add a reference golden (scenario, probe output or `expected.ref.out`) rather than a hand-written expectation.
   - Update `README.md` where behaviour, options or limitations changed, and the version in its short "Current Status". What changed goes into `CHANGELOG.md` (newest first; collect it under "Unreleased" until the version number is raised), not into the README.
   - Update Version Number.

### Roadmap Maintenance Rules
The roadmap is **future-focused**. Every commit that completes or defers work must keep it that way:

1. **Completed phases** collapse to a single one-line row in the `## Completed Phases (Summary)` table — no verbose write-ups remain in the roadmap (they live in the git commit message instead).
2. **Promote the next phase**: whenever you finish a phase, identify the next phase from the planned-work sections and surface it in the `## Next Phase` heading at the top so the next agent sees it immediately.
3. **Deferred test failures**: any `DISABLED_` GTest must be the explicit objective of a scheduled, numbered phase (a TODO naming the test, its file and the root-cause hypothesis). There is no "Deferred Test Failures" section.
4. **Length budget**: keep `roadmap.md` under ~600 lines. If it grows past that, compact completed phases further or move detail to the relevant skill or `doc/`.
5. **No stale "next phase" pointers**: never leave the roadmap with an unclear "what comes next" — that is what triggered Phase 136-c's overhaul.

### "Done" Definition
1. Functionality works.
2. 100% Test Coverage.
3. No warnings.
4. **Full test suite is green**: `ctest --test-dir build -j16 --timeout 180` reports zero failures and zero timeouts. Inherited "pre-existing" failures must either be fixed or formally quarantined as `DISABLED_<TestName>` owned by a scheduled roadmap phase. Hand-waving "N pre-existing failures, unrelated to my phase" is forbidden.
5. Documentation updated.

## 2. Version Management
**File**: `src/include/lxa_version.h`

**Rules**:
- **MAJOR**: Breaking changes (Reset MINOR/PATCH).
- **MINOR**: New features (Reset PATCH).
- **PATCH**: Bug fixes, refactoring.
- **MUST** increment for every functional commit.
- `LXA_VERSION_STRING` is the only place; CMake, `lxa --version` and `tools/release.sh` read it. Releases: `doc/releasing.md`.

## 3. Build System
**Tool**: CMake

### Commands
- **Full Build**: `./build.sh`
- **Install**: `make -C build install`
- **Run Tests**: `ctest --test-dir build --output-on-failure --timeout 180 -j16`

### Artifacts
- Host: `build/host/bin/lxa`
- ROM: `build/target/rom/lxa.rom`
- Commands: `build/target/sys/C/`

### Toolchains
- Host: `gcc`
- Amiga: `m68k-amigaos-gcc` (libnix)
