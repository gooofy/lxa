---
name: rdd-reference
description: Operate the real AmigaOS 3.1 reference machine (FS-UAE + lxaprobe agent) and the twin runner - write scenarios, run them on lxa and the reference, promote reference goldens. Use whenever an expected value is needed (AGENTS.md §1a rule 1).
---

# rdd-reference — the AmigaOS 3.1 oracle

AGENTS.md §1a: real AmigaOS 3.1 settles *what* happens. Never hand-write an
expected value that the reference can produce. Details of the machine:
`tools/refsys/README.md`; bundle format: `doc/rdd-snapshot.md`.

## 1. Prerequisites (user-supplied, never committed)

- Kickstart 3.1 r40.70 + Workbench 3.1 ADFs in `LXA_REF_OS_DIR`, Picasso96 for
  `profile: rtg` in `LXA_REF_P96_DIR`: from the environment or
  `tools/refsys/local.conf` (`tools/refsys/README.md`).
- `fs-uae`, `Xvfb`, Python 3 with PyYAML and Pillow.
- Check: `ctest --test-dir build -R refsys_selftest` passes (skips, exit 77,
  when the media are missing — then STOP and tell the user; do not invent
  reference values).

Clean-room: the media are only *run*. Never read AmigaOS source or
Kickstart disassembly.

## 2. Manual probing

```bash
tools/refsys/build_refsys.sh --profile aga      # idempotent
tools/refsys/refctl boot --id 0
tools/refsys/refctl cmd --id 0 "RUN SYS:Utilities/Clock" "WAIT_WINDOW Clock" \
    "WAIT_IDLE" "DUMP_TREE tree.json" "SNAP screen.snap" "QUIT"
ls ~/.cache/lxa/refsys/inst/0/exchange/          # LXAREF: = this directory
tools/refsys/refctl stop --id 0
```

Instance N: Xvfb `:N+100`, serial `tcp://127.0.0.1:47100+N`. IDs 0–19 are
for manual work, 20–39 belong to the twin runner pool. Never `pkill -f`
(it matches your own shell); use `refctl stop`.

Agent commands (`tools/refsys/agent/lxaprobe.c` header): PING, RUN, ASSIGN,
DELAY, WAIT_WINDOW (`*` = any window of the program), WAIT_PIXEL (pen at a
point for n frames, optionally SNAP at once - blinking cursors), WAIT_IDLE, DUMP_TREE, SNAP, MOVE/CLICK/PRESS/RELEASE,
KEY, TYPE, MENU, TEXT_START/DUMP/STOP, TRACE/TRACE_DUMP/TRACE_STOP, MODES,
QUIT, SETCLOCK, BYE.

## 3. Scenarios and the twin runner

A scenario (`tests/scenarios/*.yaml`, DSL in `tools/rdd/scenario.py`) runs
unchanged on both backends:

```yaml
name: gadtoolsgadgets
app: {sample: GadToolsGadgets}         # or {manifest: DPaintV} -> apps/DPaintV.json
steps:
  - launch
  - wait_window: "GadTools Gadget Demo"
  - wait_idle
  - snapshot: {name: startup, window: "GadTools Gadget Demo"}
  - quit
```

```bash
cd tools
python3 -m rdd run ../tests/scenarios/x.yaml --out ../build/rdd   # both backends, -j 8
python3 -m rdd report ../build/rdd                                # compare + composites
```

- lxa runs are deterministic (virtual clock, epoch 2024-01-01); the
  reference clock is set to the same epoch by `SETCLOCK`.
- `click: {xy: [x, y], qualifier: 1, double: true}`: a click with a key held down
  (IEQUALIFIER_* bits 0-7: Shift, Ctrl, Alt, Amiga) and a double click; two
  `click` steps are too far apart for that.
- Reference runs are cached in `~/.cache/lxa/rdd/ref/` keyed by scenario,
  the app's files (name, size, time), refsys checksum and agent source; `--no-cache` forces a
  re-run (e.g. after a reference looked wrong).
- Apps come from `apps/<App>.json` + `../lxa-apps` (`LXA_APPS`), mounted as
  `APPS:` on both sides.
- `wb31: true` assigns `WB31:` to the Workbench 3.1 partition on both sides
  (lxa: `~/.cache/lxa/refsys/SYS-<profile>`), for driving WB 3.1 tools such as
  `WB31:Tools/Commodities/Exchange` from a sample (`exchange-gate.yaml`).
- `key: {rawkey: 0x45, hold: 5}` presses the key on the machine's own keyboard
  (reference: `xdotool` on FS-UAE's display). Needed for programs that read
  CIA-A; the agent's `KEY` and `TYPE` write events to input.device and never
  touch the hardware.
- `click: {xy: [x, y], hold: 10, button: R}` presses the button of the machine's
  own mouse in the same way, for programs that read `$BFE001` or `$DFF016`; the
  agent places the pointer. Only a scenario that uses it gets a mouse in port 0.
- `app: {priority: 0}`: priority of the program, on both sides. The default is 5,
  the agent's, as programs always ran here; one that polls without waiting then
  starves its own processes, and on the reference the agent. 0 is what a program
  has that the user starts.
- `reference: {warp: false, why: "..."}` runs the reference in real time
  (`refctl boot --no-warp`). As fast as the host can, a frame is over long before
  the emulated CPU has done a frame's work; that does not matter to a program that
  waits, but one that polls the hardware leaves nothing for its other processes
  and the agent, and the guest looks hung (ProTracker 4.1: no picture in 1500
  frames, in real time after 100).
- `reference: {cpu: "68030", why: "..."}` gives the reference a 68030 with a 68882
  (`refctl boot --cpu`): 3.1's mathieeesingbas.library multiplies and divides with
  instructions that its 68040.library does not know, so a program that uses it,
  such as a C compiler that reads `1.0f`, fails on the canonical machine.
- `type` types a key every 5 frames, held for 2, on both sides (a fast typist);
  `type: {text: ..., burst: "why"}` is as fast as the program allows, on lxa only.

## 4. Goldens

```bash
python3 -m rdd promote ../tests/scenarios/x.yaml --phase N   # owner of today's divergence
python3 -m rdd golden --all --build ../build                 # = ctest -L golden
```

Promote only after reviewing the comparison (`rdd-review` skill). A golden
records the reference bundle plus a ratchet of the current lxa divergence;
after a fix, `golden` prints `tighten` — re-promote so the gain is locked in.
The colours of all the screen's pens are compared, too (`known_palette_diffs`,
`doc/rdd-snapshot.md`).
Never edit a golden's reference bundle (rule 4).

The pictures of all goldens, which show AmigaOS' fonts and gadgets, and all
captures of programs that are not freely licensed (also of Workbench 3.1
programs: every scenario with `wb31: true`) are kept outside of the
repository, in `../lxa-private-goldens` (`LXA_PRIVATE_GOLDENS`), a local git
repository without a remote. `promote` puts them there and says so: commit
them there (`git add -f`) together with the change of `golden.json` here, and
before you promote the same golden again: `promote` refuses to replace
uncommitted captures. For a new place `git init` it first. A golden whose
captures are missing is skipped, one whose pictures are missing is compared
without them; "are not those golden.json was made with" means that one of the
two repositories is older than the other. Never copy such captures into this
repository, also not into `doc/` or a test (`golden_lint` finds pictures below
`tests/golden` and unchanged copies elsewhere, no edited ones).

lxa's pixels equal the reference's only with the look of 3.1. `rdd run` takes
it from `look/original.look` there; without the file lxa has its own look, the
report gives `error` for each picture and `promote` refuses. `meta.json` says
which one it was (`look`).

- A probe whose output shows what glyphs or images look like (rows of pixels,
  hashes, numbers of pixels of a text) gets `rdd: original look (prints ...)` in
  the comment at its top: it runs with that look. Below it, `rdd: the look is in
  <regular expression>` (with ` under <heading>`, several lines) names what is left
  out of the comparison without that look: as little as possible.
  `suite-ref --capture-ref` writes the whole output into the private captures
  (`probes/<dir>/<name>.ref.out`: commit it there) and one with stars here.
  Better, if the question allows it: print places and sizes.
- `prints_look: {lines: "(?<=^matrix ).*", why: "..."}` in a scenario names what in
  the program's output shows it; that is compared only with the pictures.
- Try both with `LXA_TEST_LOOK=tests/look/other.look` (AGENTS.md §1a rule 4).

## 5. Relay traces

Add `- trace: "lib:Func,Func;lib:*"` before `launch` in a scenario; both
backends write `trace.jsonl` next to the bundles. `python3 -m rdd tracediff
<run>/<scenario>` aligns the application's top-level calls and reports the
first divergence (AGENTS.md §6.25). Use it before guessing at a cause.

## 6. Troubleshooting

- `ERR timeout` from WAIT_WINDOW: check the title (exact prefix match) and
  that the program exists on the reference (`LXAREF:bin/` for samples).
- Reference screenshot for a human: `refctl shot --id N --out x.png`.
- Agent changes need `build_refsys.sh` (it rebuilds `C:lxaprobe`) and
  invalidate the reference cache automatically.
