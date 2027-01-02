# Reference system (RDD oracle)

Headless AmigaOS 3.1 machines that settle *what* real AmigaOS does
(AGENTS.md §1a). See roadmap "Canonical Reference Configuration".

| File | Purpose |
|---|---|
| `build_refsys.sh` | Builds a fresh Workbench 3.1 HD system from the user's original ADFs into `~/.cache/lxa/refsys/SYS-<profile>` (idempotent, content checksum in `.refsys-checksum`). |
| `Startup-Sequence` | HD startup with the `LXAREF:` hook: starts `C:lxaprobe` (Phase 211) or echoes `LXAREF-READY` to `SER:`. |
| `install_p96.py` | `rtg` profile: installs Picasso96 2.x and the `uaegfx` monitor (tooltype `BOARDTYPE=uaegfx`). |
| `lxa-ref.fs-uae.in` | FS-UAE template: A4000/040 + FPU, AGA, 2 MB chip, 16 MB Z3, KS 3.1 40.70, warp mode, no sound, serial on TCP. |
| `refctl` | Boots, pings, screenshots and stops instances. |
| `refproc.py` | Finds and ends the processes of an instance; `stop` returns when none of them is left. |

## Quick start

```bash
tools/refsys/build_refsys.sh --profile aga     # ~1 s
tools/refsys/refctl boot --id 0                # ~1.6 s to Workbench (warp)
tools/refsys/refctl ping --id 0
tools/refsys/refctl shot --id 0 --out /tmp/ref.png
tools/refsys/refctl stop --id 0                # or: stop --all
```

## Instances

Instance *N* gets Xvfb display `:N+100`, serial `tcp://127.0.0.1:47100+N`
and the state directory `~/.cache/lxa/refsys/inst/N/`:

- `SYS/` — a fresh copy of `SYS-<profile>` made at every boot, so guest
  writes never leak between runs;
- `exchange/` — mounted as `LXAREF:` (bulk data from `lxaprobe`);
- `logs/`, `shots/`, `base/` — FS-UAE state.

`APPS:` is `../lxa-apps`, mounted read-only, so app manifests resolve
identically on both backends. Processes are tracked by PID in
`state.json`; never use `pkill -f` (it also matches the calling shell).

Measured on the development machine (56 cores): boot to Workbench 1.6 s;
8 instances in parallel 2–3 s each. Savestates are not needed at this boot
speed (and conflict with directory-backed drives).

## Profiles

- `aga` — Workbench on PAL Hires 640×256, 4 colours, topaz 8, default prefs.
- `rtg` — adds Picasso96 2.0 (from the user's AmigaOS 3.9 media,
  `LXA_REF_P96_DIR`) with FS-UAE's `uaegfx` board (4 MB); Workbench runs on
  `UAE: 800x600 8bit` (`0x50041000`) via `ENVARC:Sys/screenmode.prefs`.

## Guest agent (`agent/lxaprobe.c`)

Started by the Startup-Sequence when `LXAREF:` is mounted; built by
`build_refsys.sh`. One command per line on the serial port, replies end with
`OK` or `ERR <reason>`; bulk output goes to files in `LXAREF:` (the
instance's `exchange/` directory). Drive it with `refctl cmd`:

```bash
tools/refsys/refctl cmd --id 0 "SETCLOCK 1704067200" "RUN SYS:Utilities/Clock" \
    "WAIT_WINDOW Clock" "WAIT_IDLE" "DUMP_TREE tree.json" "SNAP screen.snap" "QUIT"
```

Commands: `PING`, `RUN`, `WAIT_WINDOW` (`*`: any window of the program),
`WAIT_PIXEL` (until a pen shows at a point, optionally `SNAP` at once), `WAIT_IDLE`, `DUMP_TREE` (schema
`lxa-tree/1`), `SNAP` (`LXASNAP1` pen indices + palette), `MOVE`/`CLICK` (with qualifier and count)/
`PRESS`/`RELEASE`/`KEY`/`TYPE`/`MENU` (input.device), `TEXT_START`/
`TEXT_DUMP`/`TEXT_STOP` (Text() hook), `TRACE`/`TRACE_DUMP`/`TRACE_STOP`
(SetFunction relay logging arguments and return values), `MODES`, `QUIT`
(reports surviving tasks and the flushed `AvailMem` delta), `SETCLOCK`,
`BYE`. See the header of `lxaprobe.c` for the syntax.

The agent keeps `serial.device` unit 0 open, so `Open("SER:")` fails while it
runs. A probe with `rdd: before the agent` in its source runs in the
Startup-Sequence before the agent starts (`suite-ref`, alone in its machine).

A machine that hangs while it boots is started again once: `logs/fs-uae.*.hung`
are the logs of the first, `restarts` in `state.json` says so, and the runners
print it.

Timing: the reference runs much faster than real time, and a `Delay(1)`
takes up to two ticks on AmigaOS 3.1 (probe `dos/delayticks`), so
`WAIT_EXIT 6000` lets a program run about 12 emulated seconds and every
host round trip between two commands lets an unknown amount of emulated
time pass. Whatever must happen at a precise moment (a blinking cursor's
snapshot) belongs into one agent command (`WAIT_PIXEL ... SNAP`).

`tools/refsys/selftest.py` (ctest `refsys_selftest`, label `refsys`) runs
the Clock scenario end to end; it is skipped without the user's media.

## Media (user-supplied, never committed)

- Kickstart 3.1 r40.70 (A4000) and the six Workbench 3.1 (40.42) ADFs in
  one directory, `LXA_REF_OS_DIR` (`LXA_REF_KICKSTART` for a Kickstart that is
  elsewhere). `refctl boot` refuses to start without the Kickstart.
- Picasso96 2.x for the `rtg` profile: `LXA_REF_P96_DIR`.

Set the two directories in the environment or, once for this computer, in
`tools/refsys/local.conf`, which git ignores (`~` is HOME, so set the variable
when you run with another HOME):

```
LXA_REF_OS_DIR=~/amiga/os31
LXA_REF_P96_DIR=~/amiga/Picasso96Install
```

A git worktree without the file uses the main checkout's.

These are used only to *run* the reference. Clean-room rule: never consult
AmigaOS source or Kickstart disassembly for implementation.
