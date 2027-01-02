# lxa
**Linux Amiga Emulation Layer**

lxa runs AmigaOS executables natively on Linux, similar to how WINE runs Windows programs. It combines a 68000 CPU emulator with AmigaOS library implementations, bridging system calls to Linux I/O and filesystem operations.

The long-term goal is for lxa to become a **viable development platform for Amiga software on Linux** — enabling Amiga developers to write, test, and run productivity applications and IDEs directly on commodity hardware (Linux PC, Raspberry Pi) without needing real Amiga hardware. RTG (Retargetable Graphics) via Picasso96 is the primary display strategy, targeting full true-color screens at arbitrary resolutions.

![A Linux desktop with three windows: an Amiga shell in a terminal, bash in the same directory, and AmigaWriter](doc/desktop.png)

*One directory, seen from both sides. Top left: lxa's Amiga shell in a Linux terminal lists it with `dir` and compiles a C program with DICE, an Amiga compiler. Below: bash sees the same files and starts the Amiga program like any other command. Right: AmigaWriter (demo version) in a window of its own, with the picture from that directory. No disk image and no Kickstart ROM is involved: each of them is a Linux process.*

![AmiBlitz 3.15 on lxa: a BASIC program in the editor and the flower that it draws](doc/apps/AmiBlitz3.15.png)

| AQB 0.8.2 | Vim 5.3 |
|---|---|
| ![AQB with a BASIC program and the window it draws into](doc/apps/AQB-0.8.2.png) | ![Vim 5.3 with a short text](doc/apps/vim-5.3.png) |

*AmiBlitz 3.15, AQB and Vim 5.3 on lxa. Programs draw their own Amiga windows; they are not translated to Linux widgets. The applications are not part of this repository.*

The font, the gadgets and the mouse pointers are lxa's own artwork, under its MIT license. They have the sizes of AmigaOS 3.1's, so windows and texts are laid out as there, but they do not look the same. You can load another look; the original one you save in a file on your own Amiga, with a program that comes with lxa: [doc/look.md](doc/look.md).

**[Applications on lxa](doc/apps.md)** shows free programs, each with a picture: how well it runs, and where to get it.

## Features

- ✨ **Direct execution** of Amiga programs on Linux
- 🖥️ **Interactive Shell** with scripting support
- 📁 **Virtual filesystem** with case-insensitive path resolution
- 🔄 **Preemptive multitasking** with signals and message passing
- 🛠️ **Command-line tools** (DIR, TYPE, COPY, DELETE, etc.)
- ⚙️ **Flexible configuration** via INI files and environment variables

## Quick Start

### Installation

```bash
# Build and install
./build.sh
make -C build install

# Run the Amiga Shell
usr/bin/lxa
```

On first run, lxa automatically creates `~/.lxa/` with system files.

### Running Programs

```bash
# Run the interactive Shell
usr/bin/lxa

# Execute an Amiga program
usr/bin/lxa path/to/program

# The same, with a host window for each window on the Workbench
# instead of the whole Amiga screen in one
usr/bin/lxa --rootless path/to/program

# Run a script of Shell commands
usr/bin/lxa Execute myscript.txt
```

### Example Session

```bash
$ usr/bin/lxa
1> type hello.txt
hello   world
1> dir SYS:
     C (dir)
     Libs (dir)
     ...
1> endcli
```

### On the command line

Compilers, assemblers and Shell commands work like other Linux command line tools. A program starts in the current Linux directory, so relative names just work:

```bash
lxa Type hello.txt > copy.txt           # exactly the file, nothing of lxa's
lxa Sort hello.txt sorted.txt           # a command of C:
lxa ./hello Amiga; echo $?              # your own program and its return code
lxa Execute script                      # a file of Shell commands, or: lxa < script
lxa --assign ROOT=/ Type ROOT:etc/hostname
```

- **Output**: stdout is the program's alone. lxa's own errors are short lines on stderr that start with `lxa:`; everything else it has to say is in `~/.lxa/lxa.log` (`LXA_LOG=<file>` puts it elsewhere, `-v` shows it on stderr).
- **Input**: a pipe or a file works as input, its end is the end of file.
- **Exit code**: the program's return code (0, 5, 10, 20, ...). lxa's own: 125 lxa could not start, or output could not be written although the program returned 0 (a full disk: many Amiga programs do not notice), 126 not an Amiga program, 127 program not found, 139 the program or a command it waits for crashed, 130 ended by Ctrl-C, 143 by SIGTERM.
- **Ctrl-C** is the Amiga's break for the program. A second one ends lxa if the program has not reacted to the first, or if it follows within a second. At the debugger's prompt (`-b`, `-d`) Ctrl-C takes back what has been typed, as often as you like; only two within a second end lxa. SIGTERM ends lxa at once: what the program or dos.library still had in a buffer is not written.
- **Names**: the current directory is the volume `CWD:`. It has no parent, and `/` at the start of a name means "one up" on the Amiga, so `/usr/include/x.h` does not work, and neither does `../x.h` (`..` is a name like any other): give such directories a name with `--assign NAME=<dir>`. `--assign ROOT=/` opens the whole file system to the program. lxa never changes arguments.
- **Arguments** are joined by spaces, as AmigaDOS has one line of them. A name with spaces needs AmigaDOS quotes: `lxa Type '"my file"'`.

A Makefile for Aztec C 5.0a (not included), tried without a display. Its `cc` looks for `as` in `C:`, hence the second assign:

```make
AZTEC ?= $(HOME)/amiga/AztecC
RUN    = lxa --assign AZTEC=$(AZTEC) --assign C=$(AZTEC)/Bin

hello: build/main.o build/greet.o
	$(RUN) ln -o $@ $^ AZTEC:Lib/c.lib

build/%.o: src/%.c
	@mkdir -p build
	$(RUN) cc -IAZTEC:Include -Isrc -o $@ $<
```

## Building from Source

### Prerequisites

- CMake 3.16+, make, a C and C++ compiler, pkg-config, Python 3
- SDL2, libpng
- not required, but recommended: the header files of X11, XCB and Wayland, for the clipboard and for programs that go on while the desktop is busy
- **m68k-amigaos-gcc** cross-compiler ([bebbo/amiga-gcc](https://codeberg.org/bebbo/amiga-gcc))

[doc/building.md](doc/building.md) has the names of the packages for Debian, Ubuntu and Fedora.

### Build Steps

```bash
./build.sh
make -C build install
```

The host side was ported to macOS (arm64, Clang); that build has not been tried with the changes made since the port was merged on 2026-11-30.

See [doc/building.md](doc/building.md) for detailed build instructions.

## Configuration

### First Run

lxa automatically creates `~/.lxa/` on first run with:
- Default configuration file
- System directory structure (S/, C/, Libs/, Devs/)
- Startup script

### Custom Configuration

Create or edit `~/.lxa/config.ini`:

```ini
[system]
rom_path = /usr/share/lxa/lxa.rom

[drives]
SYS = ~/.lxa/System
Work = ~/amiga_projects
DH1 = /mnt/data/amiga

[floppies]
DF0 = ~/.lxa/floppy0

[display]
workbench = 640x512x8
# rootless_mode = true
# look = ~/.lxa/original.look
# pointer = host

[audio]
enabled = true

[assigns]
KP2 = /path/to/kickpascal2/bin/KP2
```

Do not set `LIBS` there: it would replace lxa's own `LIBS:`, which holds system libraries (asl, diskfont, iffparse, locale, ...). Add a program's libraries with `lxa --assign-add LIBS=/path/to/libs` instead.

See [doc/configuration.md](doc/configuration.md) for details.

### Working in a Cataloged Application

The repository has a manifest for each application it is tested with (`apps/<App>.json`: program, assigns, third-party libraries and what it needs to start). The applications themselves are **not** part of the repository: put your own copy into `../lxa-apps/<dir>` (or point `LXA_APPS` at another directory), laid out as the manifest says; see [apps/README.md](apps/README.md).

To work in one, after `./build.sh` (needs Python 3 with PyYAML):

```bash
cd tools
python3 -m rdd play kickpascal2
```

KickPascal 2 is the first application whose whole workflow (type, compile, fix, run, save, restart, reload) behaves on lxa as on AmigaOS 3.1.

The first start copies the app to `${XDG_DATA_HOME:-~/.local/share}/lxa/play/<dir>`; later starts use that copy again, and the corpus is never written to. **Files you save from the program go into the copy**, into the program's own drawer unless you choose another one (KickPascal: `~/.local/share/lxa/play/kickpascal2/bin/KP2/`). lxa's log of each app is beside its copy, `.../lxa/play/<dir>.log`, and that of the run before in `<dir>.previous.log`; an app that runs twice at the same time writes the second one to `<dir>.2.log`.

- `--reset` renames the copy to `<dir>.bak-<date>-<time>` and takes a fresh one. Nothing is deleted. It refuses while the app runs from the copy.
- `--rtg` adds the RTG graphics board (`lxa --rtg`).
- `--workbench <size>` gives the Workbench another size, as lxa's option does. Final Writer shows a whole page width with `--rtg --workbench 1024x768`.
- Some programs need the Workbench 3.1 fonts, which come from your own Workbench disks (`tools/refsys/`). Without them `rdd play` says so and starts the program all the same.
- The whole Amiga screen is shown in one host window; `--rootless` gives each window on the Workbench a host window of its own.
- Closing the host window ends lxa **without asking the program**: save first. Right Amiga (menu shortcuts) is Right Ctrl, the Menu key or the right Super key, or the key you choose, see [Keyboard and Mouse](#keyboard-and-mouse).

## Usage

```bash
lxa [options] [program]
```

### Common Options

- `-c <config>` - Specify configuration file
- `-r <rom>` - Specify ROM path
- `--assign <name=path>` - Replace or create an assign from the command line
- `--assign-add <name=path>` - Append a path to an assign or a drive: it is searched last
- `-a <name=path>` - Legacy alias for `--assign`
- `-d` - Show all messages on stderr, and the debugger when a program crashes
- `-v` - Show lxa's messages on stderr
- `--audio` / `--no-audio` - Play or mute host sound output
- `--clipboard` / `--no-clipboard` - Share the host's clipboard or not
- `--audio-file <path>` - Write the sound to a WAV file instead of playing it
- `--screen` - Show the whole Amiga screen in one host window: the default. The option overrides `rootless_mode = true` in `config.ini` for one run
- `--rootless` - Give each window on the Workbench a host window of its own
- `--workbench <size>` - Workbench screen: `640x512x8` (default: 640x512 in 8 colors), `640x256x4`, with `--rtg` also `800x600` and the like; `[display] workbench` in `config.ini` sets it for good ([doc/configuration.md](doc/configuration.md#display))
- `--look <file>` - Font, gadgets and mouse pointers from a look file, for example the original ones saved on your own Amiga; `own` is lxa's own look ([doc/look.md](doc/look.md))
- `--pointer amiga|host` - The mouse pointer in the window with the whole Amiga screen: the Amiga program's (default) or your desktop's
- `--version` - Print the version number
- `--stack <bytes>` - Stack of the program, as the shell's `STACK` command sets it

A program that opens a window or a screen gets one host window. It shows the screen in front, with the proportions of its display mode: 640x256 is shown as 640x512, 320x256 too, laced and RTG screens pixel by pixel. It starts at the largest whole multiple that fits the desktop. Resized, it keeps the proportions, with black borders; whole multiples have sharp pixels, sizes between them slightly soft edges. The mouse pointer is the Amiga's, also one that a program sets (`pointer = host` in `config.ini`: your desktop's); at a border it counts as at the edge of the Amiga's screen. Closing the window ends lxa, with all programs in it and the shell that started them. Commands without a window, scripts and the shell in a terminal open none and need no display. When a program is started from the shell, the Workbench stays on show after it, until the shell ends.

With `--rootless`, or `rootless_mode = true` in the `[display]` section of `config.ini`, the Workbench screen is hidden and each window on it is a host window of its own; `--screen` overrides the setting for one run. Screens that programs open have one host window each. This mode has known faults: windows can be misplaced or show too much ([roadmap.md](roadmap.md), Phase 263).

Sound: `[audio] enabled = false` (or `LXA_AUDIO=0`, or `--no-audio`) mutes lxa's host sound output; the emulated audio hardware keeps running, so programs behave the same. Precedence: command line > `config.ini` > `LXA_AUDIO` > default. The interactive `lxa` plays sound by default; liblxa (the test drivers, `pylxa` and the RDD twin/mass runners) is silent unless `LXA_AUDIO=1` or `[audio] enabled = true`.

Clipboard: text copied in an Amiga program that uses clipboard.device can be pasted in Linux programs, and the other way round (tried with Devpac 3, MaxonBASIC and EdWord). Console windows cannot copy and paste yet. `[clipboard] enabled = false` (or `LXA_CLIPBOARD=0`, or `--no-clipboard`) keeps them apart; what is converted and the limits are in [doc/configuration.md](doc/configuration.md).

Paula's four channels sound whether a program uses audio.device or writes the registers itself. As on the Amiga, channels 0 and 3 are on the left and 1 and 2 on the right; with headphones, `[audio] separation = 60` (percent, default 100) mixes the sides a little. The sound comes about 45 ms after the program made it, plus what the sound card adds. `--audio-file <path>` (or `LXA_AUDIO_FILE`) writes the same mix to a WAV file, 48 kHz stereo, and opens no sound device; it works with sound muted too, and on the virtual clock the same run gives the same file. The file starts with the first sound.

### Keyboard and Mouse

A key is passed on by its position on the keyboard, and the Amiga keymap decides which character it gives, as on a real Amiga. The host's own layout plays no part: with the default keymap the keys follow the US layout, whatever is printed on them (on a German keyboard the key marked Z types `y`). `SetKeyboard <name>` in the lxa Shell, or `ENV:Sys/input.prefs`, selects another Amiga keymap (from `DEVS:Keymaps`).

| Host key | Amiga key |
|---|---|
| Right Ctrl, Menu key, right Super/Windows key | Right Amiga (menu shortcuts); other keys by `right_amiga`, see below |
| Left Super/Windows key | Left Amiga; other keys by `left_amiga` |
| Left Ctrl, and Caps Lock where the desktop makes it a Ctrl key | Ctrl |
| Left Alt, right Alt/AltGr | left Alt, right Alt |
| Caps Lock | Caps Lock, on and off as on the host |
| Insert (or Help) | Help |
| Delete, Backspace, Esc, Tab, cursor keys, F1-F10 | the same |
| Numeric keypad | keypad; always digits, Num Lock has no effect |
| key left of Z (ISO keyboards) | international key 0x30 (`<` `>`) |
| `\` key, also where it sits beside Return | `\` (0x0D) |

- **Choosing the Amiga keys**: for a keyboard without Windows and Menu keys, or a desktop that needs Right Ctrl itself, name other keys in `~/.lxa/config.ini`. The names and rules are in [doc/configuration.md](doc/configuration.md#keyboard).

  ```ini
  [keyboard]
  right_amiga = ralt
  left_amiga = f11
  ```

- The Amiga has no F11, F12, Home, End, Page Up, Page Down and Num Lock; these do nothing unless you make them Amiga keys. The keypad's `(` and `)` need a keyboard that has them.
- The host's desktop may keep the Super keys and some Alt combinations to itself.
- A screen's depth gadget (top right) sends it behind the others; left Amiga N brings the Workbench to the front, left Amiga M sends the front screen to the back.
- A held key repeats at the host's rate.
- The right mouse button opens the menus, the middle one is passed on, others do nothing.
- Esc goes to the program. To quit lxa, close its window: that ends lxa at once, **without asking the program, so save your work first**. With `--rootless`, closing the last window does, and so does closing the window of a whole Amiga screen; while several Amiga windows are open as host windows, closing one is the click on its close gadget.

Examples:

```bash
lxa --assign APPS=../lxa-apps --assign Cluster=/path/to/Cluster APPS:Cluster2/bin/Cluster2/Editor
lxa --assign LIBS=/path/to/base/libs --assign-add LIBS=/path/to/override/libs SYS:System/Shell
```

### Examples

```bash
# Interactive Shell
lxa

# Run a program
lxa myprogram

# An assign for one run
lxa --assign Work=/path/to/work myprogram

# Debug mode
lxa -d -v myprogram
```

## Implemented Features

### AmigaOS Libraries

- **exec.library**: Memory management, multitasking, signals, messages
- **dos.library**: File I/O, locks, directories, processes, pattern matching (including `(a|b)` alternation), `SetFileSize`, `SetFileDate`, `ExAll`, `MakeLink`, `ReadLink`, `InternalLoadSeg`, `NewLoadSeg`, `RunCommand`, `GetSegListInfo`, CON:/RAW: handler, assign-backed `DeviceProc()`/`GetDeviceProc()` coverage
- **utility.library**: Tag lists, hooks, utility functions including direct regression coverage for tag-list cloning/filtering/mapping, pack/unpack helpers, named-object namespaces, date conversion helpers, 32-bit math helpers, `HookEntry`-driven hook dispatch, and unique ID generation
- **graphics.library**: BitMap, RastPort, drawing primitives (WritePixel, Draw, RectFill, ScrollRaster, AreaFill, pixel arrays), palette/pen matching coverage via `ObtainPen()`/`ObtainBestPenA()` regressions
- **intuition.library**: Screen/window management, IDCMP input (SIZEVERIFY, MENUVERIFY, REQSET/REQCLEAR, DELTAMOVE), gadgets, menus, EasyRequest, BOOPSI (icclass/modelclass/gadgetclass, ICA_TARGET/ICA_MAP inter-object communication)
- **gadtools.library**: GadTools gadgets (buttons, strings, checkboxes, cycles, sliders with rendered live level values, MX), menu layout helpers, and IDCMP/refresh wrapper coverage
- **asl.library**: File, font, and screen mode requesters, including public `AllocAslRequestTags()`/`AslRequestTags()` varargs entry-point coverage
- **locale.library**: Locale management, `.catalog` loading and lookup, character classification/case conversion, `StrConvert`/`StrnCmp`, FormatDate, FormatString, ParseDate
- **keymap.library**: Default-keymap queries/updates plus `MapRawKey()` / `MapANSI()` translation coverage, including dead-key and string-sequence handling
- **diskfont.library**: Font loading from `FONTS:` bitmap `.font` files, including proportional and multi-plane color bitmap fonts, covered `NewFontContents()` / `DisposeFontContents()` helpers and diskfont control-tag queries, plus Phase 88 outline-font wrappers (`E*Engine`, `OpenOutlineFont()` / `CloseOutlineFont()`), font-file write helpers, and built-in charset metadata queries
- **mathieeesingbas.library**: IEEE single-precision basic math (12 functions)
- **mathieeedoubbas.library**: IEEE double-precision basic math (12 functions)
- **input.device**: Handler-chain management (`IND_ADDHANDLER` / `IND_REMHANDLER`), held-qualifier snapshots via `PeekQualifier()`, transient qualifier-bit preservation on injected events, repeat timing configuration, and direct event injection/dispatch coverage for `IND_WRITEEVENT` / `IND_ADDEVENT`
- **gameport.device**: Covered init/open/close/expunge lifetime semantics, controller-type and trigger query/set commands, `NSCMD_DEVICEQUERY`, pending `GPD_READEVENT` requests with `AbortIO()`, and hosted mouse-event delivery through the shared input stack
- **keyboard.device**: Covered `CMD_CLEAR`, `KBD_READEVENT`, `KBD_READMATRIX`, reset-handler registration/acknowledgment, per-open read queues, shared Intuition/raw-key event capture, and current key-matrix snapshots aligned with the hosted input stack
- **narrator.device**: Hosted speech-request validation with default V37 parameters, phoneme-stream write handling, generated mouth/word/syllable sync events for `CMD_READ`, and flush/reset coverage for translator-driven speech workflows
- **parallel.device**: Hosted shared/exclusive open semantics, `PDCMD_QUERY` / `PDCMD_SETPARAMS`, loopback-backed `CMD_READ` / `CMD_WRITE`, start/stop/flush/reset handling, and pending-read abort coverage
- **ramdrive.device**: Hosted in-memory `RAD:`-style block storage with `CMD_READ` / `CMD_WRITE` / `TD_FORMAT`, trackdisk-compatible geometry/status queries, ETD change-count validation, and `KillRAD()` / `KillRAD0()` coverage
- **scsi.device**: Hosted `HD_SCSICMD` support for core SCSI-direct commands (`INQUIRY`, `REQUEST SENSE`, `MODE SENSE(6)`, `READ CAPACITY`, `READ/WRITE` 6/10/12, and sync/cache no-ops), encoded unit validation, per-unit logical block storage, and autosense/check-condition coverage
- **console.device**: Terminal I/O with CSI escape sequences, keyboard input, `CONU_LIBRARY` access, and covered keymap command/query support
- **trackdisk.device**: Hosted `.adf`-backed sector I/O (`TD_READ` / `TD_WRITE` / `TD_FORMAT` / `TD_SEEK`, plus `ETD_*` variants and raw track `TD_RAWREAD` / `TD_RAWWRITE`) with geometry/status support, classic error handling, covered `TD_ADDCHANGEINT`/`TD_REMCHANGEINT` request lifetime semantics, and abort coverage
- **rexxsyslib.library + ARexx**: rexxsyslib.library (disk library), `SYS:System/RexxMast` and the `SYS:Rexxc` commands (`rx`, `hi`, `ts`/`te`, ...); the interpreter `SYS:System/ARexx` is Regina REXX (LGPL) with ARexx error numbers, built-ins, the Library List, function hosts, the clip list and host-port commands as on AmigaOS 3.1
- **audio.device**: Channel allocation, timed `CMD_WRITE` playback, `ADCMD_SETPREC` / `ADCMD_PERVOL` / `ADCMD_FINISH` / `ADCMD_WAITCYCLE`, and end-of-sample audio interrupt delivery

### System Commands

Built-in C: commands with full AmigaDOS template support:
- **DIR** - List directory contents
- **TYPE** - Display file contents
- **COPY** - Copy files and directories
- **DELETE** - Delete files and directories
- **MAKEDIR** - Create directories
- **RENAME** - Rename files
- **PROTECT** - Set file permissions
- **LIST** - Detailed directory listing
- **ASSIGN** - Manage drive assignments
- **And more...**

### Shell Features

- Interactive prompt with line editing
- Script execution (Execute API)
- Control flow: IF/ELSE/ENDIF, SKIP/LAB
- Built-in commands: ECHO, CD, PATH, PROMPT, ALIAS
- Argument parsing with ReadArgs

## Documentation

- **[Architecture](doc/architecture.md)** - Internal design and components
- **[Building](doc/building.md)** - Detailed build instructions
- **[Configuration](doc/configuration.md)** - Configuration guide
- **[Testing](doc/testing.md)** - Testing guide for developers
- **[Developer Guide](doc/developer-guide.md)** - Development workflow and standards
- **[AGENTS.md](AGENTS.md)** - AI agent development guidelines
- **[roadmap.md](roadmap.md)** - Project roadmap and status
- **[CHANGELOG.md](CHANGELOG.md)** - What changed in each version

## Current Status

**Version 0.17.0**: lxa has a font, gadgets and mouse pointers of its own; AmigaOS's can be loaded from your own Amiga ([doc/look.md](doc/look.md)). Nine programs of the [gallery](doc/apps.md), among them AmiBlitz 3.15, DICE-nx, Directory Opus 5 and the demo version of PageStream, match AmigaOS 3.1 in tests of whole workflows (edit, compile, run, save, reload and the like). lxa is developed against a real AmigaOS 3.1 reference system, and automated tests compare windows, gadgets, texts and saved files with it. They compare pictures, too, with AmigaOS 3.1's font and gadgets loaded, because lxa's own look is a different one. Other applications are at different stages; [apps/compat.yaml](apps/compat.yaml) has their ratings.

- [CHANGELOG.md](CHANGELOG.md) - what changed in each version; [doc/releases](doc/releases) has the notes of the releases
- [roadmap.md](roadmap.md) - detailed status and future plans

## Known Limitations

- Machine: the A4000/040 of the reference is emulated (68040 with FPU, no MMU; AGA chipset; 2 MB chip, 8 MB fast and 16 MB Zorro III RAM). The 68040 MMU and the A4000 gate arrays (Ramsey, Gary) are not emulated.
- Third-party libraries, such as reqtools.library or MUI, are not part of lxa. A program that does not bring its own along needs them in a drawer `libs` beside it or in `~/.lxa/System/Libs`; lxa names the well-known ones that a program asks for in vain, and the others when it fails ([doc/configuration.md](doc/configuration.md#libraries-that-amigaos-does-not-have)).
- `amigaguide.library` is lxa's own and shows no texts yet: it opens, but its functions fail, so the on-line help of many programs does not come up (Phase 254).
- RTG: enabled per run (`--rtg`, `LXA_RTG=1`, `config.rtg`). `Picasso96API.library` and `cybergraphics.library` are lxa's own.
- Networking: Not implemented.
- Display hardware: a program's own copper list is not shown (Phase 256), so programs that make their picture that way show nothing on a native screen.
- Audio: Paula's channels are modeled sample by sample, but audio.device answers a finished write up to 20 ms late (Phase 265).

## Troubleshooting

### "lxa.rom not found"

**Solution**: Specify ROM path (`lxa.rom.map` has to be beside the ROM):
```bash
lxa -r /path/to/lxa.rom myprogram
```

Or install lxa, which puts the ROM where the program finds it ([doc/building.md](doc/building.md#2-build-and-install)):
```bash
make -C build install
```

### Commands not found in Shell

The first run copies them from lxa's data directory to `~/.lxa/System`. **Solution**: if lxa does not find that directory, name it:
```bash
LXA_DATA_DIR=/usr/share/lxa lxa
```

### Case sensitivity issues

lxa handles case-insensitive Amiga paths automatically. If experiencing issues, enable debug mode:
```bash
lxa -d myprogram
```

See documentation for more troubleshooting tips.

## Development

### Running Tests

```bash
ctest --test-dir build --output-on-failure --timeout 60 -j16
```

Tests of applications that are not installed are skipped, and so are the comparisons with AmigaOS 3.1 whose captures are missing: all pictures of AmigaOS 3.1 and all captures of programs that are not freely licensed are kept outside of the repository ([doc/rdd-snapshot.md](doc/rdd-snapshot.md)).

### Code Coverage

```bash
cmake -S . -B build-cov -DLXA_COVERAGE=ON
make -C build-cov -j$(nproc)
make -C build-cov coverage
firefox build-cov/coverage/index.html
```

### Contributing

Contributions welcome! Please:
1. Read [doc/developer-guide.md](doc/developer-guide.md)
2. Write tests for new features (target 100% coverage)
3. Follow coding standards in [AGENTS.md](AGENTS.md)
4. Update documentation



## Project Information

### What is lxa?

lxa (Linux Amiga) is an emulation layer that runs AmigaOS programs on Linux without requiring a full Amiga system. Think of it as **WINE for Amiga** — it translates AmigaOS system calls to Linux equivalents on-the-fly.

The strategic goal is to become a **development platform for Amiga software on Linux**: productivity apps (Wordsworth, Amiga Writer, PageStream), IDEs (Storm C, BlitzBasic 3), and GUI toolkit applications (MUI, ReAction) should all run and be testable on commodity hardware. Because lxa targets OS-compliant applications only, it can use RTG (Retargetable Graphics) via Picasso96 rather than emulating ECS/AGA chip registers — enabling full true-color displays at any resolution.

**How it works:**
- Emulates the Motorola 68000 CPU (via Musashi)
- Implements AmigaOS libraries (exec.library, dos.library, graphics.library, intuition.library, etc.)
- Maps Amiga filesystem calls directly to Linux (WINE-like approach)
- Provides preemptive multitasking and message passing
- RTG display via Picasso96 (`Picasso96API.library`) on SDL2 — no chip-register emulation needed

### Architecture Highlights

- **No hardware emulation** — Direct Linux I/O, no floppy/hard drive emulation
- **RTG-first display** — Picasso96 for true-color at arbitrary resolution; ECS planar modes supported for legacy apps
- **Case-insensitive VFS** — Amiga paths work on Linux filesystem
- **Native performance** — Most operations run at native speed
- **Fully preemptive** — Timer-driven task switching at 50Hz

See [doc/architecture.md](doc/architecture.md) for technical details.

## License

lxa's own code is under the MIT License - see [LICENSE](LICENSE) for details. So is its artwork: the font, the images of gadgets and menus and the mouse pointers in `src/look/default.look`. lxa does not contain the original look of AmigaOS 3.1; [doc/look.md](doc/look.md) shows how to save it on your own Amiga.

Some parts are third-party code under other licenses and are **not** MIT licensed: the Regina REXX interpreter that lxa uses for ARexx (`src/regina/`) is under the LGPL, and the FPU and MMU of the CPU emulation with SoftFloat (`src/lxa/m68kfpu.c`, `m68kmmu.h`, `softfloat3/`) under the 3-clause BSD license. [share/lxa/THIRD-PARTY.md](share/lxa/THIRD-PARTY.md) lists all of them with their terms and origin.

Before you pass on a built lxa, look at the open points in that list.

Amiga and AmigaOS are trademarks of their respective owners. lxa is an independent project, not affiliated with or endorsed by them. Other names belong to their owners.

## Contribution Areas

We welcome contributions! Priority areas:
- **RTG / Picasso96**: the remaining divergences on the RTG Workbench recorded in goldens (Phase 287)
- **GUI toolkits**: MUI and ReAction/ClassAct hosting support (Phases 141–142)
- **Productivity app coverage**: Wordsworth, Amiga Writer, PageStream, Storm C, BlitzBasic 3 drivers
- **AmigaOS library completeness**: filling gaps in existing exec/dos/graphics/intuition implementations
- **Test coverage**: new host-side GTest drivers for untested apps
- Command-line tool enhancements

Please read [doc/developer-guide.md](doc/developer-guide.md) before contributing.

## Acknowledgments

- **Musashi** - 68000 CPU emulator by Karl Stenerud
- **bebbo/amiga-gcc** - m68k AmigaOS cross-compiler
- **AROS** - Open-source AmigaOS implementation (reference)
- AmigaOS community for documentation and support
