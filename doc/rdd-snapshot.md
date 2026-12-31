# RDD snapshot formats

Version 1 (Phase 212). Both backends produce the **same raw artefacts**:

| Artefact | Reference (real AmigaOS 3.1) | lxa |
|---|---|---|
| Intuition tree | `lxaprobe DUMP_TREE file` | `lxa_dump_tree_json(path)` |
| Pen-index pixels | `lxaprobe SNAP file [WINDOW n]` | `lxa_capture_screen_indexed()` / `lxa_capture_window_indexed(n)` |
| `Text()` calls | `lxaprobe TEXT_START` / `TEXT_DUMP file` | `lxa_text_log_start()` / `lxa_text_log_dump()` |
| Library trace | `lxaprobe TRACE` / `TRACE_DUMP` | Phase 233 |
| Saved files | read from the `LXAREF:rddapp` copy | read from the private `RDDAPP:` copy |
| Program output | (redirected to `NIL:` — CLI output via `LXAREF:` files) | `lxa_get_output()` |

`tools/rdd/bundle.py` turns them into a **snapshot bundle**, the unit the
comparator (Phase 214) and the goldens (Phase 215) work with.

## Bundle (`lxa-bundle/1`)

A directory per snapshot:

| File | Content |
|---|---|
| `meta.json` | `{"schema":"lxa-bundle/1","backend":"lxa"\|"ref","scenario","snapshot","profile","look"(lxa),"window","screen":{width,height,depth},"files":[...]}` — JSON Schema `tools/rdd/schemas/meta.schema.json` |
| `screen.png` | 8-bit palette PNG; **pixel value = pen index** (palette for display only) |
| `palette.json` | `[[r,g,b], ...]` per pen, 8-bit components |
| `tree.json` | `lxa-tree/1` (below), keys sorted |
| `text.jsonl` | optional: one `{"text","x","y"}` per `Text()` call |
| `stdout.txt` | optional: program output |
| `trace.jsonl` | optional: library call trace |
| `unimplemented.json` | optional, lxa only: stub telemetry (Phase 203) |
| `files/<N>.bin` | optional: saved files, see "Saved files" |

`tools/rdd/bundle.py:validate_bundle()` checks a bundle (JSON Schema plus
file presence, image size and pen range).

## Saved files (`app_files`)

A `snapshot` step may name files the app saved:

```yaml
app: {manifest: kickpascal2, writable: true}
steps:
  - snapshot:
      name: saved
      files:                  # relative to the app directory
        - bin/KP2/hallo.p
        - {path: bin/KP2/hallo, hash_only: true}                          # compiled program
        - {path: doc.x, ignore: [{offset: 12, length: 4, why: "date"}]}   # why is required
        - {path: Old, is: gone}                                           # deleted or renamed
        - {path: New, is: drawer}                                         # a drawer was made
```

Paths name files inside the app directory of the private copy (so `files`
needs a manifest app with `writable: true`): no leading `/`, no `..`, no
device name. They are matched without regard to case. `meta.json` gets one
`app_files` record per file, in the order of the list:
`{"path","size","sha256","hash_only","ignore"}` or `{"path","missing":true}`,
with `is` `{"path","is","found"}` (`found`: `gone`, `drawer` or `file`).
Ignored ranges (clipped to the file) are zeroed before hashing and storing;
the size is always compared.

On the reference a file must be one the app really saved: the step fails if it
does not exist, or if its bytes (ignored ranges included) are identical to the
same path in the installed app directory ("<path> was not changed by the
app"). On lxa a missing file is recorded as missing and is a difference.

Without `hash_only` the masked content is stored as `files/<index>.bin`, and
a promoted golden keeps it (where: see "Where a golden's bundles are"). **Programs an app compiled
must never end up in the repository**: give them `hash_only: true`, which
stores size and hash only. The same applies to any other file that must not
be redistributed. Writing a snapshot drops the content of an earlier one, and
bundle validation and `promote` reject content that no record allows.

`compare.json` has `files` (`[{"path","kind":"missing"|"left"|"size"|"content",
"lxa","ref","first_offset"}]`, `lxa`/`ref` = `{"size","sha256"}` of the masked
content or `null` for no file; `first_offset` is `null` for missing and
`hash_only` files) and `files_equal`.

A golden records accepted differences per file, like tree differences:
`known_file_diffs: [{"path","kind","lxa","phase"}]`. A difference that is not
listed with the same path, kind and `lxa` value fails; a listed one that is
gone prints `tighten`.

Some bundle pairs cannot be compared: different paths, `ignore` or
`hash_only` (re-promote the golden), or a reference record marked missing. The
golden check fails, and `rdd report` gives the snapshot an `error` (below).
A step that refuses one file writes nothing for the others.
Bundles without `app_files` have no saved files.

## Where a golden's bundles are

`tests/golden/<app>/<scenario>/` has `scenario.yaml` and `golden.json` of every
golden. The bundles, `ref/<snapshot>/`, stand beside them for lxa's own
programs and for freely licensed ones, but without their pictures. **Pictures,
which show the fonts and gadgets of AmigaOS, and all captures of programs that
are not freely licensed are kept outside of the repository**, in
`<app>/<scenario>/ref/` of the directory `lxa-private-goldens` beside the main
checkout (a git worktree finds the same one) or of `LXA_PRIVATE_GOLDENS` (a
relative path counts from the main checkout, not from the current directory).
`tools/rdd/captures.py` has the rule (`keeps_outside`, from the app's manifest,
see `apps/README.md`; a scenario with `wb31: true` runs a Workbench 3.1 program
and counts as not free, whatever starts it) and the lookups (`ref_dir`,
`pictures_dir`).

`golden.json` has `ref_sha256`, a SHA-256 over the names and contents of all
files in `ref/` but the pictures (`sha256sum` lines in the order of the names),
and `pictures_sha256`, the same over the pictures; without the latter the golden
has none. Other captures or pictures fail the golden and `golden_lint`.

lxa's pixels can equal those pictures only with the look of AmigaOS 3.1:
`look/original.look` in the same directory (`captures.original_look`,
[look.md](look.md)). lxa runs a golden with it, and `meta.json` of its bundles has
`"look": "original"`, else `"own"`; that is what lxa really used
(`lxa_get_look()`). An original look that is there but that lxa cannot use, or
that leaves something out, fails the run, so nothing is compared or promoted.
The test suite passes without all that:

- without the pictures or the look a golden runs with lxa's own look, and its
  trees, colors, texts and files are compared; the line of the result says that
  the pictures were not. What shows the look itself in the lines of the output is
  left out (`prints_look` in the scenario). A scenario with a `by_colour` snapshot
  (`ProTracker4.1/workflow-protracker41`) compares no color then, because only
  those that a picture shows count there; its line says that, too;
- a probe that prints what glyphs or images look like (`rdd: original look` in its
  source) runs with lxa's own look without that of 3.1, and all its output is
  compared but the parts that the source names (the whole one is
  `probes/<dir>/<name>.ref.out` in the outside directory, the one here has stars;
  `suite-ref --capture-ref` writes both, `suite-ref --lint` checks both): `rdd: the look is in <regular
  expression>`, and with ` under <another>` only below a heading (the last line
  before it that does not begin with a space) in which that one is found. A star
  stands for what is found, or for the group `look` of it, and for every character
  if that is the whole line. So a line too many or too few still fails. A line
  `PART <probe>` gives the numbers of the lines that this concerns;
- a golden whose other captures are outside and not there is skipped (exit 77).

`golden_lint` says how many there are of both. A bundle of lxa's own look is never
compared with a picture (an `error` in `rdd report`), nor promoted.

`golden_lint` fails when

- pictures or captures that belong outside are inside `tests/golden`, or one of the
  outside pictures is anywhere in the repository;
- the outside directory has captures, but not those of every golden, or not the
  original look, or one that lxa cannot use, or some captures without a golden (an
  empty or missing directory is fine). The outside directory serves all branches, so captures whose golden is on another branch
  are reported, too: do not remove those;
- git does not track a file of a `ref/`, in either repository: the golden would
  pass here and fail in every clone. `.gitignore` hides names such as `*.out`,
  so use `git add -f`. Without a git repository (an unpacked archive) this is
  not checked;
- a `.promote-*` directory is left over from an interrupted `promote`. It may be
  the only copy of the old captures: compare, move back what is missing, then
  delete it by hand. `promote` refuses until then.

The outside directory has the only copy of its captures, so `promote` writes
there only if it is a git repository of its own and nothing in this golden's
`ref/` is uncommitted (ignored files count, too). Afterwards it says that a
commit is due, and names files that git ignores. It creates no repository. The
first time: `git init ../lxa-private-goldens` (no remote), or clone an existing
one there.

## Hidden areas

`snapshot: {name: x, hide: [{xy: [576, 11], size: [64, 16], why: "clock"}]}`
sets an area of the captured picture to pen 0 on both sides before the bundle
is written. It is for what differs between two runs of the reference itself
(clocks, free memory), never for a difference between lxa and the reference;
`why` is mandatory. The position counts from the snapshot's corner, so with
`window` from the window's; `hide` with `screen: false` is refused.

`meta.json` keeps the list as `hide`, `compare.json` too, and `report.html`
names every area that was not compared (`hidden_pixels` in
`compare-summary.json`). Bundles with different areas cannot be compared: the
golden check fails, the report gives an `error`.

`snapshot: {name: x, ignore_tick: "why"}` does the same for one window flag,
`WFLG_WINDOWTICKED`: set while an IntuiTick is on its way to the program. It is
compared in every other snapshot. `why` goes into `meta.json`, `compare.json`
and `report.html` as `ignore_tick`; a bundle with and one without it cannot be
compared.

`snapshot: {name: x, by_colour: "why"}` compares the colours of the pixels and
not their pens, for a program whose pens depend on time, e.g. on the speed of the
CPU. `BY_COLOUR` in `tools/rdd/golden.py` lists the scenarios that may have it. It is recorded like `ignore_tick`, and
`apps/compat.yaml` names these snapshots.

The colours of the pens are compared in all other snapshots: `palette` in
`compare.json` (`[{"pen","lxa","ref","shown"}]`; `pen` is `null` when the palettes
have different lengths, `lxa` and `ref` then are these). All pens of the screen
count, not only those in the picture, which is one moment and often one window: a
wrong pen is used elsewhere or later. Only in a scenario with a `by_colour`
snapshot pens that no pixel has are left out, because what they hold depends on how
fast the CPU is (`counted_palette()` in `compare.py` has the measurement). A golden records accepted differences as
`known_palette_diffs: [{"pen","lxa","ref","phase"}]`: one that is not listed with
the same pen and `lxa` colour fails, a listed one that is gone prints `tighten`.
A wrong colour that a pixel has gives the verdict `colours` when nothing else
differs, and no platinum rating. A picture on one side only cannot be compared.

`when_pixel: {xy: [2, 18], pen: 1}` takes the picture while the front screen
has that pen at that position, e.g. while a cursor is on. It counts from the
screen's corner, also with `window`, and must then lie inside the window.

## What is started

`app` names the program and how it runs:

- `program: Bin/make` (manifest apps only) starts this program of the
  application instead of the manifest's `executable`; the path is relative to
  the app directory. Assigns, seeds and the private copy stay the manifest's.
- `fast: false` runs it without fast memory, for programs that are not 32 bit
  clean (AmigaBASIC). On the reference Workbench 3.1's `System/NoFastMem`
  starts before the program and holds the memory until the scenario ends, also
  over a restart; on lxa the test program `Tests/Dos/NoFastMem` starts the
  program with chip memory only.

## Restart and seeded files

A workflow saves a file, quits the program and reloads the file:

```yaml
app:
  manifest: kickpascal2
  writable: true
  seed: {"bin/KP2/hallo.p": "tests/scenarios/workflows/data/hallo.p"}   # app path: repository file
steps:
  - launch
  - restart            # or {timeout: ms}, default 5000
```

`seed` copies repository files into the private copy before the launch, on
both sides; it needs `writable: true`. App paths follow the rules of `files`,
are matched without regard to case, and missing directories are created; a
symbolic link on the way is refused. Sources are relative to the repository
and must stay inside it. Their content is part of the reference cache key.
For a seeded path "was not changed by the app" (above) compares with the seed,
so an app that never saved over its seed is refused.

`restart` ends the program as `quit` does if it still runs, and fails with
`program did not exit` if it survives. It then launches it again with the same
files, assigns and arguments. lxa starts a new emulator, but the app
directory, `SYS:` (`S:`, `LIBS:`, `ENVARC:`, ...) and `RAM:` (`T:`, `ENV:`)
stay and the clock goes on (on lxa from the last whole second), as on the
reference. Only the reference also keeps
what is in memory: assigns the program made, resident tasks, open screens, the
clipboard. `quit` closes a window on both sides, but only the reference's
agent also sends CTRL-C: a scenario whose program needs that has to quit it
itself (a menu, a key) before `restart`. `restart` checks the launched process
only: a program that detaches is discarded with the emulator on lxa, but its
other tasks stay alive beside the second launch on the reference.

After a restart `wait_output` sees the new run only, while `stdout.txt` holds
the output of all runs in order; the exit status is that of the last run.
`text.jsonl` holds the last run's `Text()` calls. `trace.jsonl` holds all
runs, separated by a `{"restart": true}` line, at which `tracediff` forgets
calls that never returned.

## Comparing a run

`rdd report` compares every snapshot either backend took. One that cannot be
compared (a backend has no bundle of it, a bundle without `meta.json` or
without a file it names, or the cases under "Saved files") gets the verdict
`error` with a message, which no consumer treats as equal; the other
snapshots and scenarios are reported as usual.

Results of an earlier run are never reported as current: before any backend
starts, `rdd run` empties each `<out>/<scenario>/<backend>/` it is about to
fill and drops the scenario's `compare.json` and composites and the run's
summary and clusters; `rdd report` removes the `compare.json` and composite of
every snapshot before comparing. Other files under `compare/`
(`findings.yaml`) stay. `rdd golden --keep DIR` removes `result.json` and the
golden's snapshots from `DIR` first.

### What rdd deletes

Every recursive delete of run output (`rdd/rundir.py`) needs proof that the
directory is rdd's own: the marker file `.rdd-output`, written when a run
creates `<out>/<scenario>/<backend>/` or the `--keep` directory. A missing or
empty directory is always fine. rdd stops with a message (exit 2 for `run`,
`loop`, `compat` and `sweep`; a FAIL for `golden --keep`) and changes nothing
when a directory has content but no marker, lies inside `tests/golden` or the directory of the private captures, or is
reached through a symbolic link below `--out`. Output directories made before
the marker existed are refused too: remove them or choose another `--out`.
Scenario and snapshot names must be single path components. The marker is not
part of bundles, goldens or the reference cache.

## Raw pixels (`LXASNAP1`)

```
LXASNAP1 <width> <height> <depth> <ncolors>\n
<ncolors x 3 bytes RGB, 8 bit>
<width x height bytes, pen index per pixel, row-major>
```

The reference reads pixels with `ReadPixel()` from the screen RastPort and
the palette with `GetRGB32()`; lxa reads the screen BitMap planes and its
display palette. Snapshots and pointer coordinates refer to the **front
screen** (`IntuitionBase->FirstScreen`). `WINDOW n` (n-th window of the front
screen's `FirstWindow` chain) crops the window rectangle out of the screen. Pen
indices make the comparison independent of colour depth and RGB rounding;
the palette is compared separately.

## Text log (`text.jsonl`)

One `{"text","x","y"}` per `Text()` call (`x`, `y` = RastPort pen position,
layer-relative). The reference hooks `Text()` with `SetFunction`, so it sees
only calls made through the graphics.library vector (application code and
libraries calling through `GfxBase`); ROM-internal calls (e.g. Intuition
drawing gadget labels) bypass it. It leaves out what a process with the name
`Workbench` draws: that is the desktop, and its texts (free memory, names of
disks) are those of the moment. lxa sees every call. Compare in the
direction "strings the reference drew that lxa did not" (`missing_in_lxa`).

## Intuition tree (`lxa-tree/1`)

JSON Schema: `tools/rdd/schemas/tree.schema.json`. All values are the raw
NDK structure fields (no normalisation — the comparator decides what to
ignore):

- `screens[]`: `title`, `default_title`, `left`, `top`, `width`, `height`,
  `depth`, `display_id` (`ColorMap->VPModeID`), `flags`, `bar_height`,
  `bar_vborder`, `bar_hborder`, `menu_vborder`, `menu_hborder`,
  `wbor` (`[left, top, right, bottom]`), `font`, `windows[]`.
- `windows[]`: `title`, `screen_title`, `app` (opened by the program under
  test; always `true` on lxa), geometry, `min_*`/`max_*`, `flags`, `idcmp`,
  `border` (`[left, top, right, bottom]`), `detail_pen`, `block_pen`, `font`
  (`RPort->Font`), `gadgets[]`, `menus[]`.
- `gadgets[]` (the `FirstGadget` chain, system gadgets included):
  `id`, `type`, `flags`, `activation`, `left`, `top`, `width`, `height`
  (raw, i.e. relative values for `GFLG_REL*` gadgets), `text[]`
  (IntuiText chain when the label is an IntuiText).
- `menus[]`: `title`, geometry, `flags`, `items[]`; `items[]`: geometry,
  `flags`, `mutualexclude`, `command` (COMMSEQ key or 0), `text`
  (IntuiText label or `null` for image items), `sub[]`.
- `font`: `{name, ysize, xsize, baseline}` or `null`.

Strings are UTF-8 (converted from Latin-1).

## Versioning

Any incompatible change bumps the version (`lxa-tree/2`, `LXASNAP2`,
`lxa-bundle/2`) in the agent, `lxa_rdd.c`, the schemas and this document in
the same commit. Every bundle of a golden records the version in its
`meta.json`.
