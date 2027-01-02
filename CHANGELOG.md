# Changelog

Newest version first. Phase numbers refer to [roadmap.md](roadmap.md).

## Unreleased

- **Commercial programs**: the page of [applications](doc/apps.md#other-programs) says how well 29 programs run that are not free, or are other versions of free ones, and what differs from AmigaOS 3.1: among them Final Writer, Deluxe Paint V, PageStream 2.1 and KickPascal. It has no pictures of them and no addresses.
- **Several lxa on one computer** each use their own files: the ROM and the system files come from `share/lxa` beside the program. Before, an older lxa in `/usr` or `/usr/local` filled `~/.lxa` with its files for a newer one elsewhere. An installation can be moved to another directory, and a `lxa.rom` in the current directory no longer counts ([doc/building.md](doc/building.md#2-build-and-install) has the order). A `lxa.rom` in the directory that `LXA_DATA_DIR` names is used now, and one in `~/.lxa` or `LXA_PREFIX` only when no installation has one; each needs its `lxa.rom.map` beside it, and `rom_path` in `config.ini` still goes before all.
- **SysInfo** works on all its pages, and so does its benchmark. It finds the clock, the AGA chips and the revisions of Ramsey and Gary as on an A4000 (probes `exec/chipids`, `exec/battclock`). It is on the page of [applications](doc/apps.md), rated silver.
- **battclock.resource**: programs read the time of the host there; what they write counts until lxa ends and never changes the host's clock.
- Resources and the devices in the ROM have the versions of AmigaOS 3.1, keymap.resource is in the list of resources, an empty floppy drive reports its size, and `SysBase` is in fast memory, at 3.1's address (probes `exec/resourcelist`, `exec/romdevvers`, `dos/emptydrive`, `exec/execbase`).
- **File handles have a real buffer**, as on AmigaOS 3.1: `fh_Buf`, `fh_Pos` and `fh_End` tell where it is and what is in it, and a program's arguments are in the one of `Input()`. Aztec C's make, programs that use Manx' `fexecv()`, and arp.library's `SyncRun()` put a command line there for the program they start; before, they wrote over low memory, or the program got no arguments (probe `dos/inputbuf`). `UnGetC()` can put back more than one character, and `SetVBuf()` takes the sizes that 3.1 takes.
- **AmigaBASIC** hears the keyboard and its menus: programs can be written, run, saved and loaded. Its tasks have the type 0, and signals to such tasks were left out (probe `exec/tasktype`).
- A window keeps its reply port until it is closed, as on 3.1. Programs with BGUI answer messages after `ModifyIDCMP(0)`; before, each answer wrote into memory that was free (probe `intuition/lateportreply`).
- **Two programs with one file handle**: the arguments of `CreateNewProc()` come into the input when the new process starts, and at its end only they go, as on 3.1. A line that is typed for one program is not lost when another one uses the same console meanwhile, and neither is output or an argument line that comes while a console is still writing; before, they could be (probe `dos/inputbuf`, test `dos/sharedhandle`; AmigaOS 3.1 loses them).
- On the virtual clock multiplications and divisions take as long as on a 68040.
- **AmiBlitz3**: a program that is started with "Compile & Run" has its console window; before, it was missing now and then. (Typing in the very moment the program starts can still do that.) While a window closes, moves or changes its size, no IntuiTick comes, as on 3.1 (probe `intuition/ticklock`), but for when menus or the frame of a dragged window are shown.
- **GadToolsBox 3**: the buttons of the tool bar have their pictures. Programs can put images of their own into the gadgets of gadtools.library, and a screen that is opened like the Workbench but in another mode has the borders and menus of that mode (probes `gadtools/ownimage`, `intuition/likewb`). Scrollers and sliders have the pens of their window (probe `gadtools/winpens`).
- `DrawImage()` and `DrawImageState()` leave the RastPort as it was, and its pattern, mode and style change nothing about a frame or a GadTools image, as on 3.1 (probe `gadtools/imagestate`).
- **AIDE**, the editor of ACE BASIC: the labels of its buttons are black, not white, and its radio buttons stand in their places (probes `gadtools/ownimage`, `gadtools/mxspacing`).
- **SnoopDos**: the headings in its Functions window are no longer cut off. `GTTX_Clipped`, `GTTX_FrontPen`, `GTTX_BackPen` and a new `GTNM_Format` work in gadgets that show a text or a number (probe `gadtools/textclip`).
- **Large disks**: `Info()` tells of 2 GB at most, in blocks of 512 bytes. BeckerText II and other programs calculate the free bytes in 32 bits; on some larger disks they refused to save for lack of room (probe `dos/infosize`). The command `Info` and the list of disks in the file requester of asl.library show no more than that, too.
- The command `Info` rounds as on 3.1, and a full disk is 100% full (probe `dos/infofull`).
- **BeckerText II**: the numbers of the ruler are no longer bold after a document was loaded. `SetFont()` ends bold, italic and underlined, as on 3.1 (probe `graphics/setfont`).
- **Art Department Professional**: the operators Twirl and Text_Visual work as on AmigaOS 3.1; before, they stood still. They need req.library, which is not part of lxa; without it ADPro says "Error in module", as on 3.1.
- `CreateNewProc()` with `NP_Cli` gives the new process the command name of `NP_CommandName`, or else the creator's; before, the name was empty. Programs made with SAS/C that were started this way overwrote memory (probe `dos/cliname`).
- **The shell**: `Status` of another shell shows internal commands that wait, such as `Ask`, and "No command loaded" when a command has ended; before, the last one stayed (probe `dos/shellname`).
- `ActivateWindow(NULL)` does nothing, as on 3.1; before, no window was active after it (probe `intuition/activatenone`).
- **Copper lists of programs**: `UCopperListInit()` called again with more instructions gives the list a larger buffer; before, the instructions were written over its end. `FreeVPortCopLists()` and `CloseScreen()` free a program's list, as on 3.1 (probe `graphics/coplist`).
- lxa no longer crashes when a program asks for a library or device with an address as its name where no memory is, and the message about a missing library no longer names the shell's drawer when a helper of a command asked for it.
- **For developers**: `src/alib` has the functions of Commodore's amiga.lib (`NewList()`, `CreatePort()`, `DoMethod()`, `HotKey()`, memory pools, ...) under the MIT License, for any Amiga program ([src/alib/README.md](src/alib/README.md)). lxa's own programs, samples and tests use them; nothing of the cross-compiler's `libamiga.a` is linked any more.
- Twelve example programs in `samples/` with Commodore's copyright line are replaced by lxa's own, and so are 21 that were adapted from examples of the ROM Kernel Reference Manual. They are only used by the tests. Nine more of those, which nothing used, are gone. None of them has been installed since 0.16.1.
- **MultiView** of AmigaOS 3.1 shows pictures, with the file's name as its title; before, its window stayed empty and was called "Loading..." (probes `datatypes/sync`, `utility/tags`).
- `DTM_FRAMEBOX` with `FRAMEF_SPECIFY` writes nothing into the program's `FrameInfo`, as on 3.1; before, it overwrote memory when the program had left the pointer unset (probe `datatypes/window`).
- commodities.library adds its input handler once. Before, it did so twice: lxa's input.device ignored the second time; on an Amiga the machine stood still. When a program adds the same handler twice, which stops an Amiga, the log says so (probe `commodities/onehandler`).
- **lxa's libraries on other systems**: asl, commodities, datatypes, diskfont, iffparse, locale and clipboard.device can be used on an Amiga with Kickstart 3.1 and on [OpenKick](https://github.com/lainejones/OpenKick), a free Kickstart. diskfont needs a 68020. Libraries and devices that are nothing without lxa refuse to open there; before, many calls were an illegal instruction.
- **Correction to 0.17.0**: its `THIRD-PARTY.md` says that nothing in an installation contains any of `libamiga.a`, a file of unknown terms. `SYS:Tools/SaveLook`, once built, did: the calls of libraries. The release itself was source only, so lxa passed on no such program; an installation made from it has one.

## 0.17.0

lxa has a font, gadget images and mouse pointers of its own; those of AmigaOS 3.1 are no longer part of it, and you can bring them from your own Amiga. The window with the Amiga screen shows the mouse pointers of Amiga programs. `System()` runs all lines it gets, and the shell treats backticks, redirections and the line ends of DOS as 3.1 does.

- **lxa has a look of its own.** The fonts topaz 8 and 9, the images of windows, gadgets and menus and the mouse pointers are drawn for lxa and under its MIT license; before, they were AmigaOS 3.1's. Some letters still look the same (`doc/third-party-code.md` has the numbers). All sizes are the same, so windows, gadgets and texts are where they were. An update brings the new look; your settings and files in `~/.lxa` stay.
- **The original look** comes from your own Amiga: `SYS:Tools/SaveLook`, run there or in an emulator, saves it into a file, and `lxa --look original.look`, `LXA_LOOK` or `look` in the section `[display]` of `config.ini` uses it ([doc/look.md](doc/look.md)).
- colorwheel.gadget has a knob of lxa's own, whatever the look.
- **Mouse pointers** of Amiga programs are shown in the window with the whole Amiga screen: a paint program's cross hair, a text pointer, the busy pointer, and also the bar in Deluxe Paint V's pointer while it loads a file. Which one, its place, size and colors follow AmigaOS 3.1 (probes `intuition/pointer*`, `rtg/pointer`), and it grows with the window. While the debugger waits, and when a program that hides its pointer has crashed or ended (also one started from lxa's shell), you have your desktop's. The default one comes from the look or from `ENV:Sys/pointer.prefs`. `pointer = host` in the section `[display]`, `LXA_POINTER=host` or `--pointer host` keeps your desktop's pointer; `--rootless` always has it ([doc/configuration.md](doc/configuration.md#display)).
- `WA_Pointer`, `WA_BusyPointer` and `WA_PointerDelay` work in `OpenWindowTags()`, too, and `WA_PointerDelay` waits as on 3.1. `SetWindowPointer()` leaves the window's fields alone. `POINTERA_WordWidth` and the resolutions of `pointerclass` count.
- **`System()` and `Execute()` with several lines** run all of them; before, only the first. An error ends them, as in a command file. `System("")` no longer reads commands from the input, `cli_Background` is 0 in what a synchronous `System()` starts, and in command files a `+` at the end of a line continues it (probe `dos/syslines`). `System("")` returns at once, also when the input is a console window (probe `dos/sysempty`).
- **Commands in backticks** (`` Echo "`Date`" ``) run in a shell of their own, as on 3.1. When the command fails, its output is printed, neither the line nor those behind it run, and its return code comes back; before, lxa went on and returned 0. Only the first pair of a line counts (probe `dos/backticks`). Without `T:` a line with backticks runs as it is written, and without memory it fails with 10. A redirection in backticks belongs to the whole line, except after `Run`, `Alias`, `Set` and `SetEnv` or an alias of these (probe `dos/shellalias`), and its file name ends at a blank: `` Echo [`Echo one >T:e`] `` runs nothing in backticks and makes a file with the name `` e`] ``, as on 3.1; put a blank behind the name, or the name in quotes (probe `dos/backtickfiles`). What the backticks yield is text, also behind an alias: a `>` in it makes no file (`dos/shellalias`), except after `Set`, `SetEnv`, `Alias` and `Run`, which read the line once more.
- **Command files** can start each other as deep as they like; before, the 17th was left out without a word (probe `dos/nested`).
- `Set`, `SetEnv`, `Unset`, `UnSetEnv` and `UnAlias` take a redirection only right behind their name, as on 3.1; a later `>` is part of the text, and for the last three one argument too many. `Set name` and `SetEnv name` without a value do nothing. The blanks around a redirection stay in the arguments, but for one behind the file name (probe `dos/shellredirect`).
- **The shell**: `Skip` to a label that is not there returns 10 instead of 20, and commands get the spaces at the end of their line. A carriage return is a character like any other, so command files with the line ends of DOS fail as on 3.1; before, lxa left it out.
- **Debugger**: a Ctrl-C at its prompt always reaches the program, also one that ends right away. Before, a short program could be over first.
- `SetPrefs()` changes the colors of the Workbench and of new screens, as long as there are no palette or pointer preferences.

## 0.16.1

A maintenance release. The clipboard shared with the host is more reliable, floating-point math is closer to Motorola's manuals, up to 125 lxa at once no longer overwrite each other's temporary files, and req, reqtools, powerpacker and bgui.library are not part of lxa any more: many programs bring their own copy. More parts with unclear or unsuitable terms were replaced or removed; a few points are still open.

- **Libraries by others** are no longer part of lxa: req.library, reqtools.library, powerpacker.library and bgui.library with its gadget classes. A program finds its own in the drawer `libs` beside it, as before, and those for all programs in `~/.lxa/System/Libs`. When a program asks in vain for arp, bgui, powerpacker, req or reqtools.library, lxa names the two places and the package on Aminet. Other missing libraries are named with their places when the program returns 10 or more or crashes; before, that took 20 and there were no places. Nothing is said about a library that the program finds elsewhere later. For devices, classes and lxa's own libraries in too high a version it stays as it was: `could not open ...` at 20 or more ([doc/configuration.md](doc/configuration.md#libraries-that-amigaos-does-not-have)).
- **The example programs** (`SYS:Samples`) are not installed any more.
- **Updating**: `make install` and the first start of the new version remove nothing. An older installation keeps `Libs/req.library`, `reqtools.library`, `powerpacker.library`, `bgui.library`, `Libs/gadgets/bgui_bar.gadget`, `bgui_layoutgroup.gadget`, `bgui_palette.gadget`, `bgui_popbutton.gadget`, `bgui_treeview.gadget` and the drawer `Samples`, below `share/lxa/System` and in `~/.lxa/System`; they go on working. [doc/building.md](doc/building.md#over-an-older-version) has more.
- **Several lxa at the same time** have different addresses, for up to 125 at once of one user; more start, too, but may share one. Before, already two could have the same, as under `make -j`, and compilers that name temporary files after an address overwrote each other's.
- **Packages**: `make install DESTDIR=...` puts all files below that directory; the ROM and some commands went to the prefix itself.
- A drive or assign `LIBS` in the configuration file is no longer hidden when the program has a drawer `libs`.
- **Building** needs GNU readline no longer, and SDL2_mixer is not linked any more. The debugger (`-b`, `-d`) reads its commands as the terminal hands them over, so the cursor keys and the list of earlier commands are gone.
- **Clipboard on X11**: when a Linux program had copied just before an Amiga program did, or was slow, the next paste on Linux could be empty. The Amiga program's text stays now.
- **Clipboard on Wayland**: when a Linux program had copied just before an Amiga program did, the next paste on Linux could give a few bytes of lxa's memory instead of the text. A Linux program that reads slowly gets all of a long text now, and lxa no longer waits for the compositor when an Amiga program copies.
- **ARexx**: Regina's parts under the GNU General Public License are gone; what is left is under the Library one. [THIRD-PARTY.md](share/lxa/THIRD-PARTY.md) lists what the cross-compiler adds to the Amiga programs, with the terms.
- **FPU**: new, from MAME's present source with Berkeley SoftFloat 3e, both under the 3-clause BSD license, in place of files without a clear one. Results in extended precision are the same. Now as in Motorola's manuals:
  - The precision set in the FPCR and the instructions of the 68040 that round (`FSADD`, `FDMUL`, ...) give single and double precision; before, all results stayed extended. `FSGLMUL` and `FSGLDIV` round to single precision, and `FMOVECR` rounds its constants.
  - `FMOVE` to a byte or word gives the largest number when the value is too large; before, the upper bits were cut off.
  - `FCMP` compares infinities, and very large numbers of different sign, correctly. `FSCALE` is right with infinities and large factors. An operation on a NaN returns that NaN.
  - Packed decimal numbers are rounded correctly in all 17 digits; a large number with a negative k-factor could crash lxa.

## 0.16.0

The first release with a source archive. Nine free programs and demo versions, from AmiBlitz 3.15 to PageStream 2.22, give the same results as on AmigaOS 3.1 in tests of whole workflows; the [app gallery](doc/apps.md) shows them. New are sound, a clipboard shared with the host, Amiga keys of your choice, and a Workbench of 640x512 pixels in 8 colors. The file requester, menus, requesters, console windows and the shell follow 3.1 in many more details, and much is drawn faster.

- **The whole Amiga screen in one host window** is the default now, as `--screen` showed it before. Who wants the old way, a host window for each window on the Workbench, uses `lxa --rootless` or `rootless_mode = true` in `config.ini`. Earlier versions wrote that line into every new `~/.lxa/config.ini`: lxa switches exactly its own line off once and says so; one that you wrote stays and counts. Programs without a window need no display, as before.
- **Releases**: `lxa --version` prints the version. [doc/building.md](doc/building.md) lists all packages that a build needs, and lxa builds from an unpacked archive without git; SDL2 and the header files of readline are asked for at the start. `tools/release.sh` makes a release ([doc/releasing.md](doc/releasing.md)).
- **Asm-Pro 1.23** (open source), an assembler for the 68000 to 68060 with its own editor and debugger, runs like on AmigaOS 3.1: every compared picture and every assembled program is the same, and it assembles itself byte for byte (goldens `ASMPro1.23/*`). `rdd play ASMPro1.23` starts it with an example in its drawer `sources`. Version 1.17 is no longer in the public list.
- **Console windows** (`CON:`, `RAW:`) take all options of AmigaOS 3.1: with AUTO the window opens when something is written or read, with WAIT it stays until the user closes it (close gadget or Ctrl-\), also after the program has ended, and lxa stays with it; SCREEN, WINDOW and ALT work, and sizes that are missing, negative or too large count as on 3.1 (probes `dos/con*`). So the output of Directory Opus 5's "Execute Command..." can be read (golden `DirectoryOpus5/workflow-dopus5-commands`).
- **Text in console windows** appears faster than on AmigaOS 3.1: full lines 15 times faster than before, when they took four times as long as there, short ones 3 times. `Text()` and `BltTemplate()` are faster for every program (probes `graphics/textclip`, `console/runs`).
- A program that waits for input in a console window goes on when the user closes it, at any priority (probe `dos/conwaitgo`).
- **SysInfo** and other programs that wait for the time-of-day counter of CIA-A no longer hang: it counts the frames (probe `exec/ciatod`).
- **The shell**: the name of a drawer, `/` or `Work:` changes the current directory. `nosuch >NIL:` says "Unknown command" and makes no file; a redirection that cannot be opened is reported with the command's name. `CD ?` asks, `Echo ... TO file` writes to a file, `Run` tells the right number, and at the prompt there is no "failed returncode" any more (`tests/shell_parity/drawers`, `redirect`, `prompts`, golden `ShellWindow/shellwindow`).
- **Programs go on while the shell waits at the terminal**: before, all of lxa stood still until the next line was typed, also the windows of programs started with `Run`.
- `Open()` and `LoadSeg()` find a file whose name has a slash at its end, as on 3.1 (probe `dos/slashfile`). `CreateDir("x/")` makes no drawer, and `Rename()` and `Open()` treat such names as 3.1 does, in RAM: and on disks (probe `dos/slashnames`).
- **ZipWindow()** follows the window's limits only when it has a sizing gadget (probe `intuition/zipbox`).
- **Debuggers**: programs can single-step others with the trace bits of the CPU, and `ILLEGAL` is an exception like any other; before, a program that ran into it could end lxa itself (probes `exec/trace`, `exec/illegal`). `Supervisor()` works in supervisor mode, too (probe `exec/supernest`).
- **The end of a process**: each one that ended took 6 bytes of the system stack with it, and one that ended while it was traced stopped lxa (probe `exec/taskend`). It ends in 3.1's order: `NP_ExitCode` is called while everything is still there, and only once (probe `dos/procend`). Its local variables and aliases are freed (120 bytes for each `System()` or `Execute()`), and so is the shell of an asynchronous `System()` (36 KB; probe `dos/climem`).
- **Local variables and aliases** of a program are there in the processes and shells it starts (`NP_CopyVars`, also for `System()`; probes `dos/copyvars`, `newshellvars`), but not in ARexx programs: an alias of the shell that started RexxMast does not change what `address command` runs (probe `rexx/rexxvars`). `GetVar()` returns the length, the `IoErr()` and the end of a text as 3.1 does (probe `dos/getvar`). `CreateNewProc()` without memory returns NULL and loses nothing (`Tests/Dos/CopyVarsMemory`).
- **Memory used up**: a program may take all memory there is, and lxa goes on. Before, `AllocMem()` gave away the memory in which interrupts have their stack, so a program's data was overwritten, 27 MB could be lost, or lxa crashed (probes `exec/allmem16`, `allmem8`, `allmemkind`). The memory's regions are where 3.1 has them, `AllocAbs()` and `AddMemList()` count in blocks of 8 bytes (probes `exec/memlist`, `memblocks`). `Delay()` waits and `Printf()` prints without memory, too, and `System()` calls `NP_ExitCode` when there is memory for its process, but not for the shell (probes `dos/printnomem`, `sysnomem`). An exit code still sees the CLI of its process.
- **Commands**: a drawer in one directory of `C:` no longer hides a command in the next, a file without the protection bit e is "not executable" and passed over for a better one, and a name with a slash is looked for only where it says (`tests/shell_parity/cassign`). `Which` shows only what the shell would run.
- **The path of a shell** is copied for the processes and shells it starts, or replaced with `NP_Path`, also in `System()`, as on 3.1 (probes `dos/childpath`, `dos/systags`). Before, both used the same list, and the first one to end freed it: after `Path RAM: ADD` and a `Run` lxa could hang or crash.
- **RexxMast** detaches itself, as on 3.1, so a script goes on after it without `Run`; a second one says "REXX server already active" and returns 20, and Ctrl-C does not end it. `address command` finds commands in the path of the shell in which `RX` runs, and for a program without a shell in the path that RexxMast was started with (probe `rexx/rexxdetach`).
- **System()** hands more of its tags on: `NP_CurrentDir`, `NP_WindowPtr`, `NP_ExitCode` and `NP_ExitData`. Commands get the default stack of its caller or `NP_StackSize`, and its process is called "Background CLI" (probe `dos/systags`). `NP_ExitCode` gets its arguments in D0 and D1, also from `CreateNewProc()`.
- The name of a process is a copy, so a program may build it on its stack (probe `dos/procname`).
- A program that takes its code out of `cli_Module` to go on in the background keeps it when the shell goes on; before, the shell unloaded it (probe `dos/climodule`).
- **Programs that detach themselves** with `CreateProc()` and keep the shell's CLI, as Asm-Pro does, no longer take it away from the shell when they end: the shell's next command crashed (probe `dos/sharedcli`).
- **RawDoFmt()** knows `%D` and `%U`, numbers with the country's separators, as with 3.1's locale.library: file sizes in reqtools' requesters read 188,272 (probe `exec/rdflocale`).
- **Window gadgets** have the size for the screen's resolution, also when a program writes to the screen's flags (probe `intuition/scrflags`). A gadget class that changes `rp_Layer` of the RastPort from `ObtainGIRPort()` no longer leaves a layer locked.
- **Devices in DEVS:**: `OpenDevice()` loads a device that is not in memory from `DEVS:` or the current directory, as on 3.1, so a program can bring its own (probe `exec/devlife`). clipboard, parallel, printer, serial and narrator.device are files there now; a `~/.lxa` made by an earlier version gets them at the next start. When `DEVS:` lacks one of them, lxa says where to copy it from. `CloseDevice()`, `RemDevice()` and running out of memory unload devices as on 3.1 (probes `exec/closedev`, `diskdevs`, `romdevs`); what was copied stays in the clipboard (probe `clipboard/expunge`). A `devs` drawer beside a program comes behind `DEVS:`, so Commodore's drivers on an old disk do not replace lxa's; when `DEVS:` itself has others, lxa says so.
- **The end of lxa**: a plain task that a device or library has left behind, and that nothing can wake any more, no longer keeps lxa running after the program has ended. Programs started with `Run` and other processes do, as before.
- **Crashes**: after a crash lxa no longer ends while a program waits for a CIA timer's interrupt or for its input handler.
- **Colors**: `SetRGB4()`, `SetRGB32()`, `LoadRGB4()` and `LoadRGB32()` leave 0 in D1, as on 3.1 (probe `graphics/rgb4regs`). Cluster2 loads only half of it for its next color, so one of its four was slightly too red.
- **Test harness**: goldens compare the colors of the screen with 3.1's, not only its pens; of 518 pictures one was wrong, the one of Cluster2.
- **Break** and **ChangeTaskPri** find the process with the number given, and say what 3.1's say (`tests/shell_parity/break`).
- **System libraries beside a program** (`libs` drawer) no longer replace lxa's own: Blitz Basic 2 and KickPascal 2 bring 1.3's diskfont.library, and Picasso96's own hung with `--rtg`. Libraries by others, such as reqtools.library, still come from the program first.
- **C:Stack** says and does what the shell's `Stack` does; without an argument it printed nonsense.
- **GFA-BASIC**: its demos of moving objects run as on 3.1, and it no longer crashes when a program's window closes (golden `GFABasic/workflow-gfabasic-demos`). `OpenDevice()` leaves A0 as the device does, `NewRegion()` sets the condition codes, and `SetRGB4()` takes numbers above 15 as 3.1 does (probes `exec/opendevregs`, `graphics/resultcc`, `rgb4wide`).
- **Clip regions** of a program no longer cut the title, frame and gadgets of its window, nor what a gadget class draws itself (probes `intuition/drawattrs`, `cliprender`): ProWrite shows its document's name and its scroll bars. A clip region changed during a refresh no longer lifts the limit to the damaged part (probes `intuition/cliprefresh`, `layers/clipchange`).
- **Requesters**: the gadgets of a plain `Request()` work: buttons, strings, sliders and gadget classes, with their help (probes `intuition/req*`). In GFA-BASIC a file can be chosen with the mouse now (golden `GFABasic/gfabasic-load`). A requester that does not fit is clipped to its window, as on 3.1.
- **GadTools**: Intuition draws the gadgets and GadTools their texts, levels and lines, as on 3.1, so a program's own text over them stays: the messages of reqtools.library have their text (probe `gadtools/generictext`). Underlined letters of MX gadgets, string gadgets higher than their font and the places of slider levels are 3.1's (probes `gadtools/underscore`, `strbox`, `levelarea`). ASM-One, Asm-Pro and FontView show 3.1's requesters.
- **Sliders**: a click beside the knob moves it exactly as far as on 3.1 (probe `intuition/proppage`).
- **Console windows**: a unit without a character map (CONU_STANDARD) no longer draws over what the program shows when its window is uncovered; in GFA-BASIC a loaded program had a hole where the requester had been (probe `console/stdrepair`).
- **Moving and sizing windows**: only a frame follows the pointer, as on AmigaOS 3.1, and the window moves or gets its size once, when the button is released; the menu button cancels. Before, a program had to redraw for every move of the pointer, which was slow. With `--rootless` the windows still follow the pointer.
- **Requesters**: the menus and menu keys of a window that shows a requester stay shut, as on 3.1 (probe `intuition/menureq`). AmigaWriter blocks itself now and then when it is sized while it lays out text, on 3.1 as well; the menu button then no longer stops the whole Amiga. A second press of the menu button opens the requester of `SetDMRequest()` (probe `intuition/dmrequest`), and `Request()`, `EndRequest()`, `OpenWindow()` and `CloseWindow()` wait while the menu button is held (probes `intuition/reqinput`, `menuheld`). While a gadget is held the menu button does nothing (probe `intuition/gadmenu`). A program that never answers `IDCMP_REQVERIFY`, `IDCMP_MENUVERIFY` or `IDCMP_SIZEVERIFY` no longer blocks input: the question ends after about 3.6 seconds, as on 3.1 (probe `intuition/verifytime`).
- **Input handlers** behind Intuition (priority 50 and below) get no keys, mouse or timer events, as on 3.1 (probes `intuition/draghandlers`, `input/chain`); IDCMP_MOUSEMOVE carries the code 0xff.
- **MakeLibrary()** returns NULL when there is no memory, instead of stopping lxa, and otherwise what the library's init function returned (probe `exec/makelib`).
- **DrawEllipse()** ends with every radius (probe `graphics/hugeellipse`); on 3.1 it does not with 32767.
- The shell prints one prompt after S:Startup-Sequence, not two.
- **PageStream 2.22** (demo version from its publisher, cannot save), a desktop publishing program with columns, drawing tools and outline fonts, runs like on AmigaOS 3.1: laying out a leaflet, all its typefaces, hyphenation, drawing and a newspaper page with a picture give the same picture in every compared step (goldens `PageStreamDemo2.22/*`). `rdd play PageStreamDemo2.22` starts it.
- **AreaEnd()** is up to 40 times faster (a page of 280x480 pixels: 60 ms, before 2400), so programs that fill large areas redraw much sooner (probe `graphics/areatime`), and its edges are 3.1's to the pixel (probe `graphics/polygons`). `InitArea()` puts the flags where 3.1 puts them, with 8192 vectors or more before the vectors, where PageStream has room for them (probe `graphics/areainfo`); a program with a table of the documented size and that many vectors writes into foreign memory, as on 3.1. A shape that goes on after an ellipse without `AreaMove()` looks as on 3.1 (probe `graphics/areanomove`), and nothing is written outside the TmpRas, whatever is in the table (`Tests/Graphics/AreaGuard`).
- **PAR:** and **SER:** can be opened, as on 3.1, so programs that print there finish (probe `dos/parser`). As for `PRT:`, what they print is lost, because lxa has neither a printer nor a serial port; `lxa.log` says so.
- **Windows**: the outer edge of the frame lies above what gadgets draw in the border (probe `intuition/edgegad`).
- **AmigaWriter 2.20** (demo version from its publisher, cannot save), a word processor with frames, footnotes and TrueType fonts, runs like on AmigaOS 3.1: writing a letter and laying out a leaflet give the same picture in every compared step (goldens `AmigaWriterDemo2.20/*`). `rdd play AmigaWriterDemo2.20` starts it. Documents set in CG Times or CG Triumvirate ask for another font, because lxa has no bullet.library yet.
- **Datatypes**: pictures are real objects of `picture.datatype` and `ilbm.datatype`, both in `LIBS:datatypes`, so programs can add them to a window, scale and remap them, copy and save them; before, lxa guessed. MaxonC++'s About window shows its picture (probes `datatypes/picture`, `datatypes/window`). Text and sound are still missing.
- **Gadget help**: `HelpControl()`, `WA_HelpGroup` and `IDCMP_GADGETHELP` work, so programs show their bubble help (probes `intuition/gadgethelp`, `intuition/helpgroup`, `intuition/helpjoin`).
- **Console windows**: a program that asks for raw mouse events hears of pointer moves only with `ReportMouse()`, and as events of class 2, as on 3.1; before, they were of class 4 (probe `console/pointer`).
- **Low memory**: a layer that could not be made for want of memory lost 16 bytes (`Tests/Layers/LowMemory`).
- **PROGDIR:** is the directory of the program that uses the name, also for programs started by another one (probe `dos/progdir`). `NameFromLock()` and `NameFromFH()` fail with `ERROR_LINE_TOO_LONG` when the buffer is too small, and take buffers of 32 KB and more, like `GetProgramName()` and its relatives (probe `dos/namelen`).
- **Clip regions** clip what is covered by another window, too: nothing outside of them shows once it is uncovered (probe `layers/clipcovered`).
- **Gadgets**: one with a negative position on one side only can lie in the window's border (probe `intuition/sniffneg`), the class of one that is set without its window is told of none instead of an empty one (probe `intuition/setnowindow`; labels were missing), and a window that asks for mouse moves late hears of the last one with the next button (probe `intuition/latemove`).
- **WriteChunkyPixels()** is ten times faster (32 rows of 320 pixels: 52 ms, before 525, on 3.1 378) and ignores the draw mode, as on 3.1 (probe `graphics/chunkyrows`).
- **DICE-nx 3.20** (open source, BSD license), a C compiler with assembler, linker, make and the editor dme, runs like on AmigaOS 3.1: every compared picture, message and compiled file is the same, and it builds its own assembler and dmake byte for byte (goldens `DICE-nx3.20/*`). `rdd play DICE-nx3.20` opens an example in dme and a shell in which `dcc curves.c -lm` compiles it.
- **`*` and `CONSOLE:`** are the console of the process that opens them: for what a shell runs, the window of that shell, also when that is a `CON:` window; before, they led to the terminal in which lxa was started. That terminal is the console of the program that lxa starts and of what runs in its shells. A process without a console, or with one that is closed, gets a handle like one on `NIL:`. A new process has the console of its creator, and `NP_ConsoleTask` gives it another (probes `dos/constar`, `dos/contask`, `dos/nocon`, `dos/gonecon`).
- **Run**: the program writes to the shell's console and has it as `*`; before, its output was lost. `Run >file prog` puts only Run's own line into the file, `Run prog >file` redirects the program, and `Run >NIL: prog` leaves it without a console. A shell's window stays open until programs that were started from it with Run have ended, too (probe `dos/nocon`, `tests/shell_parity/background`). An asynchronous `System()` closes the handles it was given, and one without output writes to the window that is its input.
- **Shell**: a file with a command's name that is no program ends the search with 3.1's message; before, the shell went on to the next directory of the path (`tests/shell_parity/notexec`). If there is another reason, such as too little memory or a damaged file, it says that one, `System()` leaves it in `IoErr()`, and `LoadSeg()` refuses a program that ends in the middle of a hunk (probe `dos/loadfail`). `FailAt` and `CD` with wrong arguments return 20, `Why` 5 (`tests/shell_parity/badargs`). A program that returns -1 is told as one that could not be started, and other negative codes end a script whatever its `FailAt` (probe `dos/minusone`).
- **Powers**: `IEEEDPPow()` and `IEEESPPow()` with a whole exponent have 3.1's last bits (double precision: probe `math/wholepow`; single: compared with 3.1 on a 68030, as it hangs on a 68040, and golden `DICE-nx3.20/workflow-dicenx-compile`), so a compiler that calculates its constants with them writes the same files. `RawKeyConvert()` returns 0 for keys without a character instead of a large number (probe `keymap/highcodes`).
- **SetDate** with a date and no time sets the time of now, as on 3.1 (probe `dos/setdatetime`).
- **M2Amiga 4.4** (free, MIT license), a Modula-2 compiler with its editor, linker, make and debugger, runs like on AmigaOS 3.1: every compared picture and every compiled program is the same (goldens `M2Amiga4.4/*`). `rdd play M2Amiga4.4` opens an example that Ctrl-\ compiles.
- **Console windows**: the close gadget and Ctrl-\ end the input, so the window of a shell can be closed with its gadget; before, both did nothing. What was typed before `SetMode()` keeps the meaning it had, and `CMD_CLEAR` takes nothing from a `CON:` window (probe `dos/conend`). A program that reads the unit of a `CON:` window itself takes turns with the window's handler and gets keys as they are, Return as 0x0d (probe `dos/conowncr`). A program that asks its console for raw events gets menu choices, too, and the Amiga key of a menu item is no longer typed as a letter besides (probe `console/rawmenu`).
- **NewShell, NewCLI**: the window says "New Shell process N", runs `S:Shell-Startup` (now part of lxa) and not `S:Startup-Sequence`, and shows the current directory in its prompt, as on 3.1. Own lines for new shells (`Path`, `Assign`, `Alias`) belong into `S:Shell-Startup`; those in `S:Startup-Sequence` no longer count for them. Every `~/.lxa` gets the file with its next start, and lxa never replaces a script in `S:` that is there. A FROM name of more than 255 characters is an error; `PrintFault()` prints a header of any length (probe `dos/faultlong`).
- **RAM:** is empty after lxa has ended, whatever a program left there, and nothing of it stays in the host's `/tmp`; before, one file in it kept the whole directory. The same goes for `T:` if the system directory has no drawer `T`. What is mounted in there stays, also from the same file system. A directory that `config.ini` names for `RAM:` is yours and stays.
- **Launching programs**: a manifest can name commands that run before the program (`start.before`) and files of ours that it finds in its drawer (`start.files`), for `rdd play`, the launcher and scenarios alike.
- **ProTracker 4.1** (free to copy) runs on lxa's graphics card like on AmigaOS 3.1: loading, editing, saving, the help and the sampler page look the same in every compared picture and the saved file is equal (goldens `ProTracker4.1/*`). Its sound was compared once, by hand: 34 seconds of a tune gave the sound chip the same values, at most 4 ms apart. `rdd play` and the launcher switch the graphics card on by themselves (`start.rtg` in the manifest).
- **Programs that use the hardware themselves** find the mouse in the CIA's and the custom chips' registers (sample `MouseHardware`), get interrupts from their copper list (probe `exec/copperint`) and from Paula's channels (`exec/audiohandler`), and find trackdisk.device's drives where they look for them (`exec/tdtable`). Audio DMA starts with the next raster line, so a period set after `DMACON` counts for the first note.
- **Screens** that others cover are marked as hidden, by their order and position, also when a screen of the graphics card is in front; one that was opened behind is shown when it comes to the front with `ScreenToBack()` of the others. `MoveScreen()` and `ScreenPosition()` keep a screen between lines 0 and 7000 (probes `intuition/screenhide`, `rtg/nativescreen`).
- **Test harness**: scenarios can start a program at a priority (`priority`), hold a mouse button of the machine itself (`click` with `hold`), and run the reference in real time (`reference: {warp: false}`) for programs that poll. `by_colour:` compares the colors of one snapshot instead of its pens.
- **Integer gadgets** take numbers only: a key that would leave something else changes nothing and the screen blinks, and the number is known to the program with every key (probe `intuition/longint`). Before, letters could be typed, for example as the height in the screen mode requester of reqtools.library.
- **Screens on a bitmap of the program's own** may be planar on the graphics board and chunky on a PAL screen, a bitmap without planes gives no screen, and a true color bitmap keeps its colors when the screen is closed (probes `rtg/ownbitmap`, `rtg/ownother`, `intuition/ownsmall`). A bitmap smaller than its screen no longer makes lxa read behind it.
- **Host windows** (`--rootless`) show what is in front there whatever the order in which windows were opened. Without an active window, keys and menus go nowhere, as on 3.1 (`intuition/nowindow`).
- **Multicolor area patterns** (`AreaPtSz` below 0) with a write mask, and with `COMPLEMENT` on the graphics board, are as on 3.1 (`graphics/fill_edges`, `rtg/multipat`).
- **ErrorReport()** cuts names that are too long instead of writing over its stack, and names the volume of a file whose path has more than 255 characters (`dos/errlong`). lxa says to use `--rtg` when a program wants Picasso96API.library or cybergraphics.library without a graphics board.
- **Several programs at once** take turns as on AmigaOS 3.1: 4 frames each, and who is interrupted goes to the end of the queue (probe `exec/turns`; before, 5 frames). A new process has the priority of the one that creates it (`dos/newprocpri`; before, 0; Workbench's programs 0, always), so the AmiBlitz editor goes on before the program it starts. A chain of interrupt servers ends by the Z flag (`exec/serverchain`). An exception that is pending comes at once (`exec/setexcept`). Programs that use a pointer that is NULL find 3.1's values at the addresses 12 to 15 (`exec/vectors`): AmiBlitz 3.15 and Professional Page need them. Memory is allocated faster.
- **Third-party libraries**: [share/lxa/THIRD-PARTY.md](share/lxa/THIRD-PARTY.md) lists what in lxa is not its own, with author, terms, origin and open points; it is installed with lxa, with the license texts beside it. `arp.library` is no longer shipped: the file was somebody else's version, made without the authors' permission. The list says how to get the original 39.1. A copy in an existing `~/.lxa/System/Libs` stays. `powerpacker.library` is the author's own 36.10 instead of somebody else's 37.8 and works as on 3.1 (probe `thirdparty/powerpacker`); the first start of the installed lxa brings it to `~/.lxa` and says so if it replaces a file of yours, which it keeps.
- **AmiBlitz 3.15** (open source) runs like on AmigaOS 3.1: opening an example, saving it, compiling, running, errors with their line, a drawing program and a 3D program on its own screen look the same in every compared picture (goldens `AmiBlitz3.15/*`). It takes the place of 3.7.4 in the [app gallery](doc/apps.md); 3.7.4 stays in the catalog as `AmiBlitz3`.
- **Windows behind and in front**: a click goes to the window that is in front there, whatever the order in `Screen.FirstWindow`, which is that of opening, as on 3.1. Before, a backdrop window opened by AmiBlitz's debugger could take every click, so that nothing on the screen answered any more. The depth gadget brings a covered window to the front and sends any other to the back; a click on the empty screen leaves no window active (probe `intuition/depthlist`). `MoveLayerInFrontOf()` moves backdrop layers, too (`layers/backdroporder`).
- **Scroll bars of propgclass** (AmiBlitz's editor): the held knob follows every movement; before, a program that told the gadget what it knew already pulled it back, and every second movement was lost. The knob is highlighted while it is held, only the knob is redrawn, and a window that asks for the pointer hears of a movement before the gadget's answer to it (probe `intuition/propgheld`). Areas filled with a pattern, such as what the knob runs in, are drawn almost five times faster (`graphics/fill_edges`).
- **Directory Opus 5** (5.108, open source) runs like on AmigaOS 3.1: its desktop, listers, copying, renaming, deleting, pop-up menus and settings look the same in every compared picture (goldens `DirectoryOpus5/*`), also with the arguments that make it the Workbench's replacement. Its help does not open yet (amigaguide.library, Phase 254). It is in the [app gallery](doc/apps.md).
- **Requesters, public screens**: empty lines in the text of a requester have 3.1's height, and a font that a program sets in the screen's RastPort does not change titles, labels and menus of others (probes `intuition/reqblank`, `reqfont`). `SetDefaultPubScreen()` works, a window that visits a public screen counts as a visitor until it is closed, the screen's owner is signaled when the last one leaves, and of several tags that name a screen `WA_CustomScreen` counts first (probe `intuition/winscreen`). A prop gadget that is in a window border by its place only is drawn like one that says so (`intuition/propplace`).
- **"Please insert volume"** and the other questions of dos.library have the words and lines of 3.1 (`ErrorReport()`, probe `dos/errreport`), and a long title no longer pushes the buttons of a requester out of the screen (`intuition/reqtitle`). A string gadget of strgclass without STRINGA_MaxChars shows its value (`intuition/strgnew`).
- **Screens with a program's own bitmap** (`CUSTOMBITMAP`, `SA_BitMap`) show that bitmap; before, `OpenScreen()` allocated another one, so such a screen stayed empty. `SCREENQUIET` is quiet with `OpenScreen()`, too (probe `intuition/custbitmap`).
- **GadTools**: a disabled scroller or listview is ghosted part by part, and the scroller of a disabled list still works; `PROPNEWLOOK` in a member's PropInfo is honored; arrows have 3.1's shape in every size; the first letter of a label without an underscore is no longer underlined (probes `gadtools/gtlook`, `arrowlook`).
- **More of GadTools**: what a program makes of a `GENERIC_KIND` gadget (an image, a border, a highlight) is drawn, and its label is where 3.1 puts it (probe `gadtools/generic`). A palette arranges its colors by the shape of the screen's pixels, marks the chosen one, and knows `GTPA_NumColors`, `GTPA_ColorTable` and a later `GTPA_ColorOffset` (probes `gadtools/palgrid`, `pallook`). New `GTCY_Labels` change a cycle gadget, and `GA_Immediate` works for string and integer gadgets.
- **diskfont.library** is loaded from `LIBS:`, as on 3.1. When memory runs out, fonts of the disk that nobody has open are freed, and the library goes when none is left; several programs that open the same font at once share one copy (probes `diskfont/expunge`, `opentasks`, `flushtasks`). `~/.lxa` gets the file by itself. If a system directory of your own lacks this or another library of lxa's, a program that asks for it makes lxa say so and name the file to copy.
- **mathieeesingtrans.library** exists, with 3.1's results (probe `math/singtrans`).
- **Disks**: every volume has a handler, entries in the device list that stay, its own dates and its size; `RAM:` is as large as its contents, a drawer has no size, and the files' dates are local time like the clock (probes `dos/handlers`, `dos/devlist`, `dos/dirsize`). `GetDeviceProc()` no longer uses up a lock with each call; after 240 of them nothing could be opened any more (probe `dos/devproc`).
- **Drawing waits for a layer** that another task holds, and `LockLayerRom()` works: what a program drew while its window was moved or sized was lost (probe `layers/drawlock`).
- **Windows**: a sized window is told to refresh whatever its kind, after NEWSIZE (probe `intuition/sizemsgs`); every message says where the pointer is (`intuition/msgmouse`); closing the active window activates the one it was opened from (`intuition/parentwin`); a window over the screen's title bar is whole again after a menu (`intuition/menubar`). Close, zoom and depth gadget are shown pressed (`intuition/ownsysgad`), and all gadgets in the border of an inactive window look inactive (`intuition/btnstate`, `intuition/borderimage`).
- **Menus** wait for the answer to `IDCMP_MENUVERIFY`, which can refuse them, so a program's own pop-up menu no longer comes together with Intuition's (probe `intuition/menuverify`). A sub-menu at the bottom of the screen moves up (`gadtools/menufit`). While menus are shown nobody draws over them: programs that draw, open or close a window on that screen wait, as on 3.1 (probe `intuition/menuhold`). `SetMenuStrip()` and its relatives wait then, too, and only the release of the menu button ends them (`intuition/menusession`). The menu button ends an active string gadget, and keys go nowhere while menus are shown (`intuition/menukeys`).
- **Several programs that open and close screens and windows at the same time** no longer hang each other: whoever draws the window of another program, the one that is no longer active for example, keeps it from being freed meanwhile, and a window, screen, requester or gadget goes only when no other task works on it any more, a gadget class for example (`tests/intuition/screenstress`, `closebusy`, probes `intuition/gadbusy`, `gadlocks`). A string gadget in a requester is drawn in its place when it ends or is typed into. Many keys typed ahead into a console window that nobody reads no longer slow the machine down. However much two programs draw, a third one opens, moves and closes its windows, and the menus and a dragged window answer, within a few hundredths of a second (`tests/intuition/starve`): who needs several layers gets them in its turn, and who begins to draw meanwhile waits behind it, as on 3.1 (probe `intuition/arrangequeue`).
- **Icons, texts, pictures**: `GetIconTagList()` knows default icons by type and name; locale.library tells that it has patched the system, so numbers have their thousands separators; `ReadPixelLine8()` and its relatives are several times faster (probe `graphics/pixrows`). Filling a rectangle takes a third of the time (`tests/graphics/fill_edges`).
- **Sound**: Paula's four channels are modeled sample by sample and play through SDL; `--audio-file` writes a WAV file, `[audio] separation` sets the stereo width. Aegis Sonix 2 loads, plays and saves its scores (Phase 279).
- **File requester**: asl.library's file requester is 3.1's: scrolling list of any length with selection and double click, drawers entered with a click, Volumes, Parent, patterns, Control menu, keyboard, multi select, save mode, drawers only, hooks, private IDCMP and sleeping window, with 3.1's sizes and results, also through `RequestFile()` (goldens `AslFile/*`, Phase 258). AQB, AmiBlitz 3, AmigaOberon and Deluxe Paint V open and save files with it as on 3.1.
- **Fixes**: a hook called by iffparse.library, and asl's `ASLFR_HookFunc`, finds its program's A4, so Deluxe Paint V no longer crashes while it saves (probe `iffparse/hooka4`). No interrupt comes between `Disable()` and `Enable()` any more; before, a task could sleep forever in a file operation (probe `exec/disabled`).
- **Command line**: stdout carries only the program's own output, lxa's messages go to stderr or `~/.lxa/lxa.log`, programs start in the current Linux directory (`CWD:`), and exit codes tell errors, crashes and signals apart (Phase 276). An update of the system files is safe on a full disk and ends on SIGTERM, a program with an interrupt server lives on after a helper crashed, and `WaitForChar()` on a pipe waits its whole time.
- **IntuiTicks** come every 6 frames (120 ms) as on 3.1, not every 10, and so do input.device's timer events, which handlers and custom gadgets see; before, those came every 5 (probes `intuition/tickrate`, `intuition/tickheld`).
- **GadTools gadgets that are held**: the arrows of scrollers and listviews repeat, and a line of a listview can be dragged: it follows the pointer and the list scrolls while that is above or below (also in the file, font and screen mode requesters). `GTLV_ShowSelected`'s string gadget shows the selected line; the list above it has its full height; programs get the messages that they get on 3.1, no longer every one that Intuition sends (probes `gadtools/arrow*`, `gadtools/list*`, `gadtools/levelmsgs`).
- **`GT_PostFilterIMsg()` and `GT_ReplyIMsg()`** write the code of the program's message into Intuition's, as on 3.1, so a program that reads that one gets the level or line. While the knob of a GadTools slider or scroller is held, Intuition sends the window's ordinary moves, of which GadTools makes the levels: a window with `WFLG_REPORTMOUSE` no longer gets each move twice (probes `gadtools/filtercode`, `filterlist`, `filterall`, `getcode`).
- **Buttons of buttongclass and frbuttonclass** tell their target while they are held, at the press, every 6 frames and at the release, with the negative GA_ID while the pointer is beside them; before, only at a release on them. The menu button no longer ends that. `WA_RptQueue` limits the updates that wait at a window (probe `intuition/btnheld`).
- **Test harness, session**: a headless liblxa connects to no display and no session bus, and tests that start lxa or host programs fail when one of them reaches the desktop session of the user (ctest starts them with `tests/cli/session.py`).
- **Test harness, typing**: the scenario step `type` types a key every 5 frames (100 ms) on lxa and on the reference alike; lxa typed up to 25 times as fast. `burst` keeps the old speed where that is the test.
- **Keyboard**: the host keys that are the Amiga keys can be chosen, for keyboards without Windows keys: `[keyboard] right_amiga = ralt` in `config.ini`, `left_amiga` likewise. Qualifiers follow the keys that are held, not the host's modifiers, so right Alt works as the compose key too. A Caps Lock that the desktop has made a Ctrl key is the Amiga's Ctrl; before, it switched Caps Lock on while held (Phase 263).
- **A busy or stopped compositor or X server** no longer holds Amiga programs up: a picture it cannot take yet is left out, and the newest one follows (Phase 276, ctest `cli_present`). When an X server is so far away that the pictures of a frame leave programs no time, the windows take turns, steadily, and programs get about half of the time; every window has all its pictures again within seconds when they fit, after repeated overloads mostly within half a minute (close to the limit they can stay reduced longer, see Phase 276). What still waits: opening a host window, and a server that stops while a picture is on its way to it.
- **Clipboard**: clipboard.device shares its text with the host's clipboard, both ways (`[clipboard] enabled`, `--no-clipboard`). On X11 and Wayland lxa reads it by itself, so a program that does not answer neither stalls lxa nor loses its clip. After a `SatisfyMsg` the clip counts as being written, as on 3.1 (Phase 261).
- **Applications**: PageStream 2.1 and Professional Page 4.0a join the catalog with startup goldens (Phase 282). Scenario runs give programs a private `SYS:` with all its drawers, so nothing they save or delete there reaches `share/lxa/System` or the build tree. The drives `HOME:` and `CWD:` do not exist in them, and the drives have the reference's names (`DH1:` with the volume `APPS`, `DH2:` with `LXAREF`). Besides its private drives a program there reaches only `APPS:`, the installed applications (writable; the reference mounts them read-only), and what links of the host in those directories lead to. Workflow scenarios exist for Cluster 2, Aztec C, AmigaOberon, GFA-BASIC, AmigaBASIC, Final Writer, ProWrite, BeckerText II, Deluxe Paint V, PageStream 2.1 and Professional Page 4, each with a check that lxa opens the file saved on 3.1.
- **Files**: no name leads out of its drive any more. `..` and `.` are ordinary names, as on 3.1, and an empty part (`/x`, `a//b`, `C:/S`) is the parent directory, up to the root of the volume; before, `..` went up into the Linux file system, and `a//b` was `a/b`. A Linux path is no Amiga path, also for a program without a current directory (probe `dos/dotnames`, Phase 282). A program cannot rename, move or delete the root of a drive, or a directory that contains one; before, `Rename CWD: SYS:x` moved the whole start directory. `Rename()` needs a name at the end of both paths and stays within a volume, as on 3.1 (error 205, 210, 215), and assigns, locks and open files go along with a renamed drawer (probe `dos/roots`). A relative Linux link can no longer be moved to a place from where it leads out of the drive. A Linux link that leaves its drive by a `..` after a name (`a/../../shared/f`) is not followed, because a program could replace `a`; `../shared/f` and an absolute path without `..` work (`doc/configuration.md`). Soft links to something that does not exist yet work once it does, directories that may be searched but not listed can be used with exact names, and `U:/` works for an assign to a directory in `/`.
- **Starting applications**: `rdd play` starts every cataloged program with what it needs: arguments, stack, the Workbench 3.1 fonts (from your own disks) and, for AmigaBASIC, no fast memory. The manifest says it (`start` in `apps/<App>.json`), and the scenarios read it from there too. BeckerText II, AQB and AmiBlitz3 now start. Existing copies need no `--reset`. `lxa --stack <bytes>` sets the stack of a program. lxa has a `RAM:` without being configured, and `LOCALE:`, `HELP:`, `KEYMAPS:` and `PRINTERS:`, which 3.1 makes at boot (an assign, or a drive whose directory exists, of that name in your configuration comes first; `--assign-add` puts a directory after such a drive): programs no longer ask for them as volumes (Phase 282).
- **Final Writer** looks as on 3.1, on its own screen and on an RTG Workbench: the marks in its start window, colors, tool bar, menus, pop-up menus and dialogs have the same pixels (goldens `FinalWriter_D/*`, Phase 282). What was wrong was general: gadget images are drawn with the gadget's state and asked whether they show "disabled" themselves; `SA_Colors`/`SA_Colors32` work; `FindColor()` and `ObtainBestPen()` choose 3.1's pen, which gives AmiBlitz 3 its syntax colors back; the text of a gadget is drawn in its own font; string gadgets use the font and pens of their `StringExtend`; Bobs are drawn through the layer of their RastPort; every DrawInfo has its menu images; gadget classes render with the pens of their screen instead of the default ones; patterns that lie in the ROM work on RTG bitmaps. `OpenWindow()` refuses a window that does not fit its screen, and `OpenWindowTagList()` without a NewWindow makes it fit, which gives SnoopDos its lower buttons back.
- **Test harness**: clicks take a qualifier and a count (double click), on the reference without waiting for the host in between. Over a `restart` lxa keeps `SYS:` and `RAM:` and the clock goes on, as on the reference. `program:` starts another program of an application, `fast: false` runs it without fast memory, `hide:` blanks an area of a snapshot that differs between two runs of the reference, and the `menu` step uses the active window's menus on lxa too (new in liblxa: `lxa_get_active_window_index()`, `lxa_remove_drive()`, `lxa_set_volume_name()`). Snapshots and reports record the areas `hide` took out of the comparison, `when_pixel` works in window snapshots (outside of the window it is an error on both sides), overlapping hidden areas count once, `ignore_tick:` leaves the flag of a pending IntuiTick out of one snapshot, a writable program sees the reference's path names (`LXAREF:rddapp/...`), and the reference agent no longer takes a program's window for one of the Workbench's when it lies at the same address (Phase 282).
- **A larger Workbench**: `lxa` and `rdd play` open the Workbench with 640x512 pixels in 8 colors; until now it had 640x256 in 4. `[display] workbench = 640x256x4` in `config.ini`, or `--workbench 640x256x4`, brings the old one back; with `--rtg` it can be as large as the graphics board, for example `--workbench 1024x768`. The Amiga's own `ENV:Sys/screenmode.prefs` goes before the default, your setting before both. Tests keep the old size.
- **Requesters**: the distances in a system requester follow the resolution of the screen, so they are 3.1's on laced and RTG screens, too (probes `intuition/sysreqmodes`, `rtg/sysreqboard`).
- **Screens with more than 8 colors**: what lay below row 204 of a 640 pixel wide screen in 16 colors (row 102 in 256 colors) was drawn at the top of the screen, because graphics.library counted the bytes of a bitplane in 16 bits. Final Writer on its own screen is right with 2 to 256 colors (golden `FinalWriter_D/finalwriter-colours16`, probe `graphics/bigplanes`).
- **Menus**: what the pointer is on is inverted in the two pens of the menu bar, whatever the number of colors, the box of a boxed item lies around it, separators are ghosted like other items, the command letters stand below each other, and they and the Amiga key follow the item's text in row and font (probe `intuition/menulook`).
- **Screens with two colors**: the gadgets in window borders are lines again and no longer all of one color; all images of sysiclass are 3.1's there, in every state and height (probes `intuition/monoscreen`, `intuition/monopens`). On the graphics board such a screen, and any with less than 8 planes, keeps only as many bits of a pen as it has planes (probe `rtg/fewplanes`).
- **Frames and gadgets** are drawn with a RastPort of Intuition's own, as on 3.1: a draw mode, pattern, mask or font that a program left in its window no longer spoils the window's frame, its gadgets or what gadget classes draw (probes `intuition/drawattrs`, `intuition/gadgetrport`). The same holds for requesters (`intuition/reqattrs`) and for the character of a string gadget that a click finds (`intuition/strclick`). `ModifyProp()` redraws the gadget and all that follow it, `NewModifyProp()` of one gadget only moves the knob, and both leave PROPNEWLOOK as it was (probe `intuition/modifyprop`). A program's border gadgets lie below the system gadgets they overlap (probe `intuition/gadgetorder`). PageStream 2 looks as on 3.1 throughout its workflows (goldens `PageStream2/*`), and SysInfo has its scroll bar.
- **Fonts**: a size that does not exist is scaled from the best one in memory or on the disk, as on 3.1; before, sizes in the ROM did not count (PageStream's topaz 5, probe `diskfont/memsource`).
- **Logs of `rdd play`**: every app has its own log beside its copy, `<dir>.log`, and the one of the run before is kept as `<dir>.previous.log`. An app that runs twice at the same time writes a second one.

- **Command files and console windows**: a program that a command file starts reads the shell's own input, as on 3.1, not the rest of the file, and `WaitForChar()` sees keys typed into a CON: window. A program that waits in `Read()` is woken although the process that opened the window has ended, and others can write there meanwhile. Vim 5.3, which starts itself in a window of its own, can be typed into (probes `dos/clifrom`, `dos/conowner`). Held keys repeat there also while a program waits in `WaitForChar()` or is busy, up to 511 characters are kept, what was typed survives a change between cooked and raw mode, and several reads are served in turn, also when a program sends a read again that still waits (probes `dos/conrepeat`, `dos/contwo`, `console/tworeads`).
- **Screen titles** belong to the window that sets them: the screen shows that of its active window, its own while the active window is on another screen, and `WA_ScreenTitle` works (probe `intuition/scrtitle`).
- **App gallery**: [doc/apps.md](doc/apps.md) shows free programs on lxa with a picture, a rating, what was tested and the known faults (`rdd appgallery`). Manifests state the license of a program and whether it may be shown publicly. Every entry says how to get from the download to the running program. AQB is there in its released version 0.8.2. `rdd play` finds the directories of a program without regard to case.
- **Reference captures** of programs that are not freely licensed, those of the Workbench 3.1 included, are kept outside of the repository. Their goldens keep the scenario and the known differences here (`tests/golden/<app>/<scenario>/`) and are skipped where the captures are missing; a checksum in `golden.json` tells when captures and repository do not fit together (`tools/rdd/captures.py`, `LXA_PRIVATE_GOLDENS`).
- **Ratings** (`apps/compat.yaml`) are measured anew, 16 of 39 applications in whole workflows. The rules are stricter: gold without a golden allows differences in at most 0.5 % of the picture, and two pictures of one color are no comparison; a file that was not saved and typed text that never appeared count as a failed step. The disk icons of 3.1's Workbench no longer count. AIDE (ACE BASIC) gets its font and starts; before, only its error message was compared.

## 0.15.0

Phase 281: KickPascal. Its editor, compiler messages, compiled programs, saving and reloading behave as on AmigaOS 3.1, checked by golden scenarios against the reference. `lxa --screen` shows the whole Amiga screen in one scaled host window, and `python3 -m rdd play <App>` runs a cataloged application from a private copy. Keys and the mouse follow 3.1 (keymap, knob dragging, screen depth gadgets, sub-menus, windows stay on their screen), and asl, commodities, iffparse and locale are disk libraries in `LIBS:` as on 3.1.

## 0.14.1

Phase 280: the workflow test harness. Scenarios compare the files an application saves, restart it and seed its directory, and every compatibility rating in `apps/compat.yaml` states whether it was measured on a startup or on a workflow.

## 0.14.0

Phase 252: BOOPSI class completeness. itexticlass, frbuttonclass, groupgclass and pointerclass exist, sysiclass draws every image as on AmigaOS 3.1 (old look, scaled to the screen font, window and screen gadgets stretched to the title bar height), and buttongclass/propgclass objects are 3.1's custom gadgets. Intuition drives custom gadgets with GM_HITTEST/GM_GOACTIVE/GM_HANDLEINPUT, so colorwheel, gradientslider and tapedeck gadgets follow the mouse with 3.1's event sequence, and ObtainGIRPort hands out a RastPort copy. System requesters are built like 3.1's (frbuttonclass buttons on the caller's IntuiTexts, the body drawn by a trailing gadget's image), and old-look screens, window titles and menus in larger fonts match the reference pixel for pixel.

## 0.13.1

Phase 251: commodities.library and Exchange. input.device runs its handler chain in its own task, as on AmigaOS 3.1, so input handlers and commodities' custom objects may allocate memory and call libraries, and Intuition respects handlers that swallow mouse events. The Workbench 3.1 Exchange commodity lists, hides, shows, disables, enables and removes brokers exactly as on 3.1 (CXCMD_LIST_CHG, BrokerCommand to the controller, commodities' reserved vectors). GfxBase->copinit is 3.1's copper table (Fish KCommodity no longer hangs), GadTools cycle gadgets post one GADGETUP per click, disabled gadgets are ghosted with 3.1's pattern phase, and a task woken by an interrupt during Forbid() runs at Permit().

## 0.13.0

Phase 250: rexxsyslib.library and ARexx. rexxsyslib.library is lxa's own disk library, `SYS:System/RexxMast` opens the REXX port and runs each ARexx program in its own interpreter process, and `SYS:Rexxc` has RX, RXC, RXSET, RXLIB, HI, TS, TE, TCO, TCC and WaitForPort. The interpreter is Regina REXX 3.9.6 (LGPL, `src/regina/`) with ARexx behavior: error numbers and texts, the ARexx 1.15 built-in functions, the Library List with function hosts and libraries, the clip list, RESULT/RC/FAILAT, PARSE SOURCE and the REXX: search. Commands sent to a program's ARexx port, results and errors equal AmigaOS 3.1 in the probes `rexx/syslib` and `rexx/rexxmast`. LoadSeg reads relocation tables in blocks.

## 0.12.54

Phase 246: Picasso96 / CyberGraphX residue; milestone M4 (RTG) is complete. `p96RequestModeIDTagList()` and `CModeRequestTagList()` open the board's own screen mode requester (Board, Mode list, Ok/Cancel, Project menu) as Picasso96 2.0 does, with equal windows and pixels in three reference goldens. `p96BestModeIDTagList()` ranks modes like the reference for every captured query, and the undocumented color conversions (cleared bitmaps, CLUT arrays, ReadPixelArray, ScalePixelArray, the R5G5B5 alpha bit) match. Only the frontmost RTG screen is shown (VP_HIDE and the private screen flag on the others), `GetColorMap()` fills pens 32-255 with the default color table, and `SA_LikeWorkbench` implies `SA_FullPalette`.

## 0.12.11

Phase 243: RTG apps. With RTG and screenmode prefs naming an RTG mode (the reference's `rtg` profile: UAE 800x600 8 bit), the Workbench opens in that mode with the View offsets, GfxBase display limits and DisplayClip that 3.1 gives it, and `SA_LikeWorkbench` screens follow it. Final Writer reaches its editor on the 800x600 Workbench, Deluxe Paint V lists the uaegfx modes in its Screen Format dialog, and Personal Paint and ProWrite run there. Each of them, and 19 gallery scenarios, has an `rtg` reference golden. The screen title bar is now a layer in front of backdrop windows (`ShowTitle()` moves it).

## 0.12.8

Phases 241/242: RTG. With `--rtg` (or `LXA_RTG=1`, `config.rtg`) lxa offers the uaegfx display modes of the reference's `rtg` profile (320x200 to 1344x1080 in CLUT, 15/16/24/32 bit formats) through the display database, `OpenScreenTagList()` opens chunky screens of those modes, and the host display shows them through an RGBA path. `AllocBitMap()` deeper than 8 planes or with an RTG friend bitmap gives chunky bitmaps; graphics, layers (backing store, backfill, ClipBlit) and Intuition draw into them. `Picasso96API.library` and `cybergraphics.library` are lxa's own disk libraries (bitmaps, locks, pixel arrays, mode info, BestModeID, RequestModeID); their behavior is checked against the reference by the `tests/probes/rtg` probes. The rest (exact BestModeID ranking, requester windows, undocumented color conversions) is Phase 246.

## 0.11.97

Phase 240: lxa is the A4000/040 with AGA that the AmigaOS 3.1 reference runs. The CPU is a 68040 with FPU (AttnFlags, CACR/VBR, CINV/CPUSH, the FPU starts in its null state) and lxa's own `68040.library` is open from boot. GfxBase, MonitorInfo, the View and the display database are AGA (24-bit palette); bitmaps and the Workbench are interleaved; 256-color screens share pens as on 3.1. Memory is laid out as on the A4000: 2 MB chip RAM, 8 MB fast RAM at $07800000 and 16 MB Zorro III RAM at $40000000, each with its MemHeader at the start of the region. Each change is checked by a probe captured on the reference (`exec/machine`, `exec/fpu`, `exec/memlist`, `graphics/modedb`, `graphics/mntrdb`, `graphics/bmattr`, `graphics/rgb32`).

## 0.11.90

icon.library's built-in default icons (disk, drawer, tool, project, trashcan) are lxa's own artwork instead of copies of the AmigaOS 3.1 images: a floppy, a file folder, a window with a cog, a page and a wire waste basket, drawn by `tools/gen_icon_defaults.py` in the 3.1 sizes and Workbench pens. The `icon/diskobj` probe now compares only the structure of the default icons, not their pixels (re-captured on the reference).

## 0.11.89

Fixes two suite flakes. `dos_gtest` and the `ref_expected_outputs` shards ran the same DOS test programs in the same build directory at the same time, deleting each other's files. `dos_gtest` now runs a private copy in its RAM: directory, FileIOAdvanced and SoftLink use `PROGDIR:`, and DeleteRename no longer shares `testfile.txt` with FHUtils (output re-captured on the reference). RealtimeClockIsOptIn, the one test on the wall clock, accepts timers that fire late under host load but still fails on early ones.

## 0.11.88

Phase 237e closed, and with it M3. Of the 9943 Fred Fish programs, those that hang or lack the window they open on AmigaOS 3.1 went from 32 to 14 (`doc/sweeps/2026-10-11-fish-residue3.md`); the rest is owned by later phases. Two causes of suite flakes are gone. An emulator run no longer depends on the run before it in the same process: CPU registers, FPU state, host file descriptors and host tables used to carry over. A stray write no longer starts the interactive debugger on the shared stdin. New, each checked by a probe on the reference: RastPort blits take their 3.1 time. A missing volume brings up the "Please insert volume" requester. Lock(NULL) and Lock(":") resolve as on 3.1, and ExNext() stays at the end of a directory. Commands get pr_WindowPtr 0. Offset 4 of a FileHandle is the interactive flag. DF0:/DF1: have handlers that answer with "no disk", and DoIO() hands D0 to the device. BltClear(), WA_PubScreenName NULL, serial.device and trackdisk status commands also behave as on 3.1.

## 0.11.78

Sound output is configurable: `--audio`/`--no-audio`, `LXA_AUDIO=0/1` or `config.ini` `[audio] enabled`. Automated tests and the RDD runners (everything built on liblxa) now run silently by default; the emulated audio hardware is unaffected.

## 0.11.77

Phase 237d closed: the Fred Fish residue II. Of the 9943 Fish programs, those that hang or lack the window they open on AmigaOS 3.1 went from 68 to 32, and no lxa-only crash happens to more than one program (`doc/sweeps/2026-10-10-fish-residue2.md`). New since 0.11.75, each checked by a probe on the reference: a task now sleeps during the time a file operation takes, so other tasks run meanwhile. System() sleeps until its child ends, Execute() runs a single shell, and Run starts a background CLI that loads the command itself. ReadArgs() keeps the defaults a program put in its array. AllocRemember() accepts a NULL key. There are two floppy drives with their trackdisk tasks and DF0:/DF1: nodes. A RawDoFmt() PutChProc can no longer upset RawDoFmt's registers. SetTaskPri() stores the low byte of the priority, and commands see the shell variables process, RC and Result2. Mass runs now run each batch of 25 programs as the reference does: a fresh system directory per batch, each program as LXAREF:p/<id>/<name>.

## 0.11.75

Phase 237d (Fred Fish residue II, still open): of the 9943 Fish programs, those that hang or lack the window they open on AmigaOS 3.1 went from 68 to 52, and no lxa-only crash happens to more than one program (`doc/sweeps/2026-10-10-fish-residue2.md`). New, each checked by a probe on the reference: Delay() ends at the end of the tick in which it runs out, file operations take their 3.1 time, files and CON:/RAW: windows have handler ports that answer packets, Info() names the volume node, AllocMem() leaves its registers as 3.1 does, asynchronous System() runs through the shell, and potgo.resource exists. Mass runs now give programs the reference's real 12 s run time, and the Cluster2 golden compares the blinking cursor exactly.

## 0.11.64

Phase 237c closed: the Fred Fish residue. Of 9943 Fish programs, those that hang or lack the window they open on AmigaOS 3.1 went from 194 to 68 and the lxa-only crashes from 13 to 6 (`doc/sweeps/2026-10-10-fish-residue.md`). Every fix is checked by a probe captured on the reference: overlaid executables and the rarer hunk types, dos results in D1, a real DosList with FileLocks, disk.resource, AllocTrap, Paula audio interrupt requests, BltClear patterns, the registers the text and drawing functions leave behind, disk libraries whose init returns no base, and OpenWindow() on the Workbench for WBENCHSCREEN windows. commodities.library is now lxa's own complete implementation.

## 0.11.62

Phase 245 closed: no AROS-derived code remains in lxa (AROS is a reference only). Besides the rewritten BCPL support and gadget classes, every former "based on AROS" site was audited (`doc/aros-audit.md`): area fills, AddFont/RemFont, FontExtent, DrawBorder, DoubleClick, MakeFunctions, semaphore hand-over, Exception and WaitIO are rewritten as lxa's own code with unchanged behavior.

## 0.11.61

colorwheel.gadget, gradientslider.gadget and tapedeck.gadget rewritten as lxa's own code (Phase 245; `doc/gadget-classes.md`): the 3.1 probes still match, HSB/RGB conversion is bit-identical to before on ~250 million inputs, and no AROS-licensed file remains in lxa.

## 0.11.60

BCPL support rewritten as lxa's own code (Phase 245, licensing: AROS code is a reference only). The BCPL global vector, call/return, runtime routines, rdargs and CLI start-up of 1.x BCPL programs are lxa's MIT code (`src/rom/bcpl/`, `doc/bcpl.md`); all probes and BCPL programs behave as before, and DeliTracker's 1.3 `EndCLI` now exits as on AmigaOS 3.1.

## 0.11.45

Corpus residue (Phase 244 closed): 25 of 36 corpus apps are now gold, 2 platinum, 9 silver (was 15 gold, 19 silver; `doc/sweeps/2026-10-10-sweep.md`) - the rest waits for BOOPSI classes, console handler ports and RTG. Library functions that return a BOOL leave a clean 32-bit D0 (42 entry points in dos, intuition, gadtools, icon, locale, workbench, asl, commodities, rexxsyslib); AmiBlitz3's template menu no longer lists StormWizard_App.wizard (probe dos/boolret).

## 0.11.44

Corpus residue (Phase 244): GetScreenData() ignores the screen argument for WBENCHSCREEN and OpenScreen() refuses negative sizes other than STDSCREENWIDTH/HEIGHT as on AmigaOS 3.1 - GFA-BASIC opens its editor screen instead of 146 Workbench windows (probe intuition/screenzero).

## 0.11.43

Corpus residue (Phase 244): Intuition's fillrectclass image class exists, so reqtools.library requesters open (FontView's shareware requester, tree-equal to AmigaOS 3.1; probe intuition/fillrect).

## 0.11.42

Corpus residue (Phase 244): IntuiTextLength() and PrintIText() use the IntuiText's own font (FinalWriter's dialog now has 3.1's geometry), system requesters opened before the Workbench measure their text and visit the Workbench screen (ACE's AIDE alert). New probes for requester fonts, proportional text metrics and missing fonts.

## 0.11.41

Corpus residue (Phase 244): ADPro, MaxonBASIC, ProWrite and ReSource are tree-equal to AmigaOS 3.1 - GadTools labels with GT_Underscore always carry the underline text, windows opened by tags take their screen's pens, and "input.device" and "ramlib" exist as system tasks (each verified with a probe); MaxonBASIC and ProWrite now run with the Workbench 3.1 fonts as on the reference.

## 0.11.40

Corpus residue (Phase 244): OpenWindow widens the borders around an application's border gadgets and marks them GACT_BORDERSNIFF as AmigaOS 3.1 does (SIGMAth, BECKERtext II), and GadTools keeps menus on the screen - items move left at the right edge, long menus continue in a second column (ADPro, MaxonBASIC, Scout). Both verified with new reference probes.

## 0.11.34

Full Fred Fish mass run (Phase 237b closed): all 9943 Fish programs ran on lxa and, for the first time completely, on AmigaOS 3.1 (`doc/sweeps/2026-10-10-fish-massrun.md`). Only 13 programs still crash on lxa alone (was 299). Exception vectors now live in fast RAM as on the 68040 reference, misc.resource exists, foreign library and device code may clobber registers, `GetCC()`, the math libraries' condition codes and `BltBitMap()`'s cost match 3.1, and a stray ILLEGAL instruction is a program crash instead of a silent stop.

## 0.11.32

Corpus apps (Phase 238 closed): all 36 corpus apps now open their windows as on AmigaOS 3.1 - none is rated garbage or untested any more (2 platinum, 15 gold, 19 silver; `doc/sweeps/2026-10-09-sweep.md`). AmiBlitz3 starts (exec's Disable/Enable/Forbid/Permit and semaphore calls keep all registers, as documented), asl.library's screen-mode requester is identical to 3.1's, files are named by their volumes ("System:C", "Ram Disk:T") and the test harnesses get a Workbench laid out like the reference's.

## 0.11.31

Fred Fish compatibility (Phase 237 closed): of the 299 Fish programs that crashed only on lxa, 9 still do (`doc/sweeps/2026-10-09-fish-crashlist.md`). The FPU is reported and complete, low memory and the vector table look like AmigaOS 3.1's, new processes, custom gadgets, input handlers, `InitResident()`, `SuperState()`, `DisplayAlert()`, `PRT:`, the console unit's font and Intuition's View now behave as on the reference, each verified with a probe.

## 0.11.30

Corpus apps (Phase 238): Scout (MUI), Oberon, ADPro, Asm-One, AQB, BTII and SIGMAth reach their windows as on AmigaOS 3.1; memory is laid out as on the reference (2 MB chip plus fast RAM), exec memory pools and memory handlers are complete, and the colorwheel, gradientslider and tapedeck gadgets are ported from AROS.

## 0.11.29

Legacy app items validated on AmigaOS 3.1 (Phase 234): BlitzBasic 2's editor, Cluster2's EXIT button, Directory Opus copying and its palette, and SysInfo's startup now end in reference goldens; blitter shifts and masks fixed.

## 0.11.28

Milestone M2 complete (Phase 222 closed): GELs, copper lists, PaletteExtra, VideoControl, CON: window options, InitResident and library versions now match AmigaOS 3.1; about 60 reference probes and 40 goldens guard the system libraries.

## 0.11.27

BCPL programs run (Phase 239, AROS m68k BCPL support): 1.x C: commands behave as on AmigaOS 3.1. Prefs fidelity (Phase 236): `C:IPrefs` applies `ENV:Sys/*.prefs` (screen mode, fonts, palette, input, locale, overscan, pointer) and lxa's defaults equal 3.1's.

## 0.11.26

Fred Fish compatibility (Phase 237): exec returns sign-extended results and keeps a1/d1 like AmigaOS 3.1 across device I/O, `ParentDir()` stops at assign roots; the mass-run harness now recognizes crashes on the reference (Software Failure requester). 241 of the 299 programs that crashed only on lxa now behave as on 3.1 (`doc/sweeps/2026-10-04-fish-crashlist.md`).

## 0.11.25

dos.library conformance (Phase 222a): ReadArgs matches AmigaOS 3.1 over ~180 probe cases, commands read their argument line from `Input()`'s buffer, buffered I/O reads and writes in 3.1's block sizes, CacheControl is complete, and libraries report 3.1's revisions.

## 0.11.24

ROM font fidelity (Phase 225): topaz 8 and a new topaz 9 are generated from a dump of AmigaOS 3.1's fonts and match it glyph for glyph, soft styles included; 15 rendering goldens are now identical to the reference. Fred Fish compatibility (Phase 237): dos.library works with any a6, `OpenLibrary()` compares versions like 3.1, bootstrapped programs get the 3.1 shell's stack and `pr_ReturnAddr`.

## 0.11.23

`C:NewShell`/`C:NewCLI` (WINDOW, FROM), CON: windows are interactive, CON: specifications with an empty title open; the twin runner's lxa side starts programs with non-interactive stdin/stdout like the reference's `RUN >file` (`LXA_STDIO_FILE`): vim 5.3 re-launches itself in its own console window as on AmigaOS 3.1.

## 0.11.22

API conformance (Phase 222d/e/f): Intuition windows, screens, requesters and string gadgets, every GadTools gadget kind and menu layout, locale, keymap (the complete 3.1 usa map), iffparse, icon, diskfont and clipboard.device match AmigaOS 3.1 in 22 new reference probes.

## 0.11.21

Commands start with the AmigaOS 3.1 register convention (D2 = stack size, D3/D4 = arguments, A0 = the caller's buffer, requested stack size at 4(sp)): Lattice 3.03-compiled programs no longer take a false stack overflow - 99 of 299 Fred Fish programs that crashed only on lxa now run.

## 0.11.20

Legacy app tests validated on AmigaOS 3.1 (Phase 224): reference goldens for DPaint, Devpac (incl. typing and Settings), Directory Opus and Typeface (incl. Preview) replace five pixel-count heuristics.

## 0.11.19

console.device no longer takes over the window's IDCMP: as on AmigaOS 3.1 it receives the input events the window's own IDCMP does not request (a window with `IDCMP_RAWKEY` gets the keys, its console none), follows window resizes by itself, and reports the window address in size-window raw events. `raw_events_unit` and the new `idcmp_console` test are validated on the reference; the DPaint startup golden now waits for the 4 s ownership splash.

## 0.11.18

Graphics and layers conformance (Phase 222b/c): lines, areas, flood fill, blits, Text()/TextExtent/TextFit and soft styles, layer ClipRects, damage, backfill hooks and refresh modes match AmigaOS 3.1 in six reference probes. `pr_SegList` is a segment array as on AmigaOS (detaching programs such as Directory Opus find their code at `[3]`).

## 0.11.17

App sweep (Phase 231): every corpus app is launched on lxa and AmigaOS 3.1 with each menu opened; divergences are ranked and clustered, and every cluster seen in two or more apps is owned by a roadmap phase (`doc/sweeps/2026-10-03-sweep.md`).

## 0.11.16

Fred Fish mass run (Phase 232): all 9932 executables from the Fred Fish collection run under lxa without crashing or stalling the emulator itself; crashes inside emulated programs behave like AmigaOS (held task / Guru) and are classified against a real AmigaOS 3.1 run (`doc/sweeps/2026-10-03-fish-massrun.md`).

## 0.11.15

Rendering matches AmigaOS 3.1 (Phase 223): Workbench screen and window chrome, system gadgets, menus, requesters, BOOPSI images and GadTools gadgets are checked pixel-by-pixel against the reference in 15 gallery goldens - the remaining differences are the ROM font's glyphs (Phase 225). API conformance probes for utility/exec/dos (Phase 222a) and fixes for Fred Fish programs (`Open("*")`, CLI stack-size convention).

## 0.11.14

Shell and C: commands match Workbench 3.1 (Phase 221): 11 parity scripts produce identical output on lxa and AmigaOS 3.1; 13 missing commands added (Which, SetDate, Lock, Relabel, IconX, ...). CPU faults now behave like AmigaOS (held tasks, Guru for faulting interrupt code), and several more emulator stalls found by the Fred Fish mass run are fixed.

## 0.11.13

Phase 220 complete: all 236 lxa test programs were run on a real AmigaOS 3.1 system; 197 now produce identical output on both, the rest are justified lxa-only or interactive tests. Hundreds of compatibility fixes across dos, exec, graphics, intuition, gadtools, layers, console and the devices came out of it. Several emulator crashes and stalls found by the Fred Fish mass run are fixed.

## 0.11.12

Reference-validated test programs (Phase 220, in progress): the dos, intuition, gadtools, icon, iffparse and datatypes test programs now produce the same output as on AmigaOS 3.1, with many compatibility fixes in those libraries. CPU exceptions follow the AmigaOS trap convention (a crashed task is held), several emulator crashes found by the Fred Fish mass run are fixed, and `LXA_OVERRIDE` can load a user's real Workbench 3.1 disk library for debugging (Phase 235).

## 0.11.11

App corpus (Phase 230): 36 applications are cataloged in `apps/` with compatibility ratings derived from twin runs against AmigaOS 3.1 (`apps/compat.yaml`, `python3 -m rdd dashboard`). liblxa now reports CPU exceptions (`lxa_get_exception_log`).

## 0.11.10

Relay trace (Phase 233): `LXA_TRACE` logs library calls, and `python3 -m rdd tracediff` finds the first call where lxa and AmigaOS 3.1 differ. dos.library `Close()`/`Seek()` return values now match AmigaOS; the first API probe (utility.library) and reference-captured outputs for 54 test programs are in the suite.

## 0.11.9

RDD loop (Phase 216): `python3 -m rdd loop` twin-runs all scenarios, replays the goldens, clusters divergences by root cause and writes a sweep report (`doc/sweeps/`); skills `rdd-reference` and `compat-sweep`. Milestone M1 (reference oracle) is complete.

## 0.11.8

Reference goldens (Phase 215): `tests/golden/` holds AmigaOS 3.1 snapshot bundles for 6 scenarios; `ctest -L golden` replays them on lxa and fails on any new divergence from the reference.

## 0.11.7

Comparator and report (Phase 214): `python3 -m rdd report` diffs lxa against the reference (Intuition tree, pen-index pixels, palette, text, output) and renders side-by-side composites; reviews are recorded as `findings.yaml` (first review: `doc/findings/`).

## 0.11.6

Twin runner (Phase 213): one YAML scenario (`tests/scenarios/`) runs unchanged on lxa and on real AmigaOS 3.1 (`cd tools && python3 -m rdd run ../tests/scenarios/*.yaml`), producing comparable snapshot bundles from both. The first runs already exposed divergences in Directory Opus and Deluxe Paint V startup.

## 0.11.5

Snapshot bundles (Phase 212): lxa and the real-AmigaOS reference now emit identical artifacts (Intuition tree JSON, pen-index snapshots, Text() logs; format in `doc/rdd-snapshot.md`). `tools/rdd/pylxa.py` drives lxa from Python through the new `liblxa.so`.

## 0.11.4

Reference guest agent (Phase 211): `lxaprobe` runs on the real AmigaOS 3.1 reference machine and, over the serial line, launches programs, waits for windows, dumps the Intuition tree as JSON, takes pen-index snapshots, injects input, hooks `Text()`, traces library calls and lists display modes. The `rtg` reference profile runs Workbench on an 800×600 uaegfx mode.

## 0.11.3

Menu/input scripting (Phase 204): tests select menu entries by path (`lxa_select_menu_path(0, "Project/Save As...")`) using the live MenuStrip geometry, split drags into begin/step/end to inspect state mid-drag, and read the current input qualifier. Completes milestone M0.

## 0.11.2

Reference system builder (Phase 210): `tools/refsys/` builds a fresh AmigaOS 3.1 hard-disk system from the user's Workbench ADFs and boots headless FS-UAE reference instances (A4000/040, warp mode) in about 1.6 s, as the oracle for reference-driven development.

## 0.11.1

Stub telemetry (Phase 203): every stub, partial implementation and empty library vector reports through `LXA_UNIMPLEMENTED`; `lxa.log` summarizes which ones a run hit, `lxa --strict-unimplemented` stops at the first stub, and `doc/stub-inventory.md` is the generated work list for the remaining system-library gaps.

## 0.11.0

Deterministic virtual time and measurable coverage (Phases 201–202). Test drivers now run on a deterministic virtual clock (25 MHz virtual CPU, cycle-derived VBlank/timer/DateStamp, idle time skipped): the same scenario produces byte-identical results, the full suite runs in ~22 s (was ~110 s) and passes 20/20 runs under load. `lxa --deterministic` gives the same clock on the command line. `make coverage` (with `-DLXA_COVERAGE=ON`) measures ROM and host line coverage and writes the per-LVO table to `doc/coverage/lvo-coverage.md`.

## 0.10.15

Roadmap & agent-docs reset (Phase 200): new reference-driven roadmap (Phases 200+), AGENTS.md updated for Claude Code with the RDD and clean-room rules, `apps/README.md` documents the manifest requirement.

## 0.10.14

DOpus text-hook test fixture fix (Phase 159c): re-enabled `TextHookCapturesDefaultPageButtonLabels` (formerly `DISABLED_TextHookCapturesKnownDOpusLabels`). Originally scoped as a "BltBitMap glyph-blit hook + glyph atlas detector" phase under the assumption that DOpus button-bank labels rendered via a custom blit path that bypassed `_graphics_Text()`. m68k-amigaos-objdump disassembly of `bin/DOPUS/libs/dopus.library` (per AGENTS.md §6.20) disproved the hypothesis — labels render via standard `graphics.library/Text()` (LVO -60) at file offset `0x4b6e` inside per-button paint helper `0x4a3e`, called from bank-window dispatcher `0x4902`. Root cause was two compounding test-fixture defects: (a) `DOpusTextHookTest` extended `LxaTest` instead of `LxaUITest`, denying it `WaitForEventLoop()`; (b) the bare 600-iter VBlank loop didn't give dopus.library's bank-paint dispatcher time to run. Switched the fixture to `LxaUITest` and adopted the proven `WaitForWindowDrawn + WaitForEventLoop(150) + RunCyclesWithVBlank(600) + flush+settle` sequence used by the working startup smoke test. Hook now captures `DOPUS.1`, `B/R/S/A`, `?/E/F/C/I/Q`, `All`, `Copy`, `Makedir`, `Hunt`, `Run` — every visible label on the default page. `Move`/`Rename` live on additional button pages reached by clicking page-navigation gadgets and are intentionally out of scope. End-of-SetUp screenshot capture added at `/tmp/dopus_text_hook_test.png` for visual triage of future regressions. No new ROM code, no new host API.

## 0.10.13

DirectoryOpus deeper workflows (Phase 159b): four new `dopus_gtest.cpp` interaction tests landed — `ZPathEntryAreaRespondsToClick` (lister-pane click survives without window loss), `ZButtonBankClickPreservesUI` (button-bank click does not crash; window count non-decreasing), `ZProjectMenuFirstItemActivates` (RMB-drag through Project menu Item[0] using `lxa_get_menu_info` for coordinates, ESC-dismiss any popup), and `ZWindowTitleDocumentsDOpusRTAbsence` (pins the "DOPUS.1" title and documents the DOpusRT/Phase 167 dependency for the version+memory string). Phase 159b item 3 (BltBitMap glyph hook to re-enable `DISABLED_TextHookCapturesKnownDOpusLabels`) promoted to its own **Phase 159c** because the implementation requires a glyph atlas detector + glyph→char mapping infrastructure that is multi-day work in its own right. 18/18 DOpus tests pass; full suite 77/77.

## 0.10.12

DirectoryOpus structural characterization (Phase 159).

## 0.10.9

`SetWindowTitles()` title-bar repaint (Phase 158): `_intuition_SetWindowTitles()` now redraws the window frame immediately after changing `window->Title`, so runtime title changes are visible without moving or refreshing the window. New `SetWindowTitles` sample, `setwindowtitles_gtest.cpp`, and DPaint Screen Format title-bar regression coverage.

## 0.10.8

Button / menu accelerator underline (Phase 157): `_graphics_Text()` renders `FSF_UNDERLINED` text with a 1-pixel underline, and GadTools labels now translate accelerator markers into underlined button/menu text. New `text_underline_gtest.cpp` coverage.

## 0.10.4

PROPGADGET recessed track-frame rendering (Phase 152): `_render_gadget()` PROPGADGET branch now draws a 3D recessed frame (shadow pen on top/left, shine pen on bottom/right) on the outer perimeter of every prop gadget that does not opt out via `PROPBORDERLESS`. Frame applies independently of `AUTOKNOB` so custom-knob prop gadgets also receive standard chrome. New `samples/intuition/propgadget.c` and `tests/drivers/propgadget_chrome_gtest.cpp` (7 tests) plus full-suite regression check (74/74 pass).

## 0.10.3

DPaint Screen Format custom-panel refresh validation (Phase 151): tightened `ScreenFormatDialogSectionsContainVisibleContent` to assert the Choose Display Mode custom list contains >200 non-background pixels, the Display Information and Credits headings are visible, and the text hook captures all three semantic headings. This confirms the existing initial `IDCMP_REFRESHWINDOW` path in `OpenWindow()` triggers DPaint's custom panel paint. Targeted DPaint regression passes.

## 0.10.2

`OpenMonitor()` / `CloseMonitor()` + `GfxBase->MonitorList` real implementation (Phase 150b): implemented monitor list initialization and lookup for default/PAL/NTSC monitor specs, added monitor-list coverage, and fixed DPaint Screen Format capture timing after window creation.

## 0.10.0

Deferred-paint trigger / forced full redraw (Phase 149): added `lxa_force_full_redraw()` host API with `EMU_CALL_INT_FORCE_FULL_REDRAW` (3030) — ROM VBlank hook walks FirstScreen→FirstWindow chain and sends `IDCMP_REFRESHWINDOW` to all eligible windows on demand. Fixed `display_read_pixel()` rootless-mode bug: in rootless mode `g_active_display` is NULL so all `CountScreenContent` calls silently returned 0; added fallback that reads from `display_window_t` pixel buffers with correct `host_x/host_y` coordinate translation. Added `lxa_set_active_window()` / `display_set_active_by_index()` API. Re-enabled `MaxonBasicTest.ZMenuDragPixelStability` with corrected scan region. 72/72 pass.

## 0.9.32

Typeface deeper workflows — textfield.gadget integration and Preview window (Phase 147c): root-caused `BGUI_EXTERNAL_GADGET` class failure (ExternalObject wrapping textfield.gadget was NULL because `InitExtClass()` fallback in `libfunc.c` was never reached); fixed by removing orphaned debug kprintfs that masked the control flow — `InitExtClass()` now correctly initializes in-process when the gadget file is absent. With ExternalObject working, `PreviewWndObj` is non-NULL and `WindowOpen` succeeds. Three new Typeface tests: `TextFieldGadgetLoads`, `PreviewWindowOpens`, `ZPreviewWindowHasContent`. 70/72 pass (2 pre-existing: maxonbasic_gtest, dopus_gtest).

## 0.9.31

Typeface window geometry investigation (Phase 147b): root-cause analysis confirmed that 194×138 is the correct BGUI minimum window size for Typeface on a first-run PAL/topaz-8 system. The 280×195 reference came from a saved-prefs state on FS-UAE, not a comparable baseline. Mathematical proof: `Box.Height=138` from Typeface's do-while loop; BGUI WinSize min-width=194 from CharGadget (8 cols × 20px) + PropObject(16) + borders. `WindowGeometryMatchesTarget` test asserts 194×138 ±4px. 72/72 pass.

## 0.9.30

Typeface custom-screen window chrome (Phase 147a): fixed per-screen-type host-window architecture; rootless+Workbench → each child window is its own X11 window; rootless+custom-screen → screen owns one host window with chrome rendered into the screen bitmap. New `WindowChromeIsRendered` test. 72/72 pass.

## 0.9.27

Intuition WZOOM gadget and Devpac border rendering (Phase 145): added `case GTYP_WZOOM:` to `_render_window_frame()` with outlined-rectangle imagery; WZOOM gadget created in `_create_window_sys_gadgets()` when `WFLG_HASZOOM` is set; `WA_Zoom` tag now sets `WFLG_HASZOOM`; `ZipWindow` behavior wired in `_handle_sys_gadget_verify`. New `ZoomWindow` sample. New `devpac_scrollbar_gtest.cpp` (3 tests). 71/71 pass.

## 0.9.26

ProWrite About dialog re-enabled (Phase 140): fixed View-menu drag coordinates (was using Project-menu x+240, now correctly targets View menu at x+396; item y was y+150 hitting Quit, now y+15 for the About item). `DismissWindow` now iterates gadgets in reverse order and clicks the first non-zero-size gadget, correctly targeting ProWrite's OK button (gadget[0], size 60×15). Diagnostic helper tests removed. Full suite 68/68.

## 0.9.21

GadTools submenu pixel test re-enabled (Phase 139): `GadToolsMenuPixelTest.SubmenuHoverDoesNotCorruptLowerMainItems` re-enabled with no code change required; the hang was already resolved by the Phase 132/133 menu compose + backing-store work. Verified stable across 5 consecutive runs. Full suite 68/68.

## 0.9.20

Resize-rendering test reliability fix (Phase 138): re-enabled `GadToolsGadgetsPixelTest.ResizeKeepsSizeGadgetBordersClean`. The size-gadget chrome WAS being re-rendered correctly after a resize — the test simply sampled the screen too early. `_intuition_SizeWindow` updates `Window->Width/Height` *before* invoking `_render_window_frame`, so polling `GetWindowInfo` for the final dimensions is not proof of rendering completion. Replaced the fixed 20-VBlank settle wait with an event-driven loop that polls the size-gadget pixel area until non-background pixels appear (proof that `_render_gadget` for `GTYP_SIZING` has executed). Also reverted a stray `LPRINTF(LOG_INFO)` in `_graphics_Draw` left over from Phase 134 debugging (per AGENTS §6.3). CMakeLists `gadtoolsgadgets_pixels_c_gtest` shard FILTER updated to include the re-enabled test. Full suite 68/68.

## 0.9.19

RunCommand exit-code propagation (Phase 137): `_dos_RunCommand` previously installed `pr_ExitCode`/`pr_ExitData` *after* `_dos_CreateNewProc` had already enqueued the child and yielded to it, so a fast child could call `Exit(rc)` before the runcommand cleanup was wired up — the child's return code was lost and the parent always saw `result == -1`. `_dos_CreateNewProc` now honors the RKRM `NP_ExitCode` / `NP_ExitData` tags and threads a user-supplied exit callback through `lxa_dos_process_exit_cleanup` (so internal teardown still runs first), and `_dos_RunCommand` passes its result-capture callback via those tags atomically as part of process construction. `DosTest.LoadSegRuntime` re-enabled; full suite 68/68.

## 0.9.9

BlitzBasic 2 ted editor deep dive (Phase 135): original blitter/copper hypothesis invalidated by instrumentation — BB2 emits zero blitter and zero copper writes during startup. Real root cause: BB2 opens an "About BlitzBasic 2" requester with garbage requested coordinates (LE=32614, TE=32729) and `WaitPort()`s on its UserPort, blocking the editor until the user clicks "OKEE DOKEE". The pre-existing off-screen clamp in `_intuition_OpenWindow` clipped the requester to a single pixel at (639,255), making the dismiss button unreachable. Fix: when a requested window position would place the window mostly off-screen, recenter it on the screen instead of clipping to the edge. Also: RAWKEY events now route to `IntuitionBase->ActiveWindow` instead of the window under the mouse pointer (real Amiga semantics), so BB2 receives keyboard input correctly after the requester is dismissed. `StartupOpensVisibleIdeWindow` flipped from upper-bound (`<10` non-gray pixels) to lower-bound (`>1000`) assertion. All 10 BB2 driver tests pass; About requester + PROJECT menu render correctly (verified via `tools/screenshot_review.py`).

## 0.9.8

DirectoryOpus button bank rendering (Phase 134): root cause diagnosed via Phase 130 text hook — DOpus renders its main button bank (Copy/Move/Rename/Makedir/Hunt/Run/Comment etc.) via a VBlank-driven timer event that fires ~400 VBlanks after startup, beyond the previous 150-iteration settle window. Fixed by bumping settle to 600 VBlank iterations. `TextHookCapturesKnownDOpusLabels` now asserts specific button-bank label words. All diagnostic LPRINTFs from the previous investigation session cleaned up.

## 0.9.7

Menu double-buffering (Phase 133): `_render_menu_bar()` and `_render_menu_items()` in `lxa_intuition.c` now render into a persistent off-screen compose BitMap and atomic-`BltBitMap` the completed frame to the screen, eliminating pixel flicker during menu drags on ASM-One and MaxonBASIC. `ZMenuFlickerCheck` upgraded to a ±5% pixel-stability assertion; new `ZMenuDragPixelStability` test guards the MaxonBASIC editor area against menu residue. Full suite 67/67 pass.

## 0.9.6

SMART_REFRESH backing store validation (Phase 132): new `BackingStoreTest` sample (`samples/intuition/backingstoretest.c`) drives a dialog-over-window obscure/uncover cycle through three deterministic stages; new `backingstore_gtest.cpp` driver (4 tests) probes pixels in the formerly-obscured region and proves Phase 111's backing store correctly restores SMART_REFRESH content on uncover. Defensive `IS_SMARTREFRESH` skip in `DamageExposedAreas()` removed; apps now receive correct IDCMP_REFRESHWINDOW messages on uncover (matching real Amiga behavior) without losing pixels. Full suite 67/67 pass.

## 0.9.5

Intuition event log + menu introspection (Phase 131): circular 256-entry event log (`lxa_push_intui_event`, `lxa_drain_intui_events`) records `OpenWindow`/`CloseWindow`/`OpenScreen`/`CloseScreen` events from `lxa_dispatch.c`; `lxa_get_menu_strip()` traverses the emulated Intuition `MenuStrip` linked list to expose menu titles, item names, enabled/checked state, and geometry; `LxaTest::DrainEvents()`, `GetMenuStrip()`, `GetMenuNames()` helpers added to the test framework. Tests in simplemenu, maxonbasic, devpac, and api drivers.

## 0.9.4

Text() interception (Phase 130): `lxa_set_text_hook()` / `lxa_clear_text_hook()` via `EMU_CALL_GFX_TEXT_HOOK`; ROM `_graphics_Text()` fires the hook on every render call; semantic text assertions in api, dopus, and kickpascal drivers.

## 0.9.3

Screen-mode emulation (Phase 128 + Phase 129 partial): display pipeline optimization with dirty-region scanline tracking and SSE2 planar-to-chunky acceleration; ROM-side screen-mode virtualization complete — `g_known_display_ids[]` expanded to 36 ECS entries, `GetDisplayInfoData(DTAG_DIMS)` returns realistic raster ranges, `BestModeIDA()` honors `DIPFMustHave`/`MustNotHave`, `OpenScreenTagList()` accepts RTG-depth requests and maps unknown display IDs to the closest physical mode (Wine strategy). PPaint and FinalWriter validation deferred to Phase 139 (RTG app validation via Picasso96).

## 0.9.1

Memory access fast paths (Phase 127): direct bswap-based 16/32-bit RAM and ROM reads/writes; `__builtin_expect` hints on hot paths.

## 0.9.0

Profiling infrastructure (Phase 126): per-EMU_CALL counters + timing; `--profile` flag; `tools/profile_report.py`; baseline latency tests across six app drivers.

## 0.8.90

`lxa.c` decomposition (Phase 125): 9,960-line monolith split into `lxa_custom.c`, `lxa_dispatch.c`, `lxa_dos_host.c`, `lxa_internal.h`, `lxa_memory.h`; `lxa.c` reduced to ~1,658 lines.
