# lxa Configuration Guide

This document explains how to configure lxa for your environment.

## Overview

lxa uses a flexible configuration system that supports:
- Configuration files (INI format)
- Command-line options
- Environment variables
- Sensible defaults

## Configuration File

### Location

Default location: `~/.lxa/config.ini`

Override with `-c` option:
```bash
lxa -c /path/to/custom.ini myprogram
```

### File Format

The configuration file uses standard INI format with sections and key=value pairs:

```ini
# lxa configuration file

[system]
# ROM and memory settings
rom_path = /usr/share/lxa/lxa.rom
ram_size = 10485760  # 10 MB in bytes

[drives]
# Map Amiga drives to Linux directories
SYS = ~/.lxa/System
Work = ~/amiga_projects
DH1 = /mnt/data/amiga
DH2 = /mnt/storage/amiga_archive

[floppies]
# Map floppy drives to directories
DF0 = ~/.lxa/floppy0
DF1 = ~/downloads/amiga_disk

[debug]
# Debug settings
log_level = 1
trace_cpu = 0
break_on_exception = 0
```

### Configuration Sections

#### [system]

**rom_path**
- Path to lxa ROM file
- Default: the `lxa.rom` that belongs to the program ([where lxa looks](building.md#2-build-and-install))
- Example: `rom_path = /opt/lxa/lxa.rom`

**ram_size**
- Amount of RAM in bytes
- Default: 10485760 (10 MB)
- Range: 524288 (512 KB) to 134217728 (128 MB)
- Example: `ram_size = 20971520  # 20 MB`

#### [drives]

Maps Amiga logical drives to Linux directories.

**Format**: `<DRIVE> = <linux_path>`

**Examples**:
```ini
SYS = ~/.lxa/System
Work = ~/Documents/amiga
DH0 = /mnt/data/amiga_hd
DH1 = /media/storage/amiga
TEMP = /tmp/lxa_temp
```

**Notes**:
- Drive names are case-insensitive (SYS = sys = Sys)
- Paths support tilde expansion (~)
- Multiple drives can point to the same directory
- Relative paths are relative to lxa working directory
- The directory must exist; lxa does not make it. Environment variables (`$USER`) are not expanded
- A program cannot leave a drive by a path, but it follows the symbolic links you put there: a link leads out of the drive if it is absolute (`/data/shared/f`) or starts with `..` (`../shared/f`, `../../shared/f`). A link that leaves by a `..` after a name (`a/../../shared/f`, `/data/amiga/../shared/f`) is refused with "object not found" (205): the program could replace `a` and so choose where the link leads. Write such a link without the detour. Links that stay within the drives may have `..` anywhere

#### [floppies]

Maps floppy drives to directories (treated like hard drives in lxa).

**Format**: `<FLOPPY> = <linux_path>`

**Examples**:
```ini
DF0 = ~/.lxa/floppy0
DF1 = ~/amiga_floppies/workbench
DF2 = /mnt/nfs/amiga/floppies
```

**Notes**:
- Floppy drives (DF0-DF3) are just logical drives
- No actual floppy hardware emulation
- Directories work the same as hard drive mappings

#### [display]

**workbench**
- Size and colors of the Workbench screen, `WIDTHxHEIGHT` or `WIDTHxHEIGHTxCOLORS`
- Default: `640x512x8` (PAL hires laced)
- Example: `workbench = 640x256x4`
- Also: `--workbench` on the command line, `LXA_WORKBENCH` in the environment

| Size | Colors |
|---|---|
| `640x256`, `640x512` | 2, 4, 8 (if not given), 16, 32, 64, 128 or 256 |
| a size of the graphics board, with `--rtg`: 320x200, 640x480, 800x600, 1024x768, 1280x1024 and others up to 1344x1080 | 256 |

- `640x256x4` is the Workbench of a plain Amiga 3.1, and of lxa up to 0.15.
- Why 8 colors: programs such as Final Writer color their tool icons from 8 on, and more cost speed and chip memory.
- 16 colors and more slow old programs down, and AmiBlitz 3.7.4 does not start on a Workbench of 640x512 in 16 colors, on a real Amiga neither (3.15 does).
- With `--rtg`, `640x512x256` is the graphics board's mode.
- Programs that open a screen like the Workbench follow it. Compilers and other programs without a window never open the Workbench, so the size costs them nothing.
- Which one wins: `--workbench`, then this setting, then `LXA_WORKBENCH`, then the Amiga's own preferences (`ENV:Sys/screenmode.prefs`), then the default.
- What is not a size lxa has is reported on stderr and passed over. So is a size of the graphics board without `--rtg`; in this file or in `LXA_WORKBENCH` it is right for other runs, so it is reported only when the Workbench opens.

**look**
- A look file with the fonts topaz 8 and 9, the gadget images and the mouse pointers, for example one that `SaveLook` has saved on your own Amiga ([look.md](look.md)); `own` is lxa's own look
- The pointers are shown when `pointer` is `amiga`.
- Default: `own`
- Example: `look = ~/.lxa/original.look`
- Also: `--look` on the command line, `LXA_LOOK` in the environment
- Which one wins: `--look`, then `LXA_LOOK`, then this setting. An empty one counts as not given.
- `~` is your home directory; a relative path begins at the directory in which lxa is started, not at that of `config.ini`.
- When the file cannot be used, lxa says why in one line on stderr and takes its own look, not the next setting. The program runs and its return code stays.

**pointer**
- The mouse pointer in the window that shows the whole Amiga screen
- `amiga`: the one that AmigaOS 3.1 would show. That is the active window's: the program's own (a cross hair, a text pointer), the busy pointer, or the default one from the look or from `ENV:Sys/pointer.prefs`. It has the colors of the screen in front and grows with lxa's window. When a program hides its pointer, there is none.
- `host`: the pointer of your own desktop, whatever the program sets
- Default: `amiga`
- With `--rootless` it is always the desktop's.
- lxa hands the pointer to the desktop as a cursor, so it is as quick as any other. A desktop that does not take a cursor of that size gets a smaller one, and shows its own pointer if it takes none.
- A cursor is at most 512 pixels of the desktop wide and high. A larger image is made smaller. One that a program puts so far from the mouse that it is outside of that is cut off there.
- Also: `--pointer` on the command line, `LXA_POINTER` in the environment
- Which one wins: `--pointer`, then `LXA_POINTER`, then this setting. An empty one counts as not given.
- A value that is neither is reported in one line on stderr; the Amiga's pointer is shown then, not the next setting. The program runs and its return code stays.

**rootless_mode**
- Values: `true`/`false` (also `1`/`0`)
- Default: `false`: one host window shows the whole Amiga screen, the one in front; `true` gives each window on the Workbench a host window of its own
- Also: `--rootless`/`--screen` on the command line, which override this setting for one run
- Up to 0.15 `true` was the default, and lxa wrote it into every new `config.ini`. In `~/.lxa/config.ini` (or `$LXA_PREFIX`) lxa switches exactly those two lines off whenever it finds them, the comment `# Track each Intuition window as a separate host window by default` and `rootless_mode = true` below it, and says so. A line of your own is never changed, and neither is a file given with `-c`.

#### [audio]

Host sound output. The emulated audio hardware (audio.device, Paula DMA and its interrupts) always runs; this only decides whether the samples reach the host's speakers, so programs behave the same either way.

**enabled**
- Values: `true`/`false` (also `1`/`0`, `on`/`off`, `yes`/`no`)
- Default: `true` for the interactive `lxa`; `false` for liblxa (GTest drivers, `pylxa`, the RDD twin and mass runners), so automated tests run silently
- Example: `enabled = false`
- Also: `--audio`/`--no-audio` on the command line, `LXA_AUDIO=0/1` in the environment

**separation**
- Values: 0 to 100 (percent)
- Default: `100`: channels 0 and 3 only on the left, 1 and 2 only on the right, as on the Amiga; `0` is mono
- Example: `separation = 60`

#### [clipboard]

Unit 0 of clipboard.device and the host's clipboard hold the same text, whichever side copied last: copy in an Amiga program and paste in a Linux program, or the other way round.

**enabled**
- Values: `true`/`false` (also `1`/`0`, `on`/`off`, `yes`/`no`)
- Default: `true`. Always off, whatever is set, in liblxa (GTest drivers, `pylxa`, the RDD runners), with `--deterministic` and without a display; the clipboard then works between the Amiga programs of one lxa
- Example: `enabled = false`
- Also: `--clipboard`/`--no-clipboard` on the command line, `LXA_CLIPBOARD=0/1` in the environment

What to expect:

- **Programs**: a program must use clipboard.device (or iffparse.library, which does). Many Amiga programs keep a clipboard of their own that nobody else sees. String gadgets have none on AmigaOS 3.1, and lxa's console windows cannot copy and paste yet (roadmap, Phase 261).
- **Text only**: IFF `FTXT` clips, all their `CHRS` chunks in order. Pictures and other clips, and units 1 to 255, stay inside lxa.
- **Characters**: the Amiga has ISO 8859-1. Typographic quotes become `'` and `"`, dashes and the minus sign `-`, an ellipsis `...`, a bullet `*`, the euro sign `EUR`, the trade mark sign `TM`, `Œ` `OE`; characters without width are left out, everything else becomes `?`. CR LF becomes LF.
- **Size**: a text of the host's that takes more than 1 MB on the Amiga is not taken; the Amiga keeps the clip it has, and lxa says so once.
- **Privacy**: lxa reads the host's clipboard only when an Amiga program asks for the current clip, or while one has a change hook (`CBD_CHANGEHOOK`) on unit 0 and the clipboard has changed. The text is never written to a log.
- **Deferred clips** (`CBD_POST`): the host cannot ask for the data later, so the program that posted a clip is asked for it at once.
- **A host program that is busy** and does not hand out its clip: the Amiga program waits for up to half a second, once for each clip, and keeps the clip it has. The new one is there as soon as the host program has answered and an Amiga program asks again. Asking never changes the host's clipboard.
- **X11**: a clip of lxa's is gone when lxa ends, unless a clipboard manager keeps it. Needs libxcb and libxcb-xfixes at run time, and their headers and those of libX11 to build; without them the Amiga's clips still go to the host, but not back.
- **Wayland**: a program gets and sets the clipboard only while one of its windows has the focus. What an Amiga program copies while no window of lxa's has it, or what the compositor refuses, does not reach the host, not later either: something newer may have been copied there meanwhile. It stays on the Amiga until something new is copied on the host; the text that the host had already, copied a second time, is not seen as new then. If no Amiga program had read the host's text before, lxa takes that for new when the focus comes back. Where the compositor has no `wp_fifo_manager_v1` (niri 26.04 for one), SDL uses X11 through Xwayland if `DISPLAY` is set; that works, too, with the same rules. Needs libwayland-client at run time and its headers to build; without them the Amiga's clips still go to the host, but not back.
- **Pictures and other clips without text** stay on the Amiga, and the host keeps the text it had. That text may take the place of the picture without anybody copying it again:
  - On Wayland and Xwayland the compositor offers the host's clip again each time a window of lxa's gets the focus. lxa ignores it if it is the text the host had last as far as lxa knows: one that an Amiga program has read or copied. So the same text copied a second time on the host is not seen as new there while the Amiga has a picture. If no Amiga program had read the host's text before the picture was copied, lxa cannot tell the old text from a new one, because it does not read it unasked: after a change of the focus the text replaces the picture. An Xwayland from before 2022 cannot be recognized; there any old text does.
  - On X11 a clipboard manager that takes over a text of lxa's after a picture has been copied on the Amiga looks like a user who copies that text: it replaces the picture.
- **After a crash** of one of its tasks lxa ends when nothing can happen any more. A change hook on unit 0 keeps it running while the host's clipboard is shared, because the next copy on the host calls the hook. Ctrl-C ends it.

#### [keyboard]

Which host keys are the two Amiga keys. Right Amiga with a letter is a menu shortcut.

**right_amiga**
- Values: one or more host keys, separated by commas
- Default: `rctrl, menu, rsuper`
- Example: `right_amiga = ralt`

**left_amiga**
- Values: as for `right_amiga`
- Default: `lsuper`
- Example: `left_amiga = f11, pause`

The keys are `ralt`, `lalt`, `rctrl`, `lctrl`, `lsuper`, `rsuper`, `menu`, `capslock`, `scrolllock`, `pause`, `printscreen`, `f11`, `f12`, `home`, `end`, `pageup`, `pagedown` and `numlock`, in upper or lower case. They name places on the keyboard, whatever the desktop makes of the key: `ralt` works also where right Alt is AltGr or the compose key.

- A key named here is that Amiga key and nothing else: with `right_amiga = ralt` there is no right Alt.
- A setting takes the place of that Amiga key's default. With `right_amiga = ralt`, Right Ctrl, the Menu key and the right Super key do nothing.
- An unknown name, or an empty list, leaves the default of that setting; the same key in both settings leaves both defaults. lxa says so on stderr.
- lxa gets only the keys the desktop passes on; it does not grab the keyboard. A key or combination that the window manager uses itself needs another choice here, or a change there.
- Caps Lock needs no setting: where the desktop turns it into a Ctrl key (xkb's `ctrl:nocaps`), it is the Amiga's Ctrl.

#### [debug]

Debug and diagnostic options.

**log_level**
- Controls logging verbosity
- Values: 0 (ERROR), 1 (WARNING), 2 (INFO), 3 (DEBUG)
- Default: 1
- Example: `log_level = 3`

**trace_cpu**
- Enable CPU instruction tracing
- Values: 0 (off), 1 (on)
- Default: 0
- Warning: Very verbose, dramatically slows execution
- Example: `trace_cpu = 1`

**break_on_exception**
- Break to debugger on 68k exceptions
- Values: 0 (off), 1 (on)
- Default: 0
- Example: `break_on_exception = 1`

## Command-Line Options

Command-line options override configuration file settings.

### Usage

```bash
lxa [options] [program [arguments...]]
```

`program` is looked up in this order:
- With a `/` it is the Linux path of an existing file (`./hello`, `/opt/amiga/bin/tool`), else an Amiga name (`SYS:C/Type`) or a path in `SYS:` (`System/Shell`).
- With a `:` it is an Amiga name (`C:Type`).
- A bare name is a program in the current directory, else a command in `C:`, else a program in `SYS:`. Files that are no Amiga programs do not count, so a file `version` in your project does not hide the command. Commands built into the Shell (`Echo`, `CD`, ...) are not files: use `lxa Execute script`.

The program starts in the current Linux directory (`CWD:`), and lxa does not start it at all when that directory is gone; `PROGDIR:` is its own directory. If that lies outside all volumes, or has a `:` in its name, it becomes the volume `PROG:`. A program that expects to be started in its own drawer, as from the Workbench, needs a `cd` there first.

Everything after `program` goes to it unchanged, joined by spaces. Quote for AmigaDOS where a name has spaces: `lxa Type '"my file"'`.

Several lxa can work in the same directory at the same time (`make -j`). Amiga programs name their temporary files after the address of their task or stack, so lxa places each run at slightly different addresses, taken from its process ID; with `--deterministic` all runs are alike.

### Output and Exit Codes

stdout carries only what the program writes to its output. What it writes to its console (`*`, `CONSOLE:`) goes to stderr, and so does what the shell's `Run` starts in the background (`Run prog >file` redirects it, `Run >NIL: prog` silences it), as do lxa's own errors (`lxa: ...`). All other messages go to the log, see `LXA_LOG`.

| Exit code | Meaning |
|---|---|
| 0-255 | the program's return code; 255 for one that does not fit |
| 125 | lxa could not start (option, configuration, ROM), `--strict-unimplemented` stopped, or output was lost although the program returned 0 |
| 126 | the file is not an Amiga program |
| 127 | program not found |
| 130 | ended by Ctrl-C (SIGINT) |
| 139 | the program crashed, or waits for ever because of a crash |
| 129, 143 | ended by SIGHUP, SIGTERM |

A program can return these numbers itself; lxa's come with a `lxa:` line on stderr, except for the signals.

- **Lost output**: when Linux cannot write (disk full, file too large), lxa says so. The program is told what AmigaOS 3.1 tells it, and 3.1's own `Type` returns 0 all the same, as a requester has told the user. So lxa turns a 0 into 125.
- **The end**: lxa ends with the program, or, when it has started others (`Run`, a detached process), with the last of them, also when that one only waits for Ctrl-C or a hotkey. Ctrl-C ends lxa then. The one exception is a plain task, no process, that a device or library has left behind: when only such tasks are left and nothing can wake them (see Crashes), lxa ends a second later.
- **Crashes**: a crashed task never ends, on AmigaOS neither; the others go on. lxa ends with 139 when the program itself has crashed. It also does when, after the crash of any task, nothing has happened for a second and nothing can: every task waits, with no timer, sound or file notification pending and no interrupt server, CIA timer interrupt or input handler of a task that is still alive, no change hook that waits for the host's clipboard (see `[clipboard]`), and there is no window (or no display) in which the user could act. That is what becomes of a script when one of its commands crashes. A program that only waits for Ctrl-C is ended as well when a helper task of it has crashed.
- **Alerts** (gurus) are reported on stderr; the program goes on.
- **Missing libraries and devices**: many programs only ask whether one is there, so lxa names a library of others with the places for it only when it is a well-known one or the program returns 10 or more, see [Libraries that AmigaOS does not have](#libraries-that-amigaos-does-not-have). Everything else that could not be opened (devices, gadget classes, modules, a library of lxa's own in a higher version) is named when the program returns 20 or more: `lxa: CWD:MyProg could not open serial.device`. A library or device of lxa's own that `LIBS:` or `DEVS:` lacks, in a system directory that lxa does not update for example, is named at once, with the place to copy it from; without `diskfont.library` no font comes from the disk. In other cases look into the log, which has libraries and devices: `grep "was not found" ~/.lxa/lxa.log`.
- **Devices that are not lxa's**: clipboard, narrator, parallel, printer and serial.device are files in `DEVS:`. When your `DEVS:` leads to other files of these names, such as the `Devs` drawer of a Workbench 3.1, those are used, as on an Amiga, and lxa says so once for each: `lxa: printer.device is not lxa's own but /path/printer.device: it is made for an Amiga's hardware, which lxa does not have`. A program that prints then waits for a printer that never answers. With another clipboard.device Amiga programs can copy and paste among themselves, but not to and from Linux. To get lxa's own back, copy them from `share/lxa/System/Devs` of the installation. A `devs` drawer beside a program comes behind `DEVS:`, so devices on an old program disk do not take the place of lxa's; a device that lxa does not have is found there.

SIGTERM and SIGHUP end lxa at once: data that the program or dos.library still holds in a buffer is not written.

Ctrl-C is a break signal (SIGBREAKF_CTRL_C) for the program, and for what it has started in the same Shell. A second one ends lxa if the first has not been taken, or comes within a second of it. In the interactive Shell the first only breaks the command. A program started with Ctrl-C ignored (`nohup`, a script's background job) keeps ignoring it.

### Options Reference

**-c <config>**
- Specify configuration file
- Default: `~/.lxa/config.ini`
- Example: `lxa -c /etc/lxa/server.ini myapp`

**-r <rom>**
- Specify ROM file path
- Overrides `rom_path` in config
- Example: `lxa -r /opt/lxa/lxa.rom myapp`

**-d**
- Show all messages on stderr, debug messages too, and the debugger when a program crashes
- Example: `lxa -d myapp`

**-v**
- Show the messages that go to the log on stderr too
- Example: `lxa -v myapp`

**-t**
- Enable CPU instruction tracing
- Shows every m68k instruction executed
- Warning: Extremely verbose
- Example: `lxa -t myapp`

**--audio / --no-audio**
- Play or mute host sound output (see `[audio]`)
- Example: `lxa --no-audio myapp`

**--clipboard / --no-clipboard**
- Share the host's clipboard or not (see `[clipboard]`)
- Example: `lxa --no-clipboard myapp`

**--audio-file <path>**
- Write the sound to a WAV file (48 kHz, stereo) instead of playing it; no sound device is opened, and it works with sound muted
- The file starts with the first sound
- Example: `lxa --audio-file song.wav myapp`

**--rtg**
- Add an RTG graphics board, as the `rtg` reference profile has it (Picasso96 2.0 with one uaegfx board): the uaegfx display modes (8, 16 and 32 bit, 320x200 to 1344x1080) appear in the display database, screens of those modes are chunky bitmaps shown through the host display, and `LIBS:Picasso96API.library` and `LIBS:cybergraphics.library` (lxa's own disk libraries) open. Without it both libraries refuse to open, as on a machine without a board.
- Example: `lxa --rtg ppaint`

**--screen / --rootless**
- `--screen`: show the whole Amiga screen, the one in front, in one host window. This is the default; the option is there to override `[display] rootless_mode = true` in `config.ini` for one run
- `--rootless`: give each window on the Workbench a host window of its own (as `rootless_mode = true`)
- Example: `lxa --rootless myapp`

**--workbench <size>**
- Size and colors of the Workbench screen (see `[display]`), for example `640x256x4`, or `800x600` with `--rtg`
- Default: `640x512x8`
- Example: `lxa --rtg --workbench 1024x768 myapp`

**--look <file>**
- The look file for this run, or `own` for lxa's own look (see `[display]`)
- Example: `lxa --look original.look myapp`

**--pointer <amiga|host>**
- The mouse pointer in the window that shows the whole Amiga screen (see `[display]`)
- Example: `lxa --pointer host myapp`

**--stack <bytes>**
- Stack of the program (4096 to 4194304), as the shell's `STACK` command sets it. Without it the program is told 32768 bytes, the default of a 3.1 shell
- Example: `lxa --stack 65536 myapp`

**-b <addr|symbol>**
- Set breakpoint at address or symbol
- Can be specified multiple times
- Examples:
  - `lxa -b 0x20000 myapp`
  - `lxa -b _start myapp`
  - `lxa -b main myapp`

### Option Precedence

Configuration priority (highest to lowest):
1. Command-line options
2. Configuration file
3. Environment variables
4. Built-in defaults

Two settings are different: `LXA_LOOK` goes before `look` in the configuration file, and `LXA_POINTER` before `pointer`.

Example:
```bash
# config.ini has: rom_path = /usr/share/lxa/lxa.rom
# Command line overrides it:
lxa -r /tmp/test.rom myapp
# Uses /tmp/test.rom
```

## Environment Variables

### LXA_AUDIO

`0`/`off` mutes, `1`/`on` enables host sound output (see `[audio]`; a `config.ini` setting or `--audio`/`--no-audio` takes precedence).

### LXA_AUDIO_FILE

Path of a WAV file for the sound, as `--audio-file` (which takes precedence); also for liblxa and the RDD runners.

### LXA_CLIPBOARD

`0`/`off` keeps the clipboard inside lxa, `1`/`on` shares the host's (see `[clipboard]`; a `config.ini` setting or `--clipboard`/`--no-clipboard` takes precedence).

### LXA_RTG

`1` adds the RTG graphics board, as `--rtg` does (liblxa: `lxa_config_t.rtg`).

### LXA_WORKBENCH

Size and colors of the Workbench screen, as `--workbench` (see `[display]`; a `config.ini` setting or the option takes precedence). liblxa does not look at it: test drivers and `pylxa` always have the Workbench of 640x256 in 4 colors or that of `ENV:Sys/screenmode.prefs`.

### LXA_LOOK

A look file or `own`, as `--look`, which takes precedence; a setting in `config.ini` does not (see `[display]`). It also counts in liblxa when the program does not choose one (`lxa_config_t.look`, `Lxa(look="")` in `pylxa` leaves it to that). lxa's tests ignore it: they choose the look themselves (`LXA_TEST_LOOK`, [look.md](look.md)).

### LXA_POINTER

`amiga` or `host`, as `--pointer`, which takes precedence; a setting in `config.ini` does not (see `[display]`).

### LXA_LOG

The file for lxa's messages. Default: `lxa.log` in `~/.lxa` (or `$LXA_PREFIX`). Each start begins a new log, so runs at the same time share the default one: give them different files to keep them apart.

### LXA_PREFIX

Override the default lxa user environment location.

**Default**: `~/.lxa`

**Usage**:
```bash
export LXA_PREFIX=/opt/lxa_env
lxa myprogram
# Uses /opt/lxa_env instead of ~/.lxa
```

**Effect**:
- Config file becomes `$LXA_PREFIX/config.ini`
- Default SYS: drive becomes `$LXA_PREFIX/System`

### LXA_DATA_DIR

Override system data directory location.

**Default**: `../share/lxa` beside the program, then the build directory, `/usr/local/share/lxa`, `/usr/share/lxa` ([where lxa looks](building.md#2-build-and-install))

**Usage**:
```bash
export LXA_DATA_DIR=/opt/lxa/share
lxa myprogram
```

**Effect**:
- The ROM is `$LXA_DATA_DIR/lxa.rom`, if it is there with `lxa.rom.map`; `-r` and `rom_path` go before it
- System templates copied from `$LXA_DATA_DIR/System/`

### PATH

Add lxa to PATH for easy invocation:

```bash
export PATH=/opt/lxa/bin:$PATH
lxa myprogram  # No need for full path
```

## Virtual File System (VFS)

### Drive Mapping

lxa maps Amiga logical drives to Linux directories transparently.

#### Case-Insensitive Resolution

Amiga uses case-insensitive filenames, Linux is case-sensitive. lxa resolves this:

**Amiga Path**: `SYS:s/startup-sequence`

**Resolution Process**:
1. Look for exact match: `SYS/s/startup-sequence`
2. If not found, scan directory case-insensitively
3. Find `SYS/S/Startup-Sequence` (actual file)
4. Return match

**Performance**: First match is cached to avoid repeated directory scans.

#### Automatic Volumes

- `CWD:` the Linux directory lxa was started in, and the current directory of the program
- `HOME:` your home directory
- `RAM:` (volume `Ram Disk`) an empty directory of this run in `$TMPDIR` or `/tmp`, unless `[drives]` has a `RAM`. It is removed when lxa ends, with all that programs left there, as `RAM:` is empty after switching off; what a link leads to or is mounted there stays

The assigns `C:`, `S:`, `REXX:`, `L:`, `LIBS:`, `DEVS:`, `T:`, `ENV:`, `ENVARC:`, `FONTS:`, `LOCALE:`, `HELP:`, `KEYMAPS:` and `PRINTERS:` lead to the drawers of `SYS:` that 3.1 gives them. For a drawer that `SYS:` does not have, an empty one of this run takes its place. When lxa ends, such a `T:` is removed with all that is in it, like `RAM:` (what is in the drawer `T` of `SYS:`, which `~/.lxa` has, stays); of the others only empty ones are, so a font or a setting that a program saved there stays in `$TMPDIR` or `/tmp`. An assign of that name in the configuration file comes first, and so does a drive if its directory exists; if it does not, lxa says so on stderr and uses its own. `--assign-add` puts a directory after what the name means already, be it an assign or a drive.

A volume has no parent, so `/name` in the start directory fails as on AmigaOS, and `..` is a name like any other. Files elsewhere are reached through an assign (`--assign INC=/usr/local/amiga/include`). lxa does not put the Linux root into a volume by itself: every program could then list and change whatever you can. If you want that, `--assign ROOT=/` does it (`ROOT:usr/include/x.h`). Absolute Linux paths in arguments are never translated: `/x` has a meaning of its own on the Amiga.

### Libraries that AmigaOS does not have

Many programs need libraries that never belonged to AmigaOS: reqtools.library, powerpacker.library, bgui.library, MUI and others. lxa has none of them. Most programs bring theirs along; for the others there are two places:

- **For one program**: a drawer `libs` beside it. lxa looks there first when it starts the program itself (`lxa MyApp/MyProg`). It does not for a program that a script or the Amiga shell starts, as on AmigaOS; there the library has to be in the second place, or in the current directory.
- **For all programs**: `LIBS:`, which is `~/.lxa/System/Libs` unless the configuration says otherwise. An update of lxa leaves what you put there alone.

lxa's own libraries, those of AmigaOS, always come first, whatever a program brings along.

Many programs ask for libraries that they can do without, or look in one place after the other. So lxa says nothing about a library that the program finds in the end, and about others only when it matters:

- Five well-known ones, arp, bgui, powerpacker, req and reqtools.library, are named about a second after the program has asked, or when it ends, with the package on Aminet:

  ```
  lxa: reqtools.library is not there. If CWD:FontView needs it, put it into /home/user/FontView/libs or, for all programs, into /home/user/.lxa/System/Libs; it is on https://aminet.net/package/util/libs/ReqToolsUsr
  ```

  If the program works, there is nothing to do.
- All others are named, in one line, when the program crashes or returns 10 or more:

  ```
  lxa: CWD:MyProg could not open wizard.library (it goes into /home/user/MyProg/libs or, for all programs, into /home/user/.lxa/System/Libs)
  ```

  While it runs, or when it returns less, only the log has them: `grep "was not found" ~/.lxa/lxa.log`. With a script or several commands in one lxa only the return code of what lxa itself started counts, not that of a command in between. The names that all the commands asked for in vain are then told together.

A program that asks for a library with a path (`PROGDIR:plug/own.library`) looks nowhere else, so lxa names that place. `/path/reqtools.library is too old for it, or damaged` means that the file is there, but the program wants a newer version, or it is no library.

The tools of a larger package are often in drawers of their own and need the libraries that lie beside the main program. When you start such a tool by itself, name their drawer: `lxa --assign-add LIBS=MyApp/Libs MyApp/Tools/MyTool`.

#### Example Mappings

With configuration:
```ini
[drives]
SYS = /home/user/.lxa/System
Work = /home/user/Projects/amiga
```

| Amiga Path | Linux Path |
|------------|------------|
| `SYS:` | `/home/user/.lxa/System` |
| `SYS:C/Dir` | `/home/user/.lxa/System/C/Dir` |
| `sys:c/dir` | `/home/user/.lxa/System/C/Dir` (case-insensitive) |
| `Work:` | `/home/user/Projects/amiga` |
| `Work:MyApp/main.c` | `/home/user/Projects/amiga/MyApp/main.c` |

### Special Devices

Certain Amiga device names have special handling:

**NIL:**
- Null device (like /dev/null)
- Reads return EOF immediately
- Writes are discarded
- Example: `Copy file NIL:` (silent copy)

**PIPE:**
- Future: Inter-process communication
- Not yet implemented

**CONSOLE:**
- The console of the process, also called `*`: the window of the shell for what a shell in a window runs
- For the program that lxa starts it is the terminal: reads from stdin, writes to stderr (stdout is for the program's output)
- A process without a console gets a handle like one on `NIL:`
- Used by Shell and interactive programs

## First-Run Setup

On first execution, lxa automatically creates a default environment.

### Automatic Initialization

```bash
$ lxa
lxa: first run: created /home/user/.lxa (settings: config.ini)
```

The line goes to stderr. Several first runs at the same time (`make -j`) are fine: the directory appears complete, and all use the same one. If it cannot be created, lxa says why and ends with 125.

### Updates

After an update of lxa the next run replaces the system files in `~/.lxa/System` that are older than, or differ in size from, the installed ones. Files you have added stay, and so do the scripts in `S`: `S:Shell-Startup`, the commands of every new shell window, is written when it is missing and never replaced. A system file that you may have changed is kept in `~/.lxa/replaced/` before it is replaced, and lxa says so; so for your own version of a command use another name or another directory. (Homes made by older versions of lxa do not tell what was changed: there every replaced file is kept once.)

### Created Structure

```
~/.lxa/
├── config.ini              # Configuration file
├── System/                 # SYS: drive
│   ├── C/                  # Commands
│   │   ├── dir
│   │   ├── type
│   │   ├── delete
│   │   └── ...
│   ├── S/                  # Scripts
│   │   └── Startup-Sequence
│   ├── Libs/               # Libraries
│   ├── Devs/               # Devices
│   └── T/                  # Temporary files
└── lxa.rom                # ROM file, with lxa.rom.map (only if no installation has one)
```

### Default Configuration

Generated `~/.lxa/config.ini` (without most comments):
```ini
[system]
# rom_path = /path/to/lxa.rom
# ram_size = 10485760

[drives]
SYS = /home/user/.lxa/System

[floppies]
# DF0 = ~/.lxa/floppy0

[display]
# rootless_mode = true
```

### Customizing After First Run

Edit `~/.lxa/config.ini` to add drives, change settings, etc.

```bash
nano ~/.lxa/config.ini
```

Add additional drives:
```ini
[drives]
SYS = ~/.lxa/System
Work = ~/Documents/amiga_projects
DH1 = /mnt/storage/amiga_files
```

## Configuration Examples

### Minimal Configuration

```ini
[drives]
SYS = ~/.lxa/System
```

### Developer Setup

```ini
[system]
rom_path = ~/projects/lxa/build/target/rom/lxa.rom

[drives]
SYS = ~/projects/lxa/build/target/sys
Work = ~/amiga_dev
Source = ~/projects/amiga_software
T = /tmp

[debug]
log_level = 2
```

### Multi-User Setup

```ini
[system]
rom_path = /opt/lxa/share/lxa.rom

[drives]
SYS = /opt/lxa/share/System
Work = ~/amiga_work
Home = ~
# SYS: is read-only for the users, so each needs a T: of his own; make it once:
# mkdir -p ~/amiga_work/T
T = ~/amiga_work/T
```

### Server Configuration

```ini
[system]
rom_path = /srv/lxa/lxa.rom
ram_size = 20971520  # 20 MB

[drives]
SYS = /srv/lxa/system
Work = /srv/lxa/work
Data = /srv/data/amiga
Backup = /srv/backup/amiga

[debug]
log_level = 1
```

## Troubleshooting

### "Failed to open config file"

Not an error - lxa falls back to defaults.

To create a config file:
```bash
mkdir -p ~/.lxa
cat > ~/.lxa/config.ini << 'EOF'
[drives]
SYS = ~/.lxa/System
EOF
```

### "Drive not found: Work:"

**Problem**: Drive not mapped in configuration.

**Solution**: Add drive mapping to config.ini:
```ini
[drives]
Work = ~/amiga_projects
```

### Case-Sensitivity Issues

**Problem**: `SYS:s/startup` not found, but file exists as `SYS/S/Startup-Sequence`.

**Solution**: lxa should handle this automatically. If not:
1. Check drive is properly mapped in config
2. Verify file exists: `ls ~/.lxa/System/S/`
3. Enable debug mode: `lxa -d myprogram`

### ROM Not Found

**Problem**: "lxa.rom not found"

**Solutions**:
1. Install lxa with `make install`: the ROM is in `share/lxa` beside `bin` then ([building.md](building.md#2-build-and-install))
2. Copy `lxa.rom` and `lxa.rom.map` to `~/.lxa`; that ROM counts when no installation has one
3. Specify in config:
   ```ini
   [system]
   rom_path = /path/to/lxa.rom
   ```
4. Command-line: `lxa -r /path/to/lxa.rom myprogram`

### Permission Denied

**Problem**: Can't access mapped drive directory.

**Solution**: Check permissions:
```bash
ls -ld ~/.lxa/System
# Should show: drwxr-xr-x
```

Fix permissions:
```bash
chmod 755 ~/.lxa/System
```
