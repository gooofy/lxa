# App Workflows Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Test complete workflows (edit, save, compile, run, reload) of twelve apps against real AmigaOS 3.1, make KickPascal's work first, and let the failures of the others order the remaining work.

**Architecture:** The twin runner in `tools/rdd` learns to compare files an app saved, to restart an app inside a scenario, and to seed files. KickPascal is taken end to end with it. The other eleven apps then get scenarios, and their clustered failures become roadmap phases.

**Tech Stack:** Python 3 (`tools/rdd`, `unittest`), YAML scenarios, FS-UAE reference machine, C (`src/rom` m68k, `src/lxa` host), CTest/GTest.

**Spec:** `doc/specs/2026-12-24-app-workflows-design.md`

**Scope:** This plan ends when the sweep's failures are clustered into numbered phases. Those phases cannot be planned before the sweep has run; each gets its own plan. The spec's "Done when" is met after them.

## Global Constraints

- All rules in `AGENTS.md` apply. Load the skills it names: `rdd-reference`, `rdd-review`, `lxa-testing`, `develop-amiga`, `compat-sweep`.
- Expected results come only from the reference. Never edit a golden's `ref/` directory.
- No workaround in lxa for one named app. Never implement or stub a third-party library; if one is missing, stop and tell the user.
- App binaries, disk images and programs compiled by an app are never committed.
- Zero failing tests at the end of each phase: `ctest --test-dir build --output-on-failure -j16 --timeout 180`. Full suite at most 120 s; line coverage never decreases.
- Version bump per phase as in the `lxa-workflow` skill.
- Work on branch `app-workflows`. End commit messages with the attribution line in force.
- `.gitignore` hides names such as `*.out`, `*.exe` and `*.a`: add new golden files with `git add -f` and check `git status --ignored tests/golden`.
- Do not export `SDL_VIDEODRIVER=dummy` for reference runs: FS-UAE inherits it and never opens its serial port.

## Review Focus

1. The app saves under another letter case than the scenario names: the file is still found (Task 2).
2. The app saves nothing on lxa: reported as a difference for that file, other files still compared (Task 2).
3. The app will not exit at a restart, for example because of an "unsaved changes" requester: the step fails with a clear message, no hang (Task 3).
4. A run writes into its app directory: the user's `../lxa-apps` stays untouched (Task 3).
5. `rdd play` is started a second time: the user's earlier work is still there (Task 7).

## File Structure

| File | Responsibility |
|---|---|
| `tools/rdd/appfiles.py` (new) | locate, mask, hash, store and compare saved files |
| `tools/rdd/play.py` (new) | run a catalogued app interactively from a persistent copy |
| `tools/rdd/scenario.py`, `backend_lxa.py`, `backend_ref.py` | new scenario keys and steps |
| `tools/rdd/bundle.py`, `compare.py`, `golden.py`, `cluster.py`, `report.py`, `compat.py` | carry file results and coverage |
| `tests/scenarios/workflows/*.yaml` (new directory) | one or more workflow scenarios per app |
| `tests/rdd/test_appfiles.py`, `test_restart.py`, `test_compat.py`, `test_play.py` (new) | unit tests; CTest runs them as `rdd_python` |

---

### Task 1: Roadmap restructure

Goldens may only name phases that exist in `roadmap.md`, so this comes first.

**Files:** Modify `roadmap.md`

**Interfaces:** Produces phase numbers 280-288 used below.

- [ ] **Step 1: Add milestone "M5W — App Workflows"** before M5 in the overview and body:
  - Phase 280, workflow harness (Tasks 2-4)
  - Phase 281, KickPascal pilot (Tasks 5-7). Move into it the part of Phase 270 that KickPascal needs.
  - Phase 282, workflow sweep (Tasks 8-11)
- [ ] **Step 2: Split 255 and 256.** Each keeps its number for its first group, so existing references stay valid. Move the TODO items, wording unchanged:
  - 255: missing libraries and resources
  - 283: exec/dos slots and handlers (C:Mount, `RawIOInit` etc., `FindSegment`, `AbortPkt`, `fh_Buf`, `Open("*")`, CON: options, vim)
  - 284: SysInfo and machine identity (CIA timers, gate-array registers, the `DISABLED_` SysInfo tests)
  - 285: bullet.library
  - 256: stub inventory of intuition, graphics, gadtools and layers
  - 286: app and gallery golden residue on the `aga` profile
  - 287: residue on the `rtg` profile
  - 288: single-program Fish disk cases, from both
- [ ] **Step 3: Update references to moved items.** `grep -rn "Phase 25[56]" src tests tools doc/sweeps/owners.yaml`: change only those whose item moved. Regenerate the inventory with `tools/stub_inventory.py` if a macro text changed.
- [ ] **Step 4: Set the order** in "Next Phase": 280, 281, 282, the phases found by the sweep, then 276 with the cheap speed wins of 274 (start with the per-instruction debug callback `cpu_instr_callback`, about 36 % of a CPU-bound run), then 258, 253, 254, then the rest of M5. The sweep may move 253, 254 and 258 forward. After that: FreeAction, AQB, JIT (275), bootable system. Give FreeAction its own numbered phase, 289, replacing 272; note there that it needs an explicit exception to the third-party rule and is kept clean of the disassembly in `../../../revaction` and `../../../freeaction/others`.
- [ ] **Step 5: State the policy exception** in "Roadmap Policy" item 1: 270 and 276 run early because compile-and-run apps and lxa's own development need them.
- [ ] **Step 6: Change the 1.0 criterion** to: "25 real applications rated Gold or better, including the twelve of M5W on workflow coverage, every rating backed by checked-in reference goldens, and no stubbed system-library LVO left that any corpus app calls."
- [ ] **Step 7: Refresh the scoreboard:** apps 36 catalogued, 27 Gold or better on startup coverage, 0 on workflow coverage; goldens 76. Recount from `apps/compat.yaml` and `tests/golden`.
- [ ] **Step 8: Verify.** Run `ctest --test-dir build --output-on-failure -R 'golden_lint|stub_inventory_check|rdd_python'`. Expected: all pass.
- [ ] **Step 9: Commit** `roadmap: app workflow milestone, 255/256 split`

### Task 2: Compare saved files

**Files:** Create `tools/rdd/appfiles.py`, `tests/rdd/test_appfiles.py`. Modify `scenario.py`, `bundle.py`, `schemas/meta.schema.json`, `compare.py`, `golden.py`, `cluster.py`, `report.py`, `compat.py`, both backends, `doc/rdd-snapshot.md`.

**Interfaces — Produces:**

```yaml
app: {manifest: kickpascal2, writable: true}
steps:
  - snapshot:
      name: saved
      files:                       # relative to the app directory; needs writable: true
        - bin/KP2/hallo.p
        - {path: bin/KP2/hallo, hash_only: true}                        # compiled program
        - {path: doc.x, ignore: [{offset: 12, length: 4, why: "date"}]} # why is required
```

```python
# appfiles.py
def normalise(entry) -> dict            # {"path", "hash_only", "ignore"}; ValueError on bad input
def locate(app_dir: str, rel: str) -> str | None        # case-insensitive in every path component
def collect(app_dir: str, entries: list, bundle_dir: str, require: bool) -> list
def compare(lpath: str, rpath: str) -> list             # bundle directories
```

`collect` returns, and `write_bundle(..., app_files=records)` stores in `meta.json` as `app_files`, records `{"path", "size", "sha256", "hash_only", "ignore"}` or `{"path", "missing": true}`. The hash is taken after zeroing ignored ranges. Unless `hash_only`, the masked content is stored as `<bundle>/files/<index>.bin` (index-based names avoid case, umlaut and `.gitignore` trouble). `require=True`, used on the reference, raises `FileNotFoundError` for a missing file; on lxa it is recorded as missing.

`compare` returns `[{"path", "kind": "missing"|"size"|"content", "lxa", "ref", "first_offset"}]`; `first_offset` is `None` for hash-only files. `compare_bundles` adds `res["files"]` and `res["files_equal"]`; the verdict order is `tree`, `files`, `pixels`, `output`, and `identical` also requires equal files.

- [ ] **Step 1: Write the failing tests**

```python
class AppFiles(unittest.TestCase):          # self.app and self.b are temp directories
    def test_locate_ignores_case(self):
        write(self.app, "Bin/Hallo.P", b"x")
        self.assertTrue(appfiles.locate(self.app, "bin/hallo.p").endswith("Bin/Hallo.P"))

    def test_locate_rejects_paths_outside_the_app(self):
        with self.assertRaises(ValueError):
            appfiles.normalise("../other/file")

    def test_ignore_needs_a_reason(self):
        with self.assertRaises(ValueError):
            appfiles.normalise({"path": "a", "ignore": [{"offset": 0, "length": 4}]})

    def test_ignored_bytes_do_not_count_but_others_do(self):
        ign = [{"offset": 0, "length": 2, "why": "date"}]
        self.assertEqual(self.diff(b"AAxx", b"BBxx", ign), [])
        d = self.diff(b"AAxy", b"BBxx", ign)
        self.assertEqual((d[0]["kind"], d[0]["first_offset"]), ("content", 3))

    def test_missing_on_lxa_is_a_difference_and_others_are_compared(self):
        d = self.diff_many({"b": b"1"}, {"a": b"1", "b": b"2"})
        self.assertEqual([(x["path"], x["kind"]) for x in d], [("a", "missing"), ("b", "content")])

    def test_missing_on_reference_raises(self):
        with self.assertRaises(FileNotFoundError):
            appfiles.collect(self.app, [appfiles.normalise("nope")], self.b, require=True)

    def test_hash_only_stores_no_content(self):
        write(self.app, "prog", b"\0\0\3\xf3")
        appfiles.collect(self.app, [appfiles.normalise({"path": "prog", "hash_only": True})], self.b, True)
        self.assertFalse(os.path.exists(os.path.join(self.b, "files")))
```

Extend `test_golden.py`: a file difference fails a golden unless the snapshot has `files_known_diff` naming a phase; when the difference is gone, `tighten` is reported; `lint` rejects an unscheduled phase there. Add to the scenario tests: `files` without `writable: true` raises `ScenarioError`.

- [ ] **Step 2: Run** `python3 -m unittest discover -s tests/rdd -p 'test_appfiles.py'`. Expected: FAIL, no module `rdd.appfiles`.
- [ ] **Step 3: Implement** the interface above. `golden.promote` records `files_known_diff: <phase>` the way it records `stdout_known_diff`. `rate_scenario` treats unequal files like unequal stdout (silver). `cluster` emits `"<scenario>: saved file <path> <kind>"` with suspect `("dos", "file")`. `report` gets a "files" column.
- [ ] **Step 4: Run** the same command and `-p 'test_golden.py'`, then `ctest --test-dir build -L golden -j16 --timeout 180`. Expected: PASS; existing goldens unchanged.
- [ ] **Step 5: Commit** `rdd: compare the files an app saves (Phase 280)`

### Task 3: Restart and seeded files

**Files:** Modify `scenario.py`, `backend_lxa.py`, `backend_ref.py`. Create `tests/rdd/test_restart.py`, `tests/scenarios/workflows/` with `restart-selftest.yaml` (app `kickpascal2`: launch, wait for its window, `restart`, wait again, snapshot).

**Interfaces — Produces:**

```yaml
app:
  manifest: kickpascal2
  writable: true
  seed: {"bin/KP2/hallo.p": "tests/scenarios/workflows/data/hallo.p"}   # app path: repo path
steps:
  - restart            # or {timeout: ms}, default 5000
```

- `seed` copies repository files into the private copy before launch on both sides. It needs `writable: true`, and the file contents go into `Scenario.cache_key`.
- `restart` ends the program as `quit` does if it still runs, then launches it again with the same files, assigns and arguments. If it survives, the step fails with `program did not exit`.
- On the reference, an agent reply `nothing running` means it already exited.
- On lxa, `restart` closes the `Lxa` object and creates a new one with the same settings. Move the setup code of `run()` into `boot(scn, tmp, app_dir, build) -> Lxa`. RAM: does not survive a restart on lxa, so files that must survive belong in the app directory; document this in the DSL docstring.

- [ ] **Step 1: Write the failing tests.** `Restart.test_restart_keeps_saved_files`, `test_survivor_fails_the_step` (error contains `program did not exit`; the run takes under 30 s), `test_seed_reaches_the_app`, `test_seed_changes_cache_key`, `test_original_app_dir_is_untouched` (hash all files of the source directory before and after). Use a temporary manifest and app directory holding an existing sample binary, with `LXA_APPS` pointing at it, so the tests need no user media. For the survivor use a sample that ignores CTRL-C and has no close gadget; add `samples/Tests/Dos/Stubborn` if none exists.
- [ ] **Step 2: Run** `python3 -m unittest discover -s tests/rdd -p 'test_restart.py'`. Expected: FAIL, unknown step `restart`.
- [ ] **Step 3: Implement** both keys on both backends.
- [ ] **Step 4: Run** the tests again (PASS), then `cd tools && python3 -m rdd run ../tests/scenarios/workflows/restart-selftest.yaml --out ../build/rdd-w`. Expected: both backends `ok`.
- [ ] **Step 5: Commit** `rdd: restart step and seeded files (Phase 280)`

### Task 4: Ratings state their coverage

**Files:** Modify `tools/rdd/scenario.py`, `tools/rdd/compat.py`. Create `tests/rdd/test_compat.py`.

**Interfaces — Produces:** top-level scenario key `coverage: startup | workflow` (default `startup`), `Scenario.coverage`; field `coverage` on every app and scenario entry in `apps/compat.yaml`; top-level `workflow_ratings` with the same keys as `ratings`, counting only apps with workflow coverage.

- [ ] **Step 1: Write the failing tests**
  - `app_scenarios()` also finds files in `tests/scenarios/workflows/`, but only those with `coverage: workflow`, so `restart-selftest.yaml` is left out
  - an app with a tested workflow scenario has coverage `workflow`; one whose workflow scenario is `untested` stays `startup`
  - the app rating is the worst of both scenarios
  - `drops()` does not report a lower rating when coverage went from `startup` to `workflow`, and does when coverage is unchanged
  - the dashboard shows the coverage next to the rating
- [ ] **Step 2: Run** `python3 -m unittest discover -s tests/rdd -p 'test_compat.py'`. Expected: FAIL.
- [ ] **Step 3: Implement.** Entries without `coverage` in an old database read as `startup`.
- [ ] **Step 4: Run** the tests, then the full suite. Expected: PASS.
- [ ] **Step 5: Close Phase 280** in `roadmap.md`, bump the version, commit `Phase 280 completed: workflow harness`

### Task 5: KickPascal's editor shows typed text correctly

Known defect, seen on 2026-12-24: after typing the program below, lxa's editor shows cut-off duplicates of the last lines; 3.1 shows the text and the cursor. The trees are identical, `typed` differs by 199 pixels. The compiler's messages ("Compiling...", "Linking...", "Ready.") are damaged in the same way.

**Files:** Create `tests/scenarios/workflows/kickpascal-edit.yaml`, `tests/scenarios/workflows/data/hallo.p`, a probe under `tests/probes/`. Fix in `src/rom/` where the cause is.

- [ ] **Step 1: Write the scenario** (`coverage: workflow`): `launch`; `wait_window: {title: "KICK-PASCAL", timeout: 30000}`; `frames: 100`; `type: "\n"` (accepts the workspace size); `frames: 100`; type the program; `frames: 50`; `snapshot: typed`.

```pascal
program hallo;
begin
  writeln('hallo lxa')
end.
```

  The editor indents by itself, so typed leading spaces add up; on both sides `end.` appears indented. That is expected.
- [ ] **Step 2: Run** `python3 -m rdd run` and `report`. Expected: `typed` differs in pixels only.
- [ ] **Step 3: Find the root cause** with superpowers:systematic-debugging. Start with `trace: "graphics.library:Text,Move,ScrollRaster,RectFill,ClipBlit,BltBitMapRastPort"` and `rdd tracediff`, then check whether the text goes through console.device.
- [ ] **Step 4: Write a probe** that shows the cause without KickPascal, and capture its output on the reference. Expected on lxa: FAIL.
- [ ] **Step 5: Fix it**, for all programs.
- [ ] **Step 6: Verify.** Probe passes; `typed` is `identical`. If only a blinking cursor differs, use `when_pixel` on the cursor position, not a pixel budget. Full suite passes; re-promote goldens that print `tighten`.
- [ ] **Step 7: Promote** with `--phase 281` and commit, naming the cause.

### Task 6: KickPascal's full workflow

**Files:** Create `tests/scenarios/workflows/kickpascal-build.yaml`, `kickpascal-reload.yaml`, `kickpascal-refsource.yaml`, `data/fehler.p`. Fixes in `src/rom`, `src/lxa`, `sys` as found, each with its own test.

Facts from the probe: `Execute/Run          F9` (menu paths need the full label, spaces included) compiles, links, prints "Ready." and "Saving.", then opens KickPascal's own file requester (Path `KP:`, a File field, SAVE / `*.p` / CANCEL). Other menus: `Project/Load`, `Project/Save`, `Project/Save as`, `Project/Quit`, `Execute/Compile  Sft-F9`, `Execute/find Error`. While the requester is open, the reference refuses menu steps ("active window has no menus").

- [ ] **Step 1: Write `data/fehler.p`:** `hallo.p` with the closing parenthesis of `writeln` missing.
- [ ] **Step 2: Build the scenarios on the reference first** (`python3 -m rdd.backend_ref <yaml> <dir> --no-cache`), looking at each snapshot before adding the next step. Required snapshots and files:

| Scenario | Steps | Snapshots | Files |
|---|---|---|---|
| `kickpascal-build` | seed and load `fehler.p`, compile, find the error, correct it, run, save | `error`, `fixed`, `output`, `saved` | the source; the program with `hash_only: true` |
| `kickpascal-reload` | type `hallo.p`, save as, quit, `restart`, load, run | `saved`, `reloaded`, `output` | the source |
| `kickpascal-refsource` | seed the source the reference saved in `kickpascal-reload`, load, run | `loaded`, `output` | none |

  `output` must show `hallo lxa` written by the running program.
- [ ] **Step 3: Check repeatability.** Two `--no-cache` reference runs give the same files. For bytes that vary, add `ignore` with a reason.
- [ ] **Step 4: Run on both sides.** Each difference is one bug: find the cause, write a probe or GTest that fails, fix it, commit it separately. Subprocess gaps are fixed in `CreateProc`/`Execute`/`SystemTagList` generally, not for KickPascal.
- [ ] **Step 5: Verify.** All steps pass on lxa, `files_equal` is true everywhere, rating is Gold or better. Remaining pixel differences name an owning phase.
- [ ] **Step 6: Promote** (`--phase 281`), run the full suite, commit `KickPascal: compile, run, save, reload as on 3.1 (Phase 281)`

### Task 7: The user's evening in KickPascal

**Files:** Create `tools/rdd/play.py`, `tests/rdd/test_play.py`. Modify `tools/rdd/__main__.py`, `README.md`.

**Interfaces — Produces:** `python3 -m rdd play <App> [--reset] [--rtg]`; `play.command(manifest: dict, app_dir: str, lxa: str) -> list[str]`.

It copies the app once to `${XDG_DATA_HOME:-~/.local/share}/lxa/play/<dir>`, then starts `build/host/bin/lxa` interactively with the manifest's assigns (`--assign-add` for `SYSTEM_ASSIGNS`, `--assign` for the others) and the program's absolute host path. A later start reuses the copy. `--reset` renames the old copy to `<dir>.bak-<timestamp>`; it never deletes it.

- [ ] **Step 1: Write the failing tests:** `test_command_uses_assigns` (kickpascal2 yields `--assign KP2=<dir>/bin/KP2` and `--assign-add LIBS=<dir>/bin/KP2/libs`), `test_second_start_keeps_user_files`, `test_reset_keeps_a_backup`.
- [ ] **Step 2: Run** `python3 -m unittest discover -s tests/rdd -p 'test_play.py'`. Expected: FAIL.
- [ ] **Step 3: Implement**, run the tests (PASS), document the command in `README.md`, commit `rdd play: run a catalogued app interactively (Phase 281)`
- [ ] **Step 4: STOP and hand over to the user:** `cd tools && python3 -m rdd play kickpascal2`. Ask them to work in it and list whatever trips them up, including speed, keyboard and sound.
- [ ] **Step 5: Handle the list.** Each item becomes a scenario plus fix here, or a TODO in the phase that owns its cause. Repeat Step 4 until the user is satisfied.
- [ ] **Step 6: Close Phase 281**, bump the version, commit.

### Task 8: Install the DTP packages

**Files:** Create `apps/PageStream3.json`, `apps/ProfessionalPage4.json`, `tests/scenarios/apps/pagestream3.yaml`, `professionalpage4.yaml`. Installed files go to `../lxa-apps/PageStream3` and `../lxa-apps/ProfessionalPage4` and are not committed.

Sources in the user's own disk images (not part of this repository) (read only; copy images to a scratch directory first):
- `PageStream 3 v3.0i (1996-03)(Soft-Logik)(Disk 1..7 of 7)*.adf`. The disks hold LHA archives and an Installer script, which asks for AmigaOS 2.04, 4 MB and a hard drive. Fallback: `PageStream 2 v2.1`, three disks.
- `Professional Page v4.0a (1993)(Gold Disk)(Disk 1..4 of 4)[HD].adf`, then the `v4.1 Update` disk if it applies cleanly. Fallback: v3.0, three disks.

- [ ] **Step 1: Unpack** with `xdftool <image> unpack <dir>`, one directory per disk.
- [ ] **Step 2: Install on the reference** by running each package's own installer there; if it cannot be driven, unpack the archives by hand following its script. Record the method in the manifest's `notes`.
- [ ] **Step 3: Write the manifests** in the format of `apps/kickpascal2.json` and check them: `python3 tools/rdd/corpus.py --check`. Expected: exit 0.
- [ ] **Step 4: Write startup scenarios** and run both sides. Expected: the reference reaches its snapshot. If it does not, use the fallback version.
- [ ] **Step 5: Stop and tell the user** if a third-party library is missing. Otherwise promote (`--phase 282`) and commit.

### Task 9: Workflow scenarios, programming languages

**Files:** Create in `tests/scenarios/workflows/`:

| File | App | Must cover | Compared files |
|---|---|---|---|
| `cluster2.yaml` | `Cluster2` | type a module, save, compile, run, `restart`, reload | source; program `hash_only` |
| `aztecc.yaml` | `AztecC` | compile and link a seeded C program, run it, stdout and exit code | program `hash_only` |
| `oberon.yaml` | `Oberon` | edit in OEd, save, compile, link, run | source; program `hash_only` |
| `gfabasic.yaml` | `GFABasic` | type, run, save, `restart`, reload, run a bundled example | saved program |
| `amigabasic.yaml` | `AmigaBasic` | type, run, stop, save, `restart`, reload, run a bundled demo | saved program |

Source programs print one line; keep them in `data/`. A cross-check scenario `<app>-refsource.yaml` seeds the reference's saved file for Cluster, Oberon, GFA-BASIC and AmigaBASIC.

- [ ] **Step 1: Write each scenario on the reference first**, as in Task 6 Step 2, with `coverage: workflow`. If an app cannot finish on the reference, say so in the scenario's comment and choose steps it can finish.
- [ ] **Step 2: Check repeatability** as in Task 6 Step 3.
- [ ] **Step 3: Run all on lxa.** Expected: failures. Do not fix lxa here, except where a defect prevents writing the scenario itself.
- [ ] **Step 4: Commit** the scenarios. Do not promote them yet.

### Task 10: Workflow scenarios, writing and graphics

Same steps and rules as Task 9, with these files:

| File | App | Must cover | Compared files |
|---|---|---|---|
| `finalwriter.yaml` | `FinalWriter_D` | type, change font and style, save, `restart`, reload | document |
| `prowrite.yaml` | `ProWrite` | the same | document |
| `beckertext2.yaml` | `BTII` | type, format, save, `restart`, reload | document |
| `dpaint5.yaml` | `DPaintV` | choose a screen mode, draw, save an ILBM, clear, reload | picture |
| `pagestream3.yaml` | `PageStream3` | new page, text and graphic object, save, `restart`, reload | document |
| `professionalpage4.yaml` | `ProfessionalPage4` | new page, text box, save, `restart`, reload | document |

Each gets a `-refsource.yaml` cross-check. The name inside a scenario must be unique: use `workflow-<file>` for all of Tasks 9 and 10.

- [ ] **Steps 1-4** as in Task 9.

### Task 11: Triage the sweep

**Files:** Modify `tools/rdd/golden.py`, `tools/rdd/__main__.py`, `tests/rdd/test_golden.py`, `roadmap.md`, `apps/compat.yaml` (generated), `doc/sweeps/`, `doc/findings/`. Create goldens for all workflows.

- [ ] **Step 1: Run** all of `tests/scenarios/workflows/*.yaml` on both sides into one directory, then `rdd report`.
- [ ] **Step 2: Review** each differing scenario with the `compat-sweep` skill's parallel triage; findings go to `doc/findings/`.
- [ ] **Step 3: Cluster** with `rdd cluster`. For each cluster count the **workflows it blocks** (a step fails or a file differs), then those it only alters visually.
- [ ] **Step 4: Create phases** from 290 on, ordered by workflows blocked, ties to the smaller fix. Each names its cause, its scenarios and its gate. If an existing phase owns the cause (253, 254, 258, 270), move that phase to the matching place instead.
- [ ] **Step 5: Let `promote` accept incomplete lxa runs.** Today it raises when an lxa bundle is missing. Add `promote(..., disabled: dict | None = None)` and the options `--disabled PHASE --reason TEXT`: missing lxa bundles are then allowed and `golden.json` gets `"disabled": {"phase": N, "reason": TEXT}`. Tests in `test_golden.py`: `test_promote_disabled_without_lxa_bundle`, `test_promote_still_raises_without_disabled`.
- [ ] **Step 6: Promote** every scenario whose reference run is complete, with its owning phase; those that stop early on lxa with `--disabled`.
- [ ] **Step 7: Regenerate the ratings:** `python3 -m rdd compat`. Expected: twelve apps show `coverage: workflow`.
- [ ] **Step 8: Run the full suite** and `golden --lint`. Expected: zero failures, at most 120 s; shard or shorten scenarios if above.
- [ ] **Step 9: Close Phase 282**, bump the version, commit, and show the user the ordered list of phases. The next plan starts from it.
