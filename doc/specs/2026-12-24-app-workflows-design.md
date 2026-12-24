# App Workflows: from "opens correctly" to "usable for an evening"

Status: approved (2026-12-24)

## Intent

lxa's long-term aim is to turn any Linux-capable computer into a large, free
Amiga for making things: programming, DTP, word processing, painting. This
project is the first step. It makes the applications the user cares about
usable, not merely startable.

The user's own goal is to enjoy these programs again. The test for the pilot
is therefore plain: **the user can spend an evening in KickPascal without
hitting a wall.**

Why now: 27 of 36 catalogued apps are rated Gold or better, but every rating
comes from one `startup` snapshot (`apps/compat.yaml`). No scenario in the set
below compiles, runs, saves or reloads anything.

## Goals

1. Every app in the set has at least one workflow scenario that runs unchanged
   on lxa and on the AmigaOS 3.1 reference.
2. KickPascal's full workflow is finished first, as the pilot.
3. Failures found in the other apps set the order of the remaining M5 work.
4. Ratings say what they were measured on: startup only, or a workflow.
5. `roadmap.md` reflects the new order.

## Non-goals

- Printing, sound, and games.
- FreeAction, AQB, JIT, the bootable system, and a web browser. They are later,
  separate projects. A browser, if ever, is a native Amiga application.
- Pixel-perfect output for every step. Known differences keep their owner phase.

## Anti-goals

- Workarounds in lxa for one named app.
- Expected results written by hand or taken from lxa. They come from the
  reference (AGENTS.md section 1a).
- Implementing or stubbing third-party libraries. If one is missing, stop and
  tell the user.

## The set and its workflows

Exact clicks, source texts and documents are left to the builder. Each workflow
starts from a clean private copy of the app.

| App (manifest) | Workflow |
|---|---|
| KickPascal 2 (`kickpascal2`), **pilot** | type a program, compile, fix a deliberate error, run, see output, save, quit, restart, reload, run again |
| Cluster 2 (`Cluster2`) | edit in its own editor, save, compile, run, reload |
| Aztec C (`AztecC`) | command line: compile and link a C program, run it, check output and exit code |
| Oberon (`Oberon`) | edit in OEd, save, compile, link, run |
| GFA-BASIC (`GFABasic`) | type, run, save, reload, run a bundled example |
| AmigaBASIC (`AmigaBasic`) | type, run, stop, save, reload, run a bundled demo |
| Final Writer (`FinalWriter_D`) | type, change font and style, save, reload |
| ProWrite (`ProWrite`) | type, change font and style, save, reload |
| BeckerText II (`BTII`) | type, format, save, reload |
| Deluxe Paint V (`DPaintV`) | choose a screen mode, draw, save an ILBM, clear, reload |
| PageStream 3.0i (new) | create a page, add a text and a graphic object, save, reload |
| Professional Page 4 (new) | create a page, add a text box, save, reload |

The two DTP packages come from the user's collection,
`/mnt/dagobert-home/media/sys/amiga/apps`. PageStream 3 v3.0i
(1996-03) is a complete seven-disk set there; fall back to v2.1 (three disks) if
it does not run on the reference. The v3.2 sets are French and marked as cracked. Professional Page v4.0a is a complete four-disk set, with a
v4.1 update disk; use it, falling back to v3.0 (three disks) if it does not run
on the reference. Like all apps, the installed files live in
`../lxa-apps` and are never committed; only the `apps/*.json` manifests are.
Install on the reference machine, or extract the disks if no installer is needed.

If an app cannot complete its workflow on the reference either, record that and
choose a workflow it can complete there.

## Approaches considered

- **A. App by app.** Finish each before starting the next. Early enjoyment, but
  risks polishing one app's quirks before problems that several share.
- **B. Libraries first.** Finish requesters, datatypes and AmigaGuide, then test
  apps. Tidy, but guesses at what matters and delays usable apps.
- **C. Pilot, then sweep. Chosen by the user.** KickPascal end to end, then
  script all the others and let shared failures order the work. It follows the
  project's "breadth before depth" rule and proves the method on the app the
  user knows best. The cost: the second app is finished later than under A.

## How it works

### 1. Harness additions (`tools/rdd`)

The scenario language already has typing, clicks, menus, waits and private
writable app copies (`writable: true`). It compares trees, pixels and stdout.
Two things are missing:

- **Saved files.** A step that collects named files from the private copy on
  both sides and compares them. Default is byte equality. Where a format embeds
  dates, paths or uninitialised bytes, the scenario names the bytes or fields to
  ignore and says why; two reference runs establish what varies. File
  differences count in goldens and ratings the way stdout differences do.
- **Restart.** Quit the app and launch it again within one scenario, keeping the
  files, so that reload is tested in a fresh process.

The reload check is always the app opening its own saved file. In addition, each
file format gets one cross-check: a file saved on the reference opens on lxa.

### 2. Pilot: KickPascal

Run the workflow on both sides, then fix lxa until it matches. Compile and run
need real subprocess behaviour, so the part of Phase 270 that KickPascal uses is
done here. The rest of 270 follows what the sweep finds.

Before the sweep, the user tries KickPascal by hand in interactive lxa. Anything
they trip over is reproduced as a scenario and fixed, or gets an owner phase.

### 3. Sweep

Write the other eleven scenarios, run them all, and cluster the failures by root
cause using the existing `compat-sweep` method. No fixing during this step,
except where a defect blocks writing the scenario itself.

### 4. Fix by frequency

Clusters become numbered phases, ordered by how many workflows each one blocks,
ties going to the smaller fix. Expected early candidates are file and font
requesters (258), datatypes (253), AmigaGuide (254) and subprocesses (270); the
sweep decides.

### 5. Ratings

`rdd compat` records the coverage of each rating (`startup` or `workflow`) and
shows it in the report. The rating scale is unchanged. An app's rating is the
worst of its scenarios, so some apps may drop at first; that is intended. The
1.0 criterion changes only in its app count: 25 apps Gold or better, including
all twelve here on workflow coverage. Its other two conditions (goldens behind
every rating, no stubbed system-library function that a corpus app calls) stay.

### 6. Roadmap changes

- Add the workflow work as a milestone ahead of the rest of M5.
- Bring 253, 254 and 258 ahead of the remaining parts of 255 and 256.
- Split 255 and 256 into phases with one root cause each; single-program Fish
  disk cases go last.
- Move 270 forward into this milestone: compile-and-run apps need it. Schedule
  276 (debugger) directly after the milestone, with the cheap speed wins; it is
  not part of this project. State the exception to the priority order in the
  policy.
- Record the later order after that: FreeAction, AQB, JIT, bootable system.
- Refresh the outdated scoreboard rows.

## Constraints

- All rules in `AGENTS.md` apply, including zero failing tests per phase,
  goldens only from the reference, and non-decreasing coverage.
- Workflow goldens run on the deterministic clock and must be repeatable.
- The full test suite stays within the roadmap's 120 s target; long scenarios
  are split or sharded.
- App binaries and disk images are never committed.

## Done when

1. The user has spent an evening in KickPascal and is satisfied.
2. All twelve apps complete their workflow on lxa, with reference goldens
   checked in and saved files matching.
3. No app in the set is below Gold on workflow coverage. If one is, the user has
   accepted the named reason.
4. The roadmap and ratings are updated.

## Left to the builder

Step names and syntax, phase numbers, scenario texts, the file-comparison
implementation, and how scenarios are split.
