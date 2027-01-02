# lxa Development Guide for Agents

This document is the entry point for AI agents working on the `lxa` codebase. Treat it as the short operational checklist, then load the relevant skills for the task at hand.

## 1. Core Mandates
- **Stability**: Zero tolerance for crashes.
- **Coverage (measurable since Phase 202)**: every public LVO of every system library has at least one test that executes it, and line coverage (ROM + host) **never decreases phase over phase**. Measure with `cmake -B build-cov -DLXA_COVERAGE=ON && make -C build-cov coverage`; it writes `build-cov/coverage/` (lcov tracefiles + `index.html`) and regenerates `doc/coverage/lvo-coverage.md`, which is checked in. Record the new numbers in the roadmap scoreboard when a phase closes. The ROM line figure covers the ROM only: a library that moves to `LIBS:` leaves it (Phase 281: asl, commodities, iffparse, locale; then diskfont) and is measured per LVO from then on, so compare figures over the same files. `lxa_intuition.c` is hardly in it either: objdump gives line numbers for 28 of its lines only.
- **Zero failing tests at phase completion**: The full test suite (`ctest --test-dir build -j16 --timeout 180`) must report **zero failures and zero timeouts** before any phase is declared done. Failures inherited from earlier phases are NOT acceptable as "pre-existing" — fix them, or formally quarantine them with a `DISABLED_` GTest prefix AND a roadmap entry justifying the deferral. Hand-waving "5 pre-existing failures, unrelated to my phase" is forbidden.
- **Reference**: ALWAYS consult RKRM and NDK.
- **System Libraries Must Be Fully Implemented**: AmigaOS system libraries (dos.library, exec.library, graphics.library, intuition.library, datatypes.library, etc.) must have complete, correct implementations — not stubs. Stub implementations of system libraries are never acceptable; they mask bugs and break app compatibility. If a system library function is missing or incomplete, implement it properly.
- **Every Remaining Gap Is Visible (Phase 203)**: until a function is complete, it must call `LXA_UNIMPLEMENTED(lib, fn, "stub: …" | "partial: …")` as its first statement (`src/rom/util.h`). Never add a silent stub or a "simplified" path without it. Regenerate `doc/stub-inventory.md` with `tools/stub_inventory.py` (ctest `stub_inventory_check` enforces it). Runs record every hit (`lxa_get_unimplemented_log()`, summary in `lxa.log`); `lxa --strict-unimplemented` / `lxa_config_t.strict_unimplemented` stops at the first stub (exit 125). An entry leaves the inventory only by implementing the function.
- **Third-Party Libraries: STOP and Notify the User**: Do NOT implement or stub third-party (non-Commodore-OS) libraries (e.g., req.library, reqtools.library, powerpacker.library, bgui.library, MUI, etc.). These must be supplied as real binaries on disk. If a required third-party library binary is missing, **STOP immediately and notify the user** — do not write a stub and do not proceed. The user must provide the real library binary.
- **Complete Phases if possible**: When working on a phase of the roadmap, plan ahead and make sure you create all the TODO items needed to **successfully complete** the phase. Do not stop early, but strive towards reaching the goal of finishing a phase.
- **Keep the roadmap.md file updated**: Whenever you complete, defer, or re-scope work, update `roadmap.md` so it stays clean, current, and future-focused. If you intentionally park unfinished work, document that decision explicitly instead of leaving ambiguous unchecked items behind.
- **Host-Side Test Drivers for UI Tests**: All interactive UI tests (gadget clicks, menu selection, keyboard input) MUST use the host-side driver infrastructure (`tests/drivers/` with liblxa) and Google Test. The legacy `test_inject.h` approach has been removed. All tests are integrated into the unified GTest suite.
- **Priority Order**: Schedule work strictly as **1) Quality → 2) Amiga compatibility → 3) Performance → 4) New features**. A lower-priority phase may not be promoted ahead of a higher-priority phase that is ready to start. RTG, MUI, ReAction, and external-process emulation are all "new features" and yield to any open quality or compatibility item.
- **No Pooling Sections in `roadmap.md`**: The roadmap must not contain catch-all lists like "Deferred Test Failures", "Known Limitations", "TODO", or "Backlog". Every issue is either a TODO bullet inside an existing scheduled phase (same root cause) **or** promoted into its own numbered phase with explicit objectives, sub-problems, TODO checkboxes, and a test gate. The only retrospective section permitted is the `## Completed Phases (Summary)` table.
- **Every `DISABLED_` GTest Must Be the Objective of a Scheduled Phase**: When you quarantine a test with the `DISABLED_` prefix, you must in the same commit create (or extend) a numbered phase whose explicit objective is to fix the root cause and re-enable the test. A `DISABLED_` test without an owning phase is forbidden.

## 1a. Reference-Driven Development (RDD)

Since v0.11 lxa is developed against a **real AmigaOS 3.1 reference machine** (FS-UAE, see `roadmap.md` "Canonical Reference Configuration" and the `rdd-reference` skill). These rules are mandatory:

1. **Real AmigaOS 3.1 is the oracle.** The RKRM and NDK explain *why*; the reference machine settles *what*. Expected values (goldens, `expected.ref.out`, probe outputs) come from the reference backend, never from lxa and never from a hand-written guess.
2. **Structure first, then pixels, then vision.** Compare Intuition trees, then pen-index pixels; use Claude vision only for triage and explanation. Every vision finding becomes a deterministic tree or pixel assertion before the phase closes (`rdd-review` skill).
3. **Breadth before depth.** Sweep many apps shallowly, cluster divergences by root cause, fix in order of frequency (`compat-sweep` skill).
4. **Goldens are never edited to match lxa.** A golden comes only from the reference backend. If you believe a golden is wrong, re-capture it on the reference.
   Goldens live in `tests/golden/<app>/<scenario>/` (`python3 -m rdd promote <scenario.yaml> --phase N` from `tools/`; CTest label `golden`, one test per golden). Each golden is a **ratchet**: the lxa divergence at promotion time (known tree diffs, colors of pens, pixel budget) is recorded with the phase that owns it; any new divergence fails, any improvement prints `tighten` — then re-promote. A golden may only be quarantined (`"disabled": {"phase": N}` in `golden.json`) by a phase whose objective is reaching equivalence; `golden_lint` enforces that every phase named exists.
   **What shows AmigaOS or is not freely licensed is kept outside of the repository**, in `../lxa-private-goldens/<app>/<scenario>/ref/` (beside the main checkout, also for worktrees; `LXA_PRIVATE_GOLDENS` overrides), a local git repository that is never published: the **pictures (`*.png`) of every golden**, because they show 3.1's fonts and gadgets, and the whole `ref/` of programs that are not free. The app's manifest decides (`corpus.is_free`: `public: true` or an open source license); a program without a manifest that is no sample of ours counts as not free, and so does every scenario with `wb31: true` (`ExchangeGate/exchange-gate` is the only one). `scenario.yaml`, `golden.json` and the rest of a free program's `ref/` stay here. `promote` writes to the right places and says when a commit is due there; `golden_lint` fails when a picture of 3.1 or such captures are in this repository, when some goldens lack theirs, when git does not track a capture (`git add -f`), or when an interrupted `promote` left a `.promote-*` directory (never delete that unseen). `ref_sha256` and `pictures_sha256` in `golden.json` tie the two together: other captures or pictures fail; without the `ref/` a golden is skipped (77). Look them up with `rdd.captures.ref_dir()` and `pictures_dir()` only.
   **Two groups of tests** (Phase 294). *Against 3.1's pictures, with the original look* (`look/original.look` there, `captures.original_look()`): the pictures of goldens, and the probes with `rdd: original look` in their source, whose output shows what glyphs and images look like. Their whole output on 3.1 is in the private captures (`probes/<dir>/<name>.ref.out`), the repository's `.ref.out` has stars there (`suite-ref --capture-ref` writes both). Without that look or the pictures, a golden's trees, texts, colors and files are compared all the same, and its line says that the pictures were not; of such a probe's output everything is compared but what its source names (`rdd: the look is in <regular expression>`, doc/rdd-snapshot.md). A look file that is there but that lxa cannot use, or that leaves something out, is no reason to skip: the run fails with lxa's reason (`LookError`), and so does `golden_lint`; a broken `LXA_TEST_LOOK` ends a test, too. *Everything else runs with lxa's own look* and must pass with any: test place, size, text and "is drawn", never what a glyph or an image looks like. The harness chooses the look (`own_look()` in `pylxa.py`, `lxa_test.h`); the user's `LXA_LOOK` and `config.ini` never count. `LXA_TEST_LOOK=tests/look/other.look ctest ...` puts another look in the place of lxa's own: run that when a test could depend on it. ctest `ref_outputs_other_look` does so with every probe that reads pixels and is not marked: one that fails there shows a glyph or an image in its output, which `own_look_check` cannot see when lxa's own glyph is the same (`EQUAL` in `artwork.py`). Draw text in such a probe with a font of its own (`gadtools/textclip`). (`tests/look/make_other.py` makes that file from `src/look/default.look`; run it when that changes.)
   **Pictures of lxa's own look** (`tests/pictures`, ctest `pictures_*`, `python3 -m rdd pictures [--update]`) show everybody what a change does to the screen. lxa made them, so they are no reference: when one differs, look at it, and update it only if the change was the purpose and is right by 3.1 (`tests/pictures/README.md`).
5. **Clean-room.** Observe AmigaOS only as a black box: run it, probe it, trace it. **Never consult leaked AmigaOS source or Kickstart disassembly** (what lies beside the reference's media, `LXA_REF_OS_DIR`, is off limits for implementation). Disassembling *applications* remains allowed (§6.20). **AROS** source may be read as a reference only: never copy or port AROS code into lxa (its APL license does not fit lxa's MIT license) - every implementation is lxa's own.

## 2. Standard Workflow
1. Read `roadmap.md` and identify the active phase or the follow-up you are explicitly parking.
2. Load the relevant skills before editing code or documentation.
3. For system libraries: implement fully per RKRM/NDK. For third-party libraries: STOP and notify the user to supply the real binary.
4. Add or update automated coverage for the changed behavior.
5. Run the appropriate build/tests, then update roadmap/docs/version together.

## 3. Interactive Integration Test Tools
The host-side integration stack has grown beyond simple click injection. Future agents should use these tools instead of ad-hoc sleeps or hard-coded assumptions:

- `lxa_wait_window_drawn()` / `LxaTest::WaitForWindowDrawn()` to wait for visible UI readiness
- `lxa_get_gadget_count()` / `lxa_get_gadget_info()` plus `LxaTest::GetGadgets()` for tracked Intuition gadget introspection
- `LxaTest::ClickGadget()` for center-of-gadget interaction using queried geometry
- `RunTestProgram()`, or `ExpectPassedAtExit()` after `lxa_load_program()`, for a program that checks itself: time limit, return code, no crash of any task, no `FAIL`/`ERROR`/`WARNING` in its output, and a text that is in its last line and nowhere before (a program that prints PASS after each step needs another one than "PASS"). Never a verdict of your own. Such a program counts its errors and returns 10; what it only prints is judged by nobody but the comparison with `expected.ref.out`
- `lxa_capture_window()` / `lxa_capture_screen()` for failure artifacts
- tracked rootless-window to emulated-window pointer linkage, so host-side tests can correlate visible windows with Intuition state

Prefer these helpers over brittle coordinate-only scripts whenever the test can identify a real window or gadget.

### Visual Investigation of Failure Artifacts

When a GTest driver captures a failure artifact via `lxa_capture_window()` or `lxa_capture_screen()` and the pixel-level assertion message alone does not explain the visual defect, open the captured PNG with the `Read` tool — Claude Code reads images natively, no external tool or API key is required. Describe layout, clipping, text rendering, or menu artifacts, then translate the findings into a deterministic tree/pixel/geometry assertion so the defect is caught automatically in future runs (RDD principle 2 below).

See the `graphics-testing` skill for the full capture-and-review workflow.

## 4. Available Skills
Load the specific skill relevant to your task:

- **`develop-amiga`**:
  - AmigaOS implementation rules.
  - Code style (ROM vs System vs Host).
  - Memory management & Stack safety.
  - Debugging tips.

- **`lxa-workflow`**:
  - Roadmap-driven development process.
  - Version management rules (MAJOR.MINOR.PATCH).
  - Build system (`cmake`, `build.sh`) instructions.

- **`lxa-testing`**:
  - General TDD workflow.
  - Integration and Unit testing strategies.
  - **Host-side driver infrastructure** for UI testing.
  - Test requirements checklist.

- **`graphics-testing`**:
  - Specific strategies for headless Graphics/Intuition testing.
  - **Host-side driver patterns** for interactive testing.
  - BitMap verification techniques.

- **`rdd-reference`** (`.claude/skills/rdd-reference`): operating the FS-UAE reference system (`tools/refsys/`), the `lxaprobe` guest agent, the twin runner (`tools/rdd/`) and golden promotion.

- **`rdd-review`** (`.claude/skills/rdd-review`): protocol for comparing lxa vs reference snapshot bundles (tree diff → pen-index diff → vision triage) and writing `findings.yaml`.

- **`compat-sweep`** (`.claude/skills/compat-sweep`): `python3 -m rdd loop`, parallel per-app triage (one subagent per app), clustering divergences into phases, maintaining `apps/compat.yaml`.

## 5. Build & Test Quick Reference

```bash
# Build (from project root):
./build.sh

# Run full test suite (ALWAYS use -j16 for parallel execution, always use timeout so we detect hanging tests;
# TMPDIR must be on a tmpfs, §6.6):
ctest --test-dir build --output-on-failure -j16 --timeout 180

# Run a specific test:
ctest --test-dir build --output-on-failure --timeout 180 -R shell_gtest

# Run specific test cases via GTest filter:
./build/tests/drivers/shell_gtest --gtest_filter="ShellTest.Variables"

# Reliability loop (for debugging intermittent failures):
for i in $(seq 1 50); do
    timeout 30 ./build/tests/drivers/shell_gtest \
        --gtest_filter="ShellTest.Variables" 2>&1 | tail -1
done
```

**Parallelism**: `-j16` is the project default. The suite's longest interactive
drivers are now sharded, which keeps full-suite wall time around the current
~145 second range on this machine class. Higher parallelism is safe, but usually
does not improve wall time meaningfully.

See `lxa-testing` skill for detailed test execution docs and
`doc/test-reliability-report.md` for parallelism benchmarks.

## 6. Lessons Learned (Accumulated Knowledge)

These are hard-won debugging insights from Phases 98–108 that future agents
**must** know. Each item cost hours of investigation; reading them costs seconds.

### 6.1 GCC m68k Cross-Compiler Bugs

**`move.w` register argument truncation**: When GCC cross-compiles ROM code for
m68k, it may emit `move.w` instead of `move.l` for d-register arguments if it
believes the value fits in 16 bits. This silently truncates 32-bit values passed
through inline `__asm` stubs.

- **Fix**: Cast semantically 16-bit arguments with `(LONG)(WORD)val` to force
  sign-extension before the inline asm boundary.
- **Do NOT apply** to genuinely 32-bit values (IFF chunk types, DoPkt action
  codes, math operands, tag IDs) — only to coordinates, sizes, pen numbers,
  and small counts.
- **Scope**: 92+ functions across 13 ROM files were affected. Any new ROM
  function taking coordinate/size parameters must be audited for this.

**A data pointer in the stack pointer**: short of address registers GCC emits
`exg d2,sp; movea.l 14(sp),a1; exg d2,sp`. A task switch in between saves the
registers through that pointer. `-ffixed-a4` (`KEEPS_A4` in `add_disk_library()`)
makes it likely; the compiler may print an `(insn ...)` dump then.

- **Fix**: split the function so that it needs fewer pointers at once.
- **Detection**: ctest `sp_check` (`tools/sp_check.py`) looks at every disk
  library and the ROM.

**An address register that is never loaded**: in `rtgl_render_rp()` (`lxa_rtglib.c`)
GCC used `a1` for the friend bitmap without loading it, after a field was added to
the copied structure. Probes `rtg/p96screen` and `rtg/rtglayers` failed.

- **Fix**: move the copy into a `noinline` function (`copy_friend()`).

**`a2` register clobber in complex functions**: GCC's m68k register allocator
sometimes clobbers `a2` across function calls in layer-creation code. The
symptom is a corrupted pointer after a `JSR` to another ROM function.

- **Fix**: Apply `__attribute__((optimize("O0")))` to the affected function.
- **Detection**: If a pointer argument suddenly points to garbage after a nested
  ROM call, suspect register clobber before suspecting memory corruption.

### 6.2 Musashi CPU Emulator Quirks

**Edge-triggered IRQ semantics**: Musashi will not re-trigger an interrupt at
the same level unless the line is lowered first. If you call `m68k_set_irq(3)`
twice without an intervening `m68k_set_irq(0)`, the second call is silently
ignored. This caused RMB menu drag events to stop processing after the first
VBlank.

- **Fix**: Always pulse: `m68k_set_irq(0); m68k_set_irq(3);`
- **Symptom**: Input events (especially multi-step drags) stop being processed
  partway through, even though VBlank appears to fire.

### 6.3 Debugging with DPRINTF/LPRINTF

The ROM has two logging macros:
- `DPRINTF(level, ...)` — compile-time gated by `ENABLE_DEBUG` in `src/rom/util.h`
- `LPRINTF(level, ...)` — always compiled in, runtime-gated by level

**Rules for diagnostic logging during debugging**:
1. It is fine to temporarily change `DPRINTF` calls to `LPRINTF(LOG_INFO, ...)`
   to get visibility without recompiling with `ENABLE_DEBUG`.
2. **Before committing**, revert ALL diagnostic `LPRINTF(LOG_INFO, ...)` back
   to `DPRINTF(LOG_DEBUG, ...)`. Leaving them in floods the log at runtime and
   makes future debugging harder.
3. ROM `LOG_LEVEL` in `src/rom/util.h` should normally be `LOG_INFO` (not
   `LOG_DEBUG`). Host `LOG_LEVEL` in `src/lxa/util.h` should be `LOG_DEBUG`.
4. If you find 15+ LPRINTF calls scattered in a function, that's a sign a
   previous debug session wasn't cleaned up — revert them.

### 6.4 ASM-One and Apps Without COMMSEQ

Some Amiga applications display keyboard shortcuts in their menus but do NOT
set the Intuition `COMMSEQ` flag on menu items. Instead, they handle shortcuts
internally via raw IDCMP keyboard events. ASM-One V1.48 is one such app.

- **Implication**: `CommKey` delivery (Amiga+key → menu item selection) will not
  work for these apps. Trigger their menu items by RMB drag with
  `lxa_select_menu_path()` (§6.5).
- **Detection**: Check whether the menu item's `Flags` field has `COMMSEQ` set.
  If not, do not attempt CommKey-based activation.

### 6.5 Menu Interaction (Phase 204 API)

Never hard-code menu coordinates. Use the live MenuStrip:

- `lxa_select_menu_path(win, "Project/Save As...")` (or `lxa_select_menu(win, m, i, sub)`)
  selects an entry by RMB drag: press on the title, move to the item (and
  sub-item), release. Matching is case-insensitive; a trailing `...` is optional.
- `lxa_find_menu_path()` resolves a path to indices; `lxa_get_menu_rect()`
  returns the screen rectangle of a title/item/sub-item, computed exactly as
  Intuition lays out the drop-down.
- `lxa_inject_drag_begin()` / `_step()` / `_end()` split a drag so tests can
  inspect state mid-drag (see `MenuPixelStateDuringDrag`). Release on the menu
  bar to cancel without selecting.
- `lxa_get_qualifier_state()` returns the qualifier of the last delivered
  event (e.g. `IEQUALIFIER_RBUTTON` while the menu button is held).

Each drag phase waits until rendering has finished (no task ready, no
interrupt in progress). Opening a large drop-down currently costs several
frames of emulated time (pixel-based ROM rendering, Phase 274).

### 6.6 Test Timing: the Deterministic Virtual Clock (Phase 201)

liblxa (all GTest drivers) runs on a **deterministic virtual clock** by default
(`src/lxa/lxa_vclock.c`). Interactive `lxa` keeps the wall clock unless started
with `--deterministic`.

- **Time = emulated cycles.** The virtual CPU runs at 25 MHz (A4000-class
  reference machine); one 50 Hz PAL frame is 500 000 cycles. VBlank,
  timer.device, `DateStamp()`, `GetSysTime()` and `ReadEClock()` all derive from
  the cycle counter; the boot date is 2024-01-01 (`epoch_secs` overrides).
- **Idle time is skipped**, not slept: when no task is ready the clock jumps to
  the end of the current slice. Waiting for a 5 s `Delay()` costs ~nothing.
- **Same scenario, same bytes.** Two runs produce identical captures, output,
  cycle and frame counts (`determinism_gtest`). If a test is flaky, it is a bug
  in lxa or in the test, never "timing noise".
- **Timeouts are emulated time.** `lxa_wait_*()`, `lxa_run_until_exit()` and the
  `EmuDeadline` fixture helper measure their timeout in emulated ms; a
  wall-clock guard (10x, ≥60 s) only catches real hangs. Never add
  `steady_clock`/`gettimeofday` waits to tests.
- **Typing**: the scenario step `type` and `lxa_type_string()` type a key every
  5 frames, held for 2, exactly like the reference's `TYPE`. `lxa_inject_string()`
  and the step's option `burst` send keys as fast as the program takes them (4 to
  20 ms), to test that none is lost; nobody types like that.
- **Wait in frames, wait for state.** Prefer `RunFrames(n)`,
  `WaitForStableContent()`, `WaitForWindows()` and text-hook/output conditions
  over fixed `RunCyclesWithVBlank()` loops. A program doing `Delay(50)` needs
  50 frames, whatever the cycle budget.
- **Emulated time exposes ROM cost.** Every ROM cycle is now visible time; a
  slow ROM routine (e.g. per-pixel `Text()`/`RectFill()`) makes apps slow in
  emulated seconds. `lxa_get_idle_cycles()`, `lxa_get_pc()` and
  `tools/rom_symbolize.py` find the hot spot. `ConsoleTest.TextSpeed` has limits
  for `Text()` and console output. A faster ROM turns goldens, too: that was a
  race of the scenario each time (Task S24), so find what it waits for.
- **A scenario's `click`, `press` and `type` are events for input.device**, as on
  the reference; only a `click` with `hold` is in $BFE001 and $DFF016. GTest
  drivers have both (`lxa_set_mouse_in_hardware()`).
- **A/B debugging**: `LXA_REALTIME_CLOCK=1` forces the old wall-clock mode for
  one run, and `wall_clock: "why"` in a scenario does for a picture of the app gallery (only there,
  and without steps that add vertical blanks: `wait_idle`, `menu`, `type` with `burst`). Phase 201 found several tests that only passed because a slow
  wall-clock paint was still in progress — check such "passes" with captures.
- **Tests of the real lxa on a private display run on wall time** (`tests/cli/`): never type before the window
  has the keyboard (on niri: `focused-window`), and do not add up times. Load only makes things slower, so prove
  "does not wait" with a few quick answers in a row, however long that takes, not with a limit for their sum.
- **Host programs in tests get their environment from `tests/cli/hostenv.py`**, never `os.environ` with another
  HOME: a GTK program on the user's session bus makes the user's gvfsd-metadata open files in every test home, until
  it hangs and the file managers with it (test `cli_hostenv`). The same holds for scripts of your own.
  ctest runs the tests that start lxa or host programs through `tests/cli/session.py`, a stand-in for the user's bus,
  X server, compositor and sound server: a test fails when anybody connects to it. Give new ones `${session}`, too.
- **A headless liblxa never calls `SDL_Init()`**, which connects to the display and the session bus. Code that needs
  SDL checks `g_sdl_available`.
- **Whose turn it is** (probes `exec/turns`, `dos/newprocpri`): a turn is 4 frames from each dispatch, counted by
  exec's vertical blank server (`exec_quantum_tick()`); a task that is interrupted by a higher priority goes to the
  end of its queue. An exception (`SetExcept()`, `Signal()` to oneself) is such a switch (`exec/setexcept`). A new
  process has its creator's priority, also with Run and NewShell; the harness starts programs at 5, as the reference does.
  A golden that turns with a change that has nothing to do with it hangs on a race: put busy loops of different
  lengths into a ROM function, run the scenario on the reference several times, and find what differs before you
  touch the scenario. A probe line that depends on no interrupt coming in between is measured again when one came
  (`once_more()` in `exec/turns`): one may come at any time, on lxa `lxa_wait_program_exit()` makes one every 2 ms.
  The ROM is the same bytes wherever it is built (`build_path_check`), so a timing that fails, fails for everybody.
  Often it is no race but a NULL pointer: addresses 0 to 7 and 12 to 15 read as on 3.1 (`exec/vectors`,
  `src/rom/vec03.s`).
- **TMPDIR on tmpfs**: probes `dos/dirsize`, `dos/exall` and golden `PageStreamDemo2.22/workflow-pagestreamdemo-page` depend on a file system's order of files and fail on btrfs.
- **A probe that "hangs" the reference** may only be slow: the guest's program ends after 40 s, and `ReadPixel()` is slow there. Try `ReadPixelLine8()` before you write that 3.1 hangs.
- **Stress gate**: `tools/stress_suite.sh -n 20 -l 16` runs the suite 20x under
  load and backtraces any driver alive >60 s.

### 6.7 Test Sharding

When a test driver has many test cases and takes >60 seconds, split it into
shards using Google Test's `--gtest_filter` in `CMakeLists.txt`. This allows
CTest to schedule shards in parallel across cores.

Current sharded drivers: `simplegad` (behavior/pixels), `simplemenu`
(behavior/pixels), `devpac` (startup/visual/input), `maxonbasic`
(startup/input), `cluster2` (startup/input/navigation), `sigma`
(startup/interaction), `blitzbasic2` (startup/interaction), `vim`
(startup/editing), `intuition` (behavior/menus/screens/drag).

The Python tests of `tests/cli` and `tests/rdd` run through `tests/pyshard.py`:
`add_python_test()` names modules or classes, leaves some out (`--but`) or takes
every n-th test (`--shard k/n`, `cli_python_1` to `_5`). A new `test_*.py` in
`tests/rdd` is in `rdd_python` at once; one in `tests/cli` needs its own line.

### 6.8 SMART_REFRESH Default Behavior

`WFLG_SMART_REFRESH` has value **0**. This means every window that does not
explicitly set `WFLG_SIMPLE_REFRESH` or `WFLG_SUPER_BITMAP` is SMART_REFRESH
by default. This is architecturally significant: the vast majority of Amiga
windows expect backing-store behavior.

- **Current state (Phase 132, v0.9.6)**: Backing store is fully functional.
  Phase 111 implemented the layer-level save/restore (`SaveToBackingStore`,
  `RestoreBackingStore`, `CreateObscuredClipRect`, `RebuildClipRects` with
  restore→free→recompute→save flow in `lxa_layers.c`, plus CR-aware
  rendering primitives in `lxa_graphics.c`). Phase 132 added the
  `BackingStoreTest` sample + `backingstore_gtest.cpp` driver (4 tests)
  that prove the dialog-over-window obscure/uncover cycle restores pixels
  correctly. The defensive `IS_SMARTREFRESH` skip that Phase 111 added to
  `DamageExposedAreas()` was removed in Phase 132; the full suite passes
  67/67 with apps receiving the correct IDCMP_REFRESHWINDOW messages on
  uncover (matching real Amiga behaviour) while backing store keeps the
  visible content intact.
- **Detection macro**: `IS_SMARTREFRESH(layer)` in `lxa_layers.c` line ~53.
- **If you suspect a regression**: run `./build/tests/drivers/backingstore_gtest`
  in isolation. All four tests must pass. If any fails, do NOT re-add the
  `IS_SMARTREFRESH` skip in `DamageExposedAreas()` as a workaround — fix
  the actual save/restore path instead.

### 6.9 Library Classification: System vs Third-Party

**System libraries** (shipped with Commodore/AmigaOS): dos.library, exec.library, graphics.library, intuition.library, layers.library, utility.library, diskfont.library, datatypes.library, asl.library, gadtools.library, icon.library, workbench.library, commodities.library, iffparse.library, locale.library, keymap.library, mathffp.library, mathieeedoubbas.library, mathieeedoubtrans.library, mathieeesingbas.library, mathieeesingtrans.library, rexxsyslib.library, expansion.library, etc.
- These **must be fully implemented** in lxa. Stubs are never acceptable.
- Source lives in `src/rom/lxa_<name>.c`.
- If a function is missing or incomplete, implement it correctly per RKRM/NDK.

**Third-party libraries** (not shipped with AmigaOS): req.library, reqtools.library, powerpacker.library, bgui.library, MUI, ReAction, magic user interface, etc.
- These must **never** be implemented or stubbed in lxa.
- If an app requires one and the binary is not in the app's own `Libs/`, **STOP immediately and notify the user**.
- lxa ships none of them (Task S27; test `test_third_party.py`). A program brings its library along in a drawer `libs` beside it, or the user puts it into `~/.lxa/System/Libs`; lxa names those that a program asks for in vain, with these places: five well-known ones after a second, others when it returns 10 or more, never at the failure itself, because many programs find the library elsewhere or do without (comment at `struct missing` in `lxa_cli.c`, test `cli/test_cli.py`). Never add one, neither as a file nor built from source. `share/lxa/THIRD-PARTY.md` lists what is not lxa's own: what is built in or linked (also data read off 3.1, of which only `GfxBase->copinit` is left) belongs in that list, too; it quotes terms and names open points, and an installation has every licence text it needs.
- Functions of amiga.lib (`NewList()`, `CreatePort()`, `DoMethod()`, ...) come from `src/alib`, lxa's own; never link `-lamiga`, which the compiler adds unless it is told not to. Every rule that links an Amiga program uses `link_amiga()` (`src/alib/CMakeLists.txt`); ctest `alib_check` fails otherwise.
- A test takes one only from an installed app, and is skipped without it: a probe names it with `rdd: app library <dir>/<path>` in its source (`tests/probes/thirdparty/`). The reference gets it in `LIBS:`, in a run of its own.
- The user must supply the real binary. Do not proceed without it.

**Which system libraries are on disk** (as on 3.1, `LIBS:`): asl, commodities, iffparse, locale (Phase 281), diskfont, amigaguide, datatypes, mathieeesingtrans, rexxsyslib, version, 68040, Picasso96API, cybergraphics; and in `DEVS:` clipboard, parallel, printer and serial.device, and narrator.device, which was there until 2.0 (Task S19). Everything else is in the ROM. The 512 KB ROM has about 18,600 bytes free: every build prints the free bytes (`tools/rom_room.py`) and ctest `rom_room_check` fails below 16 KB. Then move something 3.1 loads from disk rather than change compiler flags. Of what 3.1 has on disk only mathtrans, mathieeedoubbas and mathieeedoubtrans are left, 2 KB together; icon, workbench, gadtools and the other devices are in 3.1's ROM, too. The next room has to come from what is large: the tables of images (`lxa_images.o`, 26 KB), console.device (24 KB), or parts of intuition and graphics. `CPU020` in `add_disk_library()` compiles a library that calculates much for the 68020, as the ROM is.

**Disk library build pattern** (for system libraries that are not part of ROM):
Some system libraries are disk-loaded rather than ROM-resident. Use `add_disk_library()` in `sys/CMakeLists.txt`:
1. Create source in `src/rom/lxa_<name>.c`.
2. Implement all public API vectors correctly per RKRM/NDK — no stub returns.
3. Add `add_disk_library(<target> <name>.library …)` to `sys/CMakeLists.txt`.
4. Add tests that verify correct behaviour, not just "opens without crashing".
5. It shares nothing with the ROM: its own `SysBase`, `DOSBase`, ... (`= NULL`, §6.19), filled by Init, which opens what it needs, and on failure calls `disklib_free_base()` and returns NULL. No ROM helper functions; use public APIs.
6. Expunge: `disklib_begin_expunge()` (sets `LIBF_DELEXP` while open), release every resource, `disklib_free_base()`, return the seglist; the last Close with `LIBF_DELEXP` set does the same. Expunge must not Wait(). A failing allocation calls the Expunge vector of **every** closed library, ROM ones too: a ROM library's does nothing. exec unloads the returned seglist, and expunges closed libraries when an allocation fails (probe `exec/disklibs`). locale.library is never expunged and is in memory after boot (probe `exec/bootlibs`). diskfont.library keeps an open count of its own, so its Expunge is called while it is open, too: that frees every font it loaded that nobody has open, and it stays until all its fonts are closed (probes `diskfont/expunge`, `flushtasks`). So whoever keeps a `struct TextFont *` over anything that may allocate has it open, in ROM code, too.
7. `OpenLibrary()` compares the RomTag's name (exact spelling, file part) and version before it calls Init. The process `ramlib` (priority 0, `exec_ramlib()` in `exec.c`) reads the file and runs Init with multitasking on, one library at a time, with the opener's current and home directory and `pr_WindowPtr`; the opener waits and runs Open itself, Open/Close/Expunge under Forbid() (probes `exec/liblife`, `libtask`, `libwait`, `libprio`, `libremove`, `libvolreq`). So Init must not use the opener's task, and an Init that waits for a process that opens a disk library hangs, as on 3.1. Between Init and Open lxa does not expunge the library; 3.1 does, and the opener gets NULL (test `exec/libload`). What input.device's task may still use must not be freed: its `tc_UserData` is not NULL while it works, and on other systems commodities looks at what it waits for (`cx_input_works()`, probe `commodities/flushevents`).
8. A device is the same with `add_disk_library(<target> <name>.device … DEVICE)` and `DEVS:`: `OpenDevice()` loads it through the same `ramlib` code, without a version check (probes `exec/devlife`, `libtask`, `libvolreq`). Its Open counts the opener first (`lib_OpenCnt++`) and takes it back when it fails, because an allocation in Open that fails expunges every closed device, this one too (test `exec/libload`, `open_without_memory()`). Its Close sets `io_Device` and `io_Unit` (`exec/closedev`). What `RemDevice()` does to an open one differs per device (`exec/diskdevs`). A device in the ROM never goes (`exec/romdevs`). `OpenDevice()` is a wait now: hold nothing that input.device's task needs (§6.33), and never call it from that task. clipboard.device keeps clips in memory, so it stays while there is one (`clipboard/expunge`). A program's own `devs` drawer comes behind `DEVS:` (its `c`, `s` and `l` come first, and its `libs`, but for the libraries that lxa has made: `is_own_library()` in `vfs.c`): Commodore's devices on old disks drive hardware. The user's `DEVS:` may have them; lxa says so once, and knows its own by the copyright line in `_g_*_Copyright`: keep that in every device and library.
9. They run outside of lxa, too (an Amiga, OpenKick): nothing of lxa's ROM but public functions, and a host call only through `emucall0()` to `emucall5()` (`disklib_support.c`), which do nothing and return 0 when `disklib_in_lxa()` says no, as `LXA_UNIMPLEMENTED()` does then. What is nothing without lxa (the graphics board, devices that drive no hardware, mathieeesingtrans) refuses in Init. ctest `rdd_disklibs_*` looks for unguarded host calls and runs the libraries on 3.1: a fault that lxa's ROM forgives shows there.

### 6.10 Event Queue Sizing and Coalescing

SDL mouse motion events can flood the input event queue. At 60 FPS with
continuous mouse movement, SDL generates hundreds of MOUSEMOVE events per
second, which overwhelmed the original 32-slot queue.

- **Fix applied**: Queue enlarged to 256 slots (`EVENT_QUEUE_SIZE` in
  `display.c`). Added coalescing: consecutive MOUSEMOVE events are merged
  when no mouse buttons are held.
- **Design rule**: When adding new event types or input sources, consider
  whether they can generate bursts. If so, add coalescing logic.
- **Coalescing exception**: Do NOT coalesce mouse moves when buttons are held,
  because that would break drag operations (menu drag, gadget drag, etc.).

**Never wait for the host** (`lxa_hostpace.c`): no Amiga program runs while a
call into SDL waits for the compositor or the X server. `SDL_RenderPresent()`
does so without vsync, too. Ask `hostpace_ready()` before the first drawing call
of a picture, call `hostpace_shown()` after `SDL_RenderPresent()`, and keep what
is needed to show a left-out picture later. `display_refresh_all()`
ends each frame with `hostpace_frame()`; on X11 the time that pictures take is
measured there and shared by `picture_budget.c`, which changes its mind only for
a reason that lasts, and never just to try (`unit_picture_budget`). Test a new
rule there with needs just below the edge, after several overloads, and with
work of lxa's own in the gap between two frames' pictures. Measure
changes with several windows and a delayed server (`Detour`), not only a stopped
one, over a minute (a control loop may swing), and with a program that never
waits: lxa cannot tell one that polls for the next frame from one that computes.
Reproduce such waits by stopping a private compositor (SIGSTOP), not by load
(`tests/cli/test_present.py`).
Tests in `tests/cli` register what they start with `Base.ends()` (`guard.py`):
nothing outlives the test's Python, and no cleanup waits without a limit.

### 6.11 GfxBase Initialization Requirements

Many Amiga apps check `GfxBase` fields at startup and fail silently (immediate
exit, rv=26, or missing functionality) when they find zeros.

**Fields that must be initialized** (in `exec.c` coldstart):
- `DisplayFlags = PAL | REALLY_PAL` — apps use this to detect PAL vs NTSC
- `VBlank = 0` as on the A4000 reference; the frame rate apps read is `ExecBase->VBlankFrequency = 50`
- `ChipRevBits0` = HR_AGNUS|HR_DENISE|AA_ALICE|AA_LISA|AA_MLISA (AGA, Phase 240) — chipset revision detection
- `NormalDisplayRows/Columns`, `MaxDisplayRow/Column` — screen dimensions

**Symptom of missing initialization**: App opens and immediately closes, or
opens but shows no UI content. PPaint had rv=26 until DisplayFlags was set.

### 6.12 Custom UI Apps (No Intuition Gadgets)

Some apps use zero Intuition gadgets and render their entire UI with direct
graphics calls. Cluster2 is the prime example: gadget count is 0, MenuStrip
is NULL, `WFLG_RMBTRAP` is set. The entire toolbar, file list, and button
bar are custom-rendered.

- **Implication for testing**: `GetGadgetCount()`, `GetGadgetInfo()`, and
  `ClickGadget()` are useless for these apps. Tests must use raw coordinate
  clicks and pixel-change verification.
- **Detection**: If `GetGadgetCount()` returns 0 on a window that visually has
  buttons, the app is custom-rendering.
- **IDCMP pattern**: These apps typically request `IDCMP_MOUSEBUTTONS |
  IDCMP_RAWKEY` (and sometimes `IDCMP_INTUITICKS`) and do their own hit
  testing internally.

### 6.13 Deallocate Overlap Protection

Production Amiga apps sometimes perform double-frees or free with wrong sizes,
causing the memory free list to become corrupt. This manifests as an assertion
failure on `p1 != p1->mc_Next` (circular free list) or mysterious crashes later.

- **Fix applied**: `_exec_Deallocate()` now detects overlapping frees and
  silently skips them instead of corrupting the free list.
- **Design principle**: The emulator should be more tolerant than real hardware
  for memory management errors, because debugging these in emulation is
  extremely difficult and many commercial apps have these bugs.
- **DPaint V** was the app that triggered this — it crashed with a free-list
  corruption assertion.

### 6.14 GadTools Layout and Double-Baseline Bug

When GadTools creates labels for gadgets, it calculates the Y position of the
text. The bug was that `gt_create_label()` added `GT_FONT_BASELINE` (6) into
`IntuiText.TopEdge`, and then `_render_gadget()` in `lxa_intuition.c` added
`tf_Baseline` (also 6) again when rendering. This caused all GadTools labels
to be offset 6 pixels too low.

- **Fix**: Removed `GT_FONT_BASELINE` from all TopEdge calculations in
  `gt_create_label()` (5 sites), `gt_position_slider_level_text()` (4 sites),
  and the CYCLE_KIND inline label path.
- **Lesson**: When both GadTools and Intuition touch the same rendering
  pipeline, baseline/offset calculations must be audited end-to-end. A value
  that looks correct in isolation may be applied twice.

### 6.15 IDCMP_INTUITICKS and Qualifier Propagation

input.device sends an IECLASS_TIMER event through its handlers every 6 frames
(120 ms), counted from the end of the handlers' work on the one before
(`input_timer_event()`); from each one that reaches Intuition the active window
gets an IDCMP_INTUITICKS message, unless its last one is unanswered
(`_timer_input()`), and an active custom gadget a GM_HANDLEINPUT. Keys, held
buttons, open menus and requesters change nothing about it; a handler that takes
the event takes the tick (AmigaOS 3.1, probes `intuition/tickrate`, `tickheld`,
`ticks`). Some apps (Cluster2) toggle the flag dynamically via `ModifyIDCMP()`.

- **The timer event waits for calls that change windows**, and for `LockIBase()`: the 6 frames
  count from their end, so no tick comes until 0.1 s after a `CloseWindow()` (`_call_begin()`,
  `_timer_input()`, probe `intuition/ticklock`). A new call of that kind counts itself, too, once
  it waits for the user no more. Whatever ends with a timer event must be in `_calls_under_way()`,
  and after 31 intervals the event comes anyway. Programs whose tasks share memory without a lock depend on it.
- **Never count VBlank interrupts for time**: the `lxa_wait_*()` functions and
  `lxa_run_until_idle()` trigger more than one a frame. Nor compare
  times of day: they jump with summer time. `EMU_CALL_TIMER_FRAMES` counts frames.
- **Qualifier propagation**: INTUITICKS messages carry the timer event's
  qualifier, which is input.device's state (shift/ctrl/alt, mouse buttons).
- **Without qualifiers**: Apps that check qualifier state in INTUITICKS handlers
  (e.g., for auto-repeat while a button is held) will malfunction.

### 6.16 Screen-Mode Emulation Architecture

Many apps probe available display modes at startup using `GetDisplayInfoData()`, `BestModeIDA()`, and `NextDisplayInfo()`. As of Phase 129 (v0.9.3), lxa's ECS mode database covers 36 entries (DEFAULT/NTSC/PAL × 12 ECS modes) with realistic raster ranges and virtualisation of unknown IDs. The ECS emulation is considered complete. Since Phase 240 the machine is the A4000/040 with AGA as on the reference: every mode reports a 24-bit palette (PaletteRange 65535, 8 bits per gun) and 8 sprites, and nothing is DI_AVAIL_NOCHIPS.

**RTG supersedes ECS for modern apps**: PPaint, FinalWriter, and other productivity apps probe for P96 display IDs, not ECS modes. Their ECS-path failures are not investigated further. Phases 241–242 delivered RTG (§6.19); these apps are the validation targets of Phase 243.

**ECS key constraints** (still relevant for legacy apps):
- `g_known_display_ids[]` in `lxa_graphics.c`: the authoritative list. Adding an ID requires `GetDisplayInfoData(DTAG_DIMS)` to also return plausible `MinRaster`/`MaxRaster` ranges.
- `graphics_virtualize_display_id()` maps unknown-but-plausible IDs to the closest physical mode (Wine strategy).
- `BestModeIDA()` honours `BIDTAG_DIPFMustHave`/`MustNotHave` flags (landed Phase 129).

**Symptom pattern**: App exits immediately (rv ≥ 26) with a flood of `FindDisplayInfo()`/`GetDisplayInfoData()` log entries — suspect RTG probe if the app is a modern productivity tool, ECS virtualisation gap if the app is an older ECS-era tool.

### 6.17 CMake Shard Coverage — Safety Rule

**Hardcoded `--gtest_filter` strings in `CMakeLists.txt` silently orphan newly added tests.** When a new `TEST_F` is added to a sharded driver's `.cpp` file but the FILTER string in `CMakeLists.txt` is not updated, `ctest` will run the shard binary but skip the new test entirely — no error, no warning.

This has already caused orphaned tests in PPaint (Phase 121) and FinalWriter (Phase 124).

**Rule**: After adding any `TEST_F` to a sharded driver, immediately update the corresponding `add_gtest_driver_shard` FILTER string in `tests/drivers/CMakeLists.txt`. ctest `shard_coverage_check` (`tools/check_shard_coverage.py`, on a built and configured tree) asks each of ctest's commands for the tests it runs, drivers and Python tests, and fails when a test is in none of them or in two. Instances of a `TEST_P` are tests like all others.

**Sharded drivers** (as of Phase 124): `simplegad`, `simplemenu`, `menulayout`, `fontreq`, `simplegtgadget`, `talk2boopsi`, `gadtoolsgadgets`, `vim`, `sigma`, `blitzbasic2`, `finalwriter`, `intuition`. Any new driver taking >60 seconds should be sharded from the start — see §6.7.

### 6.18 Text Hook Architecture (Phase 130)

`_graphics_Text()` in `lxa_graphics.c` is the single choke point for all ROM text rendering. Once Phase 130 adds `lxa_set_text_hook()`, tests can assert text content semantically instead of pixel-counting.

**Pattern for new drivers** (after Phase 130 lands):
```cpp
// In SetUp():
lxa_set_text_hook([](const char *s, int n, int /*x*/, int /*y*/, void *ud) {
    ((std::vector<std::string>*)ud)->push_back(std::string(s, n));
}, &text_log_);

// In TearDown():
lxa_clear_text_hook();

// In tests:
EXPECT_TRUE(std::any_of(text_log_.begin(), text_log_.end(),
    [](const auto &s){ return s.find("EDITOR") != std::string::npos; }));
```

Until Phase 130 lands, use pixel-region counting (the existing approach) or DPRINTF log scanning as a proxy. Do not attempt to implement text extraction via ad-hoc DPRINTF log parsing — wait for the hook.

### 6.19 RTG / Picasso96 Architecture (Phases 241–243, 246)

RTG models the `rtg` reference profile (Picasso96 2.0, one uaegfx board) and is enabled per run: `lxa --rtg`, `LXA_RTG=1`, `lxa_config_t.rtg`. Without it the display database has no RTG modes and both RTG libraries refuse to open.

- **RTG bitmaps** (`src/include/lxa_rtg.h`): a `struct BitMap` whose `pad` is `0xf8c0 | RGBFTYPE` and whose `Planes[0]` is the chunky pixel memory, as on Picasso96; lxa's descriptor (`struct LxaRtgExt`: format, bpp, ColorMap, lock count, ...) sits directly in front of the pixels. Test with `lxa_rtg_is(bm)` (define `LXA_RTG_M68K` before including the header in ROM code). Any code that walks `bm->Planes[]` must check it first. `AllocBitMap()` with an RTG friend returns one in the friend's format: pass the screen bitmap as friend for every off-screen copy of screen pixels (backing store, menu save area, scroll temp).
- **The host renders**: graphics/layers primitives and the P96/CGX libraries send `RTG_OP_RENDER` requests (`RTG_R_*`) through `EMU_CALL_GFX_RTG` to `src/lxa/lxa_rtg.c`, which also owns the uaegfx mode table, BestModeID and pen→colour conversion. `display_update_rtg()` (`display.c`) shows RTG screens.
- **Disk libraries**: `Picasso96API.library` (`src/rom/lxa_p96.c`) and `cybergraphics.library` (`src/rom/lxa_cgx.c`) share `src/rom/lxa_rtglib.c` and the screen mode requester `src/rom/lxa_rtgreq.c` (a GadTools window laid out like Picasso96's: goldens `RtgReq/gallery-rtg-*req`) and are built with `add_disk_library()`. Never add P96/CGX code to the ROM.
- **Probes**: a probe containing `rdd: profile rtg` (`tests/probes/rtg/`) runs on the `rtg` reference profile. Picasso96 hangs on an unbalanced `p96LockBitMap()` and on `p96ReadPixelArray()` into the bitmap's own format: keep probes balanced. RGB reads of CLUT bitmaps return undefined memory on 3.1 (the exception vectors): keep them out of probes.
- **Disk-library globals must be initialised** (`struct Library *P96Base = NULL;`), also in probes: an uninitialised (common) symbol lets libnix's auto-open definition win.
- **Inline asm that hands the host a pointer to a stack block needs a `"memory"` clobber.** `emucall5` in `lxa_rtglib.c` lacked it and GCC dropped the stores that filled the render argument block, so every P96/CGX pixel call saw garbage.
- **GCC -O2 epilogue miscompile (bebbo m68k-amigaos-gcc)**: in `_cgx_WritePixelArray` a `return (ULONG)w*h;` after a call with stack arguments popped the saved registers before `lea (n,sp),sp`, corrupting the caller's d5/a2 (the probe looped forever). Computing the result into a local before the call avoided it. Suspect this when a caller's registers change across a library call that has stack-argument helpers; check the generated assembly (`-S`) for a `(sp)+` pop between `jsr` and the stack adjustment.
- **The `rtg` Workbench (Phase 243)**: the RTG Workbench comes from screenmode prefs (`ENV:Sys/screenmode.prefs`, mode `0x50041000`, 800x600x8: pylxa `screenmode_prefs()`, `FinalWriterRtgTest`). Programs size and centre windows from that Workbench's DisplayClip (`VTAG_VIEWPORTEXTRA_GET`; Final Writer's swshell.library does), from GfxBase `MaxDisplayRow`, and from `SA_LikeWorkbench`. Each of these values must follow the prefs mode, not the PAL default (probe `rtg/wbscreen`). `GetDisplayInfoData()` uses the handle when one is given and ignores the ID.
- **Screen visibility (Phase 246)**: only the frontmost RTG screen is on the board; every other RTG screen has `VP_HIDE` in `ViewPort.Modes` and the private `Screen.Flags` bit 0x2000, and a screen opened behind keeps `DHeight` 0 until it first comes to the front (`_intuition_rtg_show_front()`, probe `rtg/screenorder`). Tree dumps show that flag on the Workbench whenever an RTG screen is in front of it.

### 6.20 Disassembling Amiga App Binaries (Phase 151)

When an app misbehaves in lxa but its source is unavailable, **disassemble the binary** instead of guessing. This often pinpoints the exact ROM API call sequence the app expects, saving hours of speculation. Load the `develop-amiga` skill §13 for the full workflow; the short version:

```bash
export PATH=/opt/amiga/bin:$PATH
m68k-amigaos-objdump -D /path/to/AppBinary > /tmp/app.dis     # full disasm
m68k-amigaos-strings -t x /path/to/AppBinary > /tmp/app.str    # all strings + offsets
m68k-amigaos-nm /path/to/AppBinary                              # symbols if present
```

`m68k-amigaos-objdump` works directly on AmigaOS hunk-format executables (no need to extract sections first). Strings and string xrefs are the fastest way to locate the routine that opens a specific dialog, requester, or window.

**When to disassemble** (in priority order):
1. App opens a window but the body is blank → find what the app does immediately after `OpenWindow*` returns (it usually calls `GT_RefreshWindow`, walks `GfxBase->MonitorList`, enumerates `NextDisplayInfo`, etc.). The empty body almost always traces back to one of these enumerator calls returning empty in lxa.
2. App exits silently with rv ≥ 26 → find the OpenLibrary chain and the first probe-and-bail check.
3. App calls a documented ROM function with unexpected arguments → confirm the calling convention by reading the surrounding asm.

**For full-task disassembly** (sweeping a 600+ KB binary for a specific feature), launch a `general` subagent with a focused prompt — the disassembly output is too large to inspect in the main context. Phase 151 used this pattern successfully to locate DPaint's mode-list populator at `0x16aac` from a 2-line clue ("Screen Format dialog body is blank").

### 6.21 "Stub Returning NULL" is the Single Most Common Root Cause

When an Amiga system library function in `src/rom/lxa_<libname>.c` is implemented as a **stub returning NULL** (often with a comment like *"apps should handle NULL gracefully"*), it almost certainly breaks one or more apps that the comment author did not test against. Real AmigaOS never returns NULL from these functions for documented well-formed inputs. Examples found in the wild:

- `OpenMonitor(NULL, 0)` returning NULL → DPaint Screen Format dialog mode-list panel is blank (Phase 151).
- (Add future findings here as they surface.)

**Audit pattern**: `doc/stub-inventory.md` lists every known stub/partial (Phase 203). Run the app with `--strict-unimplemented` or inspect the `lxa.log` summary to see which ones it actually hits. Comments such as `returning NULL`, `not implemented` or `apps should handle` without an `LXA_UNIMPLEMENTED` call are bugs in the inventory: add the macro.

**Detection from outside**: A symptom that *looks* like an Intuition rendering bug (blank panels, missing widgets) is frequently a graphics/exec stub returning NULL one layer down. Before instrumenting Intuition rendering paths, list every system call the app makes between `OpenWindow` and the first `WaitPort`/`Wait` and check each one for stub status.

### 6.22 LPRINTF Stderr Interleaving — Diagnostic Logging Pitfall

When ROM code calls `LPRINTF()`/`DPRINTF()` from inside a high-frequency hook (e.g., the VBlank IRQ handler `VBlankInputHook`, the per-pixel `WritePixel`, the inner mouse-event loop), the host stderr stream interleaves at byte boundaries because Musashi may dispatch the next CPU cycle that triggers another `EMU_CALL_LPUTS` mid-line. Multi-line dumps from a single function become **shredded** in `lxa.log`, with `_intuition: VBlankInputHook…` snippets injected mid-`%08lx`.

**Symptoms**: `grep "MyLog: bounds=(0,0)-"` finds the prefix but the rest of the line is garbage; `grep -c MyLog` returns 1 when you expected 16.

**Workarounds** (in order of preference):
1. **Make each LPRINTF a single short line** with a unique stable prefix (e.g., `P151_GAD %d t=%x f=%x p=%d,%d s=%dx%d R=%lx T=%lx S=%lx`). Then `grep -aoE "P151_GAD [^_]+"` extracts only well-formed lines.
2. **Suppress the interleaving source temporarily**: lower the offending high-frequency LPRINTF (e.g., `VBlankInputHook calling PIE`) to `DPRINTF(LOG_DEBUG, …)` only for the duration of the diagnostic session — but **revert before commit** (see §6.3).
3. **Do NOT try to write to a host file from ROM via `fopen`/`fprintf`**: those symbols don't exist in the m68k ROM environment (linker error: `undefined reference to fopen`). The only viable host-bridge from ROM is `lputc`/`lputs`/`lprintf` via the `EMU_CALL_LPUTS` illegal-instruction trap.
4. **LPRINTF costs emulated time**: formatting runs in m68k code, so every LPRINTF burns thousands of emulated cycles. Phase 201 demoted the per-VBlank/per-Signal INFO lines (VBlank overhead dropped from 11 % to 2.5 % of a frame). Never leave INFO-level LPRINTFs in hot paths (VBlank, Signal/Wait, input, per-item rendering).

**Rule for new instrumentation**: Always design the LPRINTF format to be **one line, ≤120 chars, with a unique prefix grep can anchor on**. Multi-line dumps via consecutive LPRINTFs are unsafe in any code path that runs more than ~10 times per second.

### 6.23 ROM Code Cannot Use Host stdio

ROM code (`src/rom/`) is cross-compiled to m68k and linked against a tiny ROM-only runtime. **Standard C library headers are not usable**:

- `<stdio.h>`: declarations conflict with `src/rom/util.h` (both declare `strlen`, `memcpy`, etc. with slightly different signatures). Including it triggers `error: conflicting types for 'strlen'`.
- `fopen`, `fprintf`, `fclose`, `printf`, `puts`, etc.: not provided by the ROM linker. Forward-declaring them manually compiles but fails at link time with `undefined reference to fopen`.
- `malloc`/`free`: do not exist in ROM. Use `AllocVec`/`FreeVec` or `AllocMem`/`FreeMem`.

**The only host-side I/O bridge available from ROM is the `lputc`/`lputs`/`lprintf` family** in `src/rom/util.c`, which uses `EMU_CALL_LPUTC`/`EMU_CALL_LPUTS` illegal-instruction traps to call back into the host emulator. All ROM diagnostic output must go through these. To send arbitrary binary data to the host, add a new `EMU_CALL_*` opcode and a host-side handler in `src/lxa/emu.c`.

### 6.24 FS-UAE Reference Captures vs Canonical Amiga Geometry

Reference screenshots taken from FS-UAE (or any other emulator) often include **non-default overscan** that does not match real Amiga canonical geometry. Before using a reference image as ground truth for a pixel/layout test, verify what overscan and screenmode were active when the capture was taken. The canonical PAL Workbench is **640×256** (RKRM, `GfxBase->NormalDisplayRows == 256`); the canonical NTSC Workbench is **640×200**. OSCAN_STANDARD/MAX captures (e.g. 704×284, 720×284, 640×290) are *valid* Amiga configurations but are **not** what apps see by default on a freshly-booted system.

**Symptom**: A test asserts `image.height == reference.height ± 2`, the lxa capture is 247 px tall, the reference is 290 px tall, and the difference of 43 px tempts you to "fix" lxa's Workbench height. **Don't.** First check:

1. Does `lxa.log` show `OpenWorkBench` opening at 640×256? If yes, lxa is correct per RKRM.
2. Does `GfxBase->NormalDisplayRows` return 256? If yes, lxa is correct.
3. Was the FS-UAE reference taken with `Settings → Hardware → Amiga Model → Overscan` set to anything other than "Standard"? If yes, the reference is from an overscan configuration.

**Phase 158b/c (DPaint Screen Format)** was originally framed as a "coordinate origin bug" and a "PAL height clipping bug" because the lxa dialog (640×247) was visibly smaller than the FS-UAE reference (639×290). Disassembly proved DPaint sizes its dialog from `Screen.Height − 13`, so the smaller canonical Workbench yields a proportionally smaller dialog and GadTools auto-layout places panel headings further down within the upper framed panels — **this is correct rendering of correct geometry**. The phases were re-framed (no code change) and the test (`ScreenFormatLayoutOnCanonicalPALWorkbench`) re-enabled with assertions for canonical-PAL geometry instead of FS-UAE-overscan geometry.

**Rule**: Re-capture references on lxa (or on a real Amiga at the documented default mode) before asserting pixel-accurate equality. Do not change Workbench/screen geometry to match an overscan-captured reference image.

### 6.25 Relay Trace and `tracediff` (Phase 233)

When an app behaves differently on lxa and the cause is unclear, compare its **library calls** with real AmigaOS before forming hypotheses (the WINE `+relay` workflow):

```yaml
# tests/scenarios/<x>.yaml
steps:
  - trace: "dos.library:Open,Seek,Close;graphics.library:Text"   # NDK names or LVOs; lib:* = all
  - launch
  ...
```
```bash
cd tools && python3 -m rdd run ../tests/scenarios/<x>.yaml --out ../build/rdd-trace
python3 -m rdd tracediff ../build/rdd-trace/<x>        # first divergence: call order or return value
```

- lxa side: `LXA_TRACE=<spec>` / `LXA_TRACE_FILE` or `lxa_trace_start()` (pylxa `trace_start`); reference side: lxaprobe `TRACE`. Same JSON-lines format.
- Only top-level calls of the application are compared: calls from lxa's ROM code and calls nested inside another traced call are library-internal. Arguments and return values are typed by the NDK clib prototypes (pointers/BPTRs compare as NULL/non-NULL; VOID returns are ignored).
- `LXA_TRACE_INJECT="lib:lvo:delta"` offsets a function's return values — a deliberate bug for testing the tool (`tests/rdd/test_tracediff.py`).
- First catches: `Close()` returned 1 instead of DOSTRUE; `Seek()` returned the new instead of the old position (and allowed seeking past EOF).

### 6.26 Library Override Mode (Phase 235, diagnostic only)

To bisect whether a divergence lives in one of lxa's libraries or below it, run with the user's own AmigaOS 3.1 binary of that library:

```bash
LXA_OVERRIDE=iffparse,asl lxa ...        # or pylxa / GTest drivers (read at lxa_init)
LXA_OVERRIDE_DIR=/path/to/Libs           # default: ~/.cache/lxa/refsys/SYS-aga/Libs
```

The library in lxa's ROM (math*) stays private to it, or lxa's own file in `LIBS:` (asl, diskfont, iffparse, ...) is bypassed, and `OpenLibrary()` loads `LIBS:<name>` from that directory. Only hardware-independent libraries that 3.1 itself loads from disk are accepted (asl, iffparse, diskfont, locale, commodities, datatypes, amigaguide, math*, rexxsyslib, ...). If the app behaves like on the reference with the override, the bug is in lxa's library; if not, it is below (exec/graphics/intuition/dos). Never commit or ship those binaries; lxa's own implementations stay mandatory (§1). `tests/exec/libident` prints which implementation answered.

### 6.27 Shell and Command Execution (Phase 221)

- C: commands run **inside the shell's process** via `RunCommand()` (as on AmigaOS): a command's stack overflow corrupts the shell. lxa gives commands at least 16 KB of stack because ROM routines need more than 4 KB.
- `System()`/`Execute()` run their command line through the shell (`sys/System/Shell.c`), so variables, aliases, redirection and return codes behave like a 3.1 CLI; several lines run like a command file (probe `dos/syslines`), with `Execute()` before the lines of its input; `C:Execute` runs command files (`.key/.def/.bra/.ket`).
- The shell looks a command up before it opens the redirections (`find_external()`): what is wrong with the name goes to the shell's own output and no file is made.
- **Nothing in lxa may block in the host for input**: `Read()` and `WaitForChar()` of the terminal ask once and then `Delay(1)`, or every Amiga program stands still. Look and read are one step under `Forbid()`: another reader may take the line in between. The one exception is `--deterministic` with a terminal or a pipe: on the virtual clock a tick takes no time, so lxa waits in the host there (`_dos_waitforchar()`), and everything with it.
- **The window of a `CON:` handle comes and goes** (AUTO, WAIT, `lxa_dos.c`): touch `ch_Window` and the console request only between `con_enter()` and `con_leave()`. The process "CON" (`con_watcher()`) closes the window for the user, also after the program that opened it has ended. It has priority 5: what wakes it must happen once for each act of the user, never again and again as long as a state lasts, or no program at 0 runs any more. Probes of the harness run at 5 and do not see that: `SetTaskPri()` to 0 (`dos/conagain`).
- `NameFromLock()` returns volume-based names (never assign names); protection bits live in a host extended attribute.
- **The buffer of a file handle is where 3.1 has it**: `fh_Buf`, `fh_Pos`, `fh_End` (comment at `struct
  lxa_dos_buffer_state` in `lxa_dos.c`, probe `dos/inputbuf`). Programs read and write them, so never keep a copy of what
  is in there. A command's arguments are in the buffer of its `Input()`; the handle's own one waits in `g_lxa_injects`
  until the command, or the process that `CreateNewProc(NP_Arguments)` made, has ended. That process puts them there
  itself when it starts, and each takes out its own only. Several processes may use one handle: the fields and the
  buffer are touched under `Forbid()` only, never over a `Read()` or `Write()`, after which another buffer may be in the
  handle, and a buffer in use is freed by its last user (`lxa_dos_users()`, test `dos/sharedhandle`).
- Output parity is checked by `tests/shell_parity/*.script` against WB 3.1's own commands; add a script line rather than a hand-written expectation when you change a command.

### 6.28 Window Chrome Facts (Phase 223, reference-verified)

- System gadgets come **first** in a window's gadget list and have GadgetID 0: identify them by `GadgetType & GTYP_SYSTYPEMASK`, never by position or ID.
- A window opened by tags without `WA_MaxWidth/Height` gets its initial size as maximum; without `WA_Top` it opens just below the screen title bar.
- The Workbench screen: `WBorTop` 2, `MenuHBorder`/`MenuVBorder` 4/2, pen 3 = 102,136,187, display ID = the requested mode.
- `python3 -m rdd gallery` renders every gallery golden next to the reference; text differences there are the ROM font (Phase 225), not layout.

### 6.29 Register Contracts, Volumes and the Harness Workbench (Phase 238)

- **"Preserves all registers" is ABI.** Disable/Enable/Forbid/Permit and ObtainSemaphore/ObtainSemaphoreShared/ReleaseSemaphore go through `EXEC_PRESERVE_ALL` wrappers (`exec.c`); GCC's C code may clobber D0/D1/A0/A1. AmiBlitz3 kept a list pointer in D0 across `Disable()` - the symptom was an `AllocPooled(NULL, …)` thousands of calls later. Relay traces carry `"ra"` (caller's return address): search the app's binaries for the bytes before it to find the call site.
- **Volumes**: the boot volume is "System", RAM: is "Ram Disk" (`vfs_set_volume_name()`); NameFromLock/Examine use volume names and they work as path prefixes. Never assign a name that is also a volume name (the old `System:` assign). pylxa builds a private SYS: root laid out like the WB 3.1 partition; T:/ENV: live in RAM:.
- **`LXA_WB_WINDOW=1`** (suite-ref and mass runs) opens LoadWB's backdrop window on the Workbench screen before the program starts, as on the reference; it is `app: false` in tree dumps and not in `lxa_get_window_count()`.

### 6.30 Corpus Residue Lessons (Phase 244)

- **Return registers are ABI, also for BOOL.** GCC returns a 16-bit BOOL in the low word of D0 and leaves the upper word undefined; programs test all 32 bits (AmiBlitz3: `MatchPatternNoCase()` "matched" with 0x004B0000). Library entry points return `LONG`, never `BOOL`/`BYTE` (probes `dos/boolret`, `exec/byteret`).
- **The reference trace keeps only the last `TRACE` command** (lxaprobe resets its log per library) and at most 64 functions: trace one library per run, list functions by name instead of `lib:*`.
- **tracediff picks the reference's busiest task**; when the app renames itself or the reference runs system tasks (input.device, Background CLI), name the task (`build`-local helper or `--task`).
- **Calls from disk libraries count as the app's** on both systems (reqtools, diskfont): a missing ROM class shows up as `NewObjectA(..."fillrectclass") -> 0` inside a third-party library's call sequence.

## 7. Quick Start
1. Check `roadmap.md`.
2. Load `lxa-workflow` to understand the process.
3. Load `develop-amiga` for coding standards.
4. Load `lxa-testing` to plan your tests.
5. For UI tests, load `graphics-testing` for host-side driver patterns.

### 6.31 ARexx (Phase 250)

- **Layout**: rexxsyslib.library is a disk library (`src/rom/lxa_rexxsyslib.c`); `SYS:System/RexxMast` owns the REXX port and starts one `SYS:System/ARexx` process per program (glue `sys/System/ARexx.c` + Regina in `src/regina/`, LGPL, patches marked `LXA`, list in `src/regina/README.lxa`); `SYS:Rexxc` holds RX/HI/TS/... Probes: `tests/probes/rexx/`.
- **Regina is built `-m68000 -fbbb=-`**: the bebbo optimizer and 68020 code generation miscompile parts of Regina. Do not "optimize" the flags without running the rexx probes.
- **Never hand a child process its arguments with `NP_Arguments` when the parent shares the shell's input**: lxa's CreateNewProc injects NP_Arguments into the input buffer, which corrupted RunCommand's inject/restore and made the shell re-run `rx`'s arguments. RexxMast passes the RexxMsg in `tc_UserData` (set under Forbid).
- **Per-program cost is emulated time**: the rexxmast probe runs ~170 programs in the 20 s reference budget. RexxMast keeps loaded seglists and restores their data/BSS image per run, so keep Regina's BSS small (large buffers are heap-allocated, `lxa_lex_buffers()`) and keep INFO logging out of process creation.
- **Regina's RXHLT/RXTRC exits are rejected by RexxStart (3.9.6)**: halt and trace flags (HI, TS/TE, Ctrl-C) are polled once per clause through `lxa_arexx_poll()`.

### 6.32 input.device Task, Commodities and Exchange (Phase 251)

- **Input handlers run in input.device's task** (priority 20, `_input_device_task()` in `lxa_dev_input.c`), as on 3.1: the level-3 interrupt only signals it when there is work (input pending, IECLASS_TIMER event due every 6 frames, §6.15); IND_WRITEEVENT is processed there before DoIO() returns. Handlers may AllocMem; commodities' custom objects run with interrupts enabled (probe `input/handlertask`). A program that busy-waits inside `Forbid()` now starves Intuition's input, as on 3.1.
- **A handler that swallows or replaces an event wins**, for keys, mouse buttons and pointer moves (`_input_device_dispatch_event()` in PIE; golden `InputSwallow/interactive-input_swallow`).
- **Exchange is the commodities controller**: `BrokerCommand(NULL, id)` goes to the broker named "Exchange"; CXCMD_LIST_CHG goes to it on CxBroker, every ActivateCxObj of a broker and broker deletion (probe `commodities/listchg`). Reserved vectors are one `moveq #0,d0; rts` routine (`commodities/reserved`).
- **Pointers apps scan must not be NULL**: Fish KCommodity walks `GfxBase->copinit` with the 1.x layout inside `Forbid()` looking for the sprite moves; with NULL it scanned low memory forever. copinit is 3.1's 192-byte table (`graphics/copinit`); lxa's ROM copy of the table is aligned so such a scan ends in read-only ROM.
- **Interrupts that cannot reschedule set SFF_SAR**: when the IRQ hits during Forbid() or supervisor code, `exceptions.s` sets SysFlags bit 15, and Permit()/Enable() hand the CPU to the woken higher-priority task (probe `exec/systasks` saw input.device "ready" behind a priority-0 task).
- **Scenario option `wb31: true`** gives both backends a `WB31:` assign on the Workbench 3.1 partition (lxa: `~/.cache/lxa/refsys/SYS-<profile>`), so goldens can run WB 3.1 binaries such as `WB31:Tools/Commodities/Exchange` (golden `ExchangeGate/exchange-gate`); the golden check skips (77) when the partition is missing. Never copy those binaries into the repository.
- **GadTools works in its program, by messages** (Task S15b): arrows and listviews do nothing until the program calls `GT_GetIMsg()`/`GT_FilterIMsg()`, which count IntuiTicks, not time (`gt_translate_imsg()`, probes `gadtools/arrow*`, `list*`). Never do such work in input.device's task. How a task draws (a part of a group, a whole list) is in a record of that task (`struct LxaGtDraw`), never in the gadget or a global: `RefreshGList()` waits for the layer, and input.device's task draws the same gadgets meanwhile (probes `gadtools/dragupdate`, `twotasks`).
- **A probe that counts frames must not stand on a boundary**: the same probe can pass or fail after an unrelated change of the ROM. Begin and act two frames after a timer event (`tests/probes/tickprobe.h`, `gtheld.h`) and start it at several moments of a frame before you trust it.
- **One GADGETUP per GadTools cycle click** (lxa posted a second one with code 0, so Exchange toggled twice); disabled-gadget ghosting is aligned to the window, like every area pattern (`lxa_ghost_rect()`, probe `graphics/patternlayer`).

### 6.33 BOOPSI Classes and System Imagery (Phase 252)

- **Custom gadget input is 3.1's protocol**: the gadget under a SELECTDOWN is found with GM_HITTEST, gets GM_GOACTIVE with that event, then every input event (buttons, moves, keys, IECLASS_TIMER ticks) as GM_HANDLEINPUT until it returns GMR_NOREUSE/GMR_REUSE; the window sees none of those events. Goldens `CustGadInput` and `GadClassInput` compare the IDCMP sequence with 3.1.
- **Whatever another task may close is in use or held**: code that draws a window or screen that is not the caller's, or keeps a pointer to it over anything that may wait, goes between `_hold_begin()`/`_hold_end()` (with the locks, to draw) or `_use_begin()`/`_use_end()` (without, to call class methods or handle input); closing and removing wait for both. Rule: comment at `g_uses` in `lxa_intuition.c`; tests `closebusy`, `screenstress`.
- **Several layer locks are taken with `lxa_lock_all()`** (`src/rom/lxa_locks.c`, the rules and why they cannot deadlock or starve are in its head), never one after the other, never by trying again after a frame: two programs that draw all the time leave no moment in which all layers are free. Before a layer's or screen's memory goes: `lxa_lock_gone()`. Tests `intuition/starve` (limits from 3.1), `screenstress <seed> draw 250`, `lockstress <seed>` (nested locks at random), probe `intuition/arrangequeue`.
- **A question of Intuition ends with the 31st timer event of input.device without an answer** (REQVERIFY, MENUHOT, SIZEVERIFY; `_menu_verify_late()`, probe `intuition/verifylimit`), but MENUWAITING only with the menu button. Calls that wait for the button (`_button_wanted()`, `_screen_wait()`) rely on that: a new kind of question needs an end, too. Whoever waits for the user lends his layer locks (`_wait_lending()`), never `WaitTOF()` alone: input.device's task may need one before it gets to the release.
- **A dragged or sized window shows a frame** (the default; not with `--rootless`): from press to release input.device's task holds the screen's layers, as while menus are shown, and nobody is told anything; the window changes once, at the release. Rules: comment above `_intuition_menus_shown()`; tests `DragTest.Stress`, `DragTapTest`, probes `intuition/drag*`, `sizecalls`. GTest drivers run rootless unless they set `config.rootless = false`. New code that moves, opens or closes windows or screens calls `_frame_over()` first, before it reads or notes anything (probe `intuition/dragzip`).
- **A program's clip region is for its own drawing**: what Intuition draws in a window goes between `lxa_clip_off()` and `lxa_clip_on()` (`src/rom/lxa_layers.h`), never through `InstallClipRegion()`, which allocates and copies: covered contents are lost without memory, and it is 30 times slower (probes `intuition/clip*`, test `closebusy clip`).
- **The mouse pointer** is worked out on the host (`src/lxa/pointer.c`): the ROM only says what a window gets, when it goes, and each timer event (`EMU_CALL_INT_POINTER`). The image is read from the program's memory in every frame, as the chips do: Deluxe Paint V draws its progress bar there. A captured picture does not have the pointer; tests ask `lxa_get_pointer()` (pylxa `pointer()`), and `tests/cli/test_pointer.py` looks at the host's cursor (probes `intuition/pointer*`, `rtg/pointer`).
- **ObtainGIRPort returns a copy** of the window's RastPort (freed by ReleaseGIRPort). BGUI gadgets SetFont the RastPort they get; with the shared RPort Typeface's preview window lost its font (golden `Typeface/typeface-preview`).
- **A plain `Request()`** (Task S12i): only the newest requester's gadgets are hit; drawing and input use its layer and ask `_gadget_requester()` for it. The layer is made, placed and linked in one step with all layers locked, and drawn into afterwards with only its own locked: `Request()` that asks for more locks while it holds one deadlocks with input.device's task (`DragTest.Stress`). While the user holds a gadget, `Request()`, `EndRequest()` and `CloseWindow()` of that window wait (probes `intuition/reqheld`, `reqendsys`, `closeheld`). Under a requester depth, zoom, sizing gadget and drag bar work; the close gadget and the program's gadgets are not pressed at all, so nothing waits for them (`reqclose`, `reqendgad`).
- **Whose is a press of the select button**: the first gadget of the list at that place decides, also a disabled one and the drag bar; what lies behind it is not reached. The whole rule is in the comment at `_find_gadget_at_pos()`; probes `gadcovers`, `barpress`, `barpressback`, `bargadget`. A backdrop window has no system gadget but the close gadget; `OpenWindow()` clears the flags (`barwindow`, `barbackdrop`).
- **Intuition draws gadgets, GadTools only their texts, levels and lines**, in `GT_RefreshWindow()`, `GT_BeginRefresh()` and on changes; it must not clear what it draws into (probe `gadtools/generictext`): programs lay texts of their own over it.
- **What a program sees only on wall time** no golden shows: use a changed dialog once with `rdd play` on a private X display. GFA-BASIC's text was wiped by the console's late repair there, never on the virtual clock (probe `console/stdrepair`).
- **System requesters**: BuildSysRequest/BuildEasyRequestArgs buttons are frbuttonclass objects whose GadgetText is the caller's IntuiText (sized in its ITextFont, drawn in TEXTPEN/JAM1); a trailing empty gadget (type 0, flags 7) carries the image that draws the dither, the recessed box and the body (probe `intuition/sysreq`). Tests counting requester buttons must skip zero-size gadgets.
- **The artwork is lxa's own** (Phase 294): `src/look/default.look`, packed into the area `g_look` of the ROM (`src/rom/lxa_look.h`, `src/lxa/look.c`; ROM code reads it at run time only, because another look can be put there). **Never put into the repository what 3.1's glyphs, images or pointers look like**, not in a table, a test's expected output, a comment or a picture, nor draw one after it; a probe that prints it is marked (§1a rule 4). ctest `own_look_check` (`tools/rdd/artwork.py`) looks for it, but finds no drawing that is only similar. Its two exceptions, by path and sha256, are the pictures of ProTracker and SysInfo in `doc/apps`, whose letters the programs draw from their own data; only the user decides about another. 3.1's look is what `SYS:Tools/SaveLook` saves there (`doc/look.md`, `tests/rdd/test_savelook.py`): never hand-edit that file, save it again. Sizes and rules are 3.1's (probes `intuition/sysiscaled`, `sysiheight`, `monopens`): MENUCHECK and AMIGAKEY have a size per font; a DrawInfo with `dri_Depth` 1 has images of its own, whatever the look; DEPTH/ZOOM/CLOSE/SDEPTH stretched to IA_Height consist of rows of the 11-row image (`rows` in the look file); SIZEIMAGE ignores IA_Height. Intuition creates window and screen gadget images with IA_Height = the gadget height. The window's edge lies above its gadgets until one is drawn alone, so an image's outermost pixels need the edge's pen (probes `intuition/edgesame*`). An Amiga program that uses `<inline/...>` or `<proto/...>` passes a `WORD` with garbage in the register's upper half, and 3.1's `GetDefPrefs()` looks at that.
- **Old look** = a DrawInfo without DRIF_NEWLOOK: the old-look images (`LXA_SYSI_OLDLOOK` size flag) and pre-V36 pens; old-look menus have no extra right padding. The window title starts 10 px right of the close gadget (lores: 1 px), 4 px without one (probe `intuition/wintitle`). The menu checkmark is drawn one row below the item top; the Amiga key follows the item's text (probe `intuition/menulook`).
