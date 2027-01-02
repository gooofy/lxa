# Applications on lxa

Amiga programs that run on lxa, with a rating of how well. The authors of those in the overview gave them away free of charge; the terms are in each entry. They were rated with lxa 0.15.0 to 0.17.0.

The results of 29 more, most of them commercial, are in a table without pictures: [Other programs](#other-programs).

**The programs are not part of lxa.** To try one:

1. Build lxa, see [Building from Source](../README.md#building-from-source). The command below also needs Python 3 with PyYAML.
2. Get the program from the address in its entry; the version there can differ from the one tested. Most come as `.lha` archives, which `lha x` unpacks.
3. Put it into the directory `lxa-apps` beside the lxa repository (or the one that `LXA_APPS` names), so that the program is where its entry says, with the same capital letters in the first directory name.
4. Start it from the repository with `rdd play`, which works on a copy of its own:

```bash
cd tools
python3 -m rdd play ACE
```

Any other Amiga program starts with `lxa path/to/program`.

## Ratings

A rating is the result of running the same steps on lxa and on AmigaOS 3.1 in an emulator, and comparing the two. It says nothing about what was not tried. "Start" means that only what the program shows first was compared, "workflow" that it was also used, for what its entry names.

The pictures on this page show lxa's own look. The comparison itself was made with the fonts, gadget images and pointers of AmigaOS 3.1 loaded into lxa ([look.md](look.md)), because only then can two screens be compared pixel by pixel. So where an entry says that pictures are the same, it means those, not the ones shown here.

| Rating | Meaning |
|---|---|
| **Platinum** | Everything compared is the same as on AmigaOS 3.1: pictures, windows, menus, saved files. |
| **Gold** | The same, except for small differences in the picture. |
| **Silver** | Every step works, but something looks or is saved differently. |
| **Bronze** | It starts, but a later step fails that works on AmigaOS 3.1. |
| **Garbage** | It crashes or does not open its window. |
| **Untested** | There is no usable comparison with AmigaOS 3.1. |

## Overview

| Program | What it is | Rating | Tested |
|---|---|---|---|
| [ACE BASIC (AIDE)](#ACE) | ACE BASIC compiler with the AIDE integrated environment | Platinum | start |
| [AmiBlitz3](#AmiBlitz3.15) | BASIC compiler with its own editor | Platinum | workflow |
| [AmigaWriter (demo version)](#AmigaWriterDemo2.20) | Word processor with frames, footnotes and TrueType fonts (demo version) | Platinum | workflow |
| [AQB](#AQB-0.8.2) | BASIC compiler with integrated editor | Platinum | workflow |
| [ASM-One](#Asm-One) | 68000 assembler IDE for AmigaOS | Platinum | start and more |
| [Asm-Pro](#ASMPro1.23) | 68000 to 68060 assembler with its own editor and debugger | Platinum | workflow |
| [DICE-nx](#DICE-nx3.20) | C compiler with assembler, linker, make and the editor dme | Platinum | workflow |
| [Directory Opus 5](#DirectoryOpus5) | File manager with its own desktop | Platinum | workflow |
| [M2Amiga](#M2Amiga4.4) | Modula-2 compiler with its own editor | Platinum | workflow |
| [PageStream (demo version)](#PageStreamDemo2.22) | Desktop publishing program with columns, drawing tools and outline fonts (demo version) | Platinum | workflow |
| [ProTracker](#ProTracker4.1) | Music tracker for Amiga modules | Platinum | workflow |
| [Scout](#Scout) | System monitor (MUI) | Platinum | start |
| [Typeface](#Typeface) | Bitmap font editor (BGUI) | Platinum | start |
| [Vim](#vim-5.3) | Vi IMproved text editor | Platinum | start and more |
| [SnoopDos](#SnoopDos) | DOS/exec call monitor (patches library vectors) | Silver | start |
| [SysInfo](#SysInfo) | System information utility | Silver | workflow |

<a id="ACE"></a>
## ACE BASIC (AIDE)

ACE BASIC compiler with the AIDE integrated environment.

![The main window of AIDE](apps/ACE.png)

- **Rating**: Platinum, with lxa 0.17.0
- **What was tested**: Starts. What it shows first was compared with AmigaOS 3.1; working with it was not.
- **Known faults**: None seen in the test.
- **Version**: 2.4b / AIDE 2.04
- **License**: GPL (ACE); AIDE is freely distributable (README_FIRST and Gnu_Public_Lisence.html; aide/AIDE.doc)
- **Get it**: <https://aminet.net/package/dev/basic/ace_final>
- **Install**: Rename the directory `ACE_GPL_Release` to `ACE`.
- **Start**: `python3 -m rdd play ACE`, with the program at `lxa-apps/ACE/aide/AIDE v2.04`

<a id="AmiBlitz3.15"></a>
## AmiBlitz3

BASIC compiler with its own editor.

![AmiBlitz3 with a short program in the editor and the flower that it draws](apps/AmiBlitz3.15.png)

- **Rating**: Platinum, with lxa 0.15.0
- **What was tested**: Workflow. Examples were opened with the file requester, saved under a new name, compiled and run: one draws with the mouse and takes it back, one turns 3D objects on a screen of its own. A typed program was compiled and run twice, one with a mistake shows the error and its line. All looks the same as on AmigaOS 3.1.
- **Known faults**: The guides in its Help menu do not open, because lxa cannot show AmigaGuide texts yet. Programs that write to the Amiga's display hardware themselves, such as those in `Blitzmode examples`, show nothing. When the editor's scroll bar is dragged fast, the text can stop at a place other than the one where the bar was let go; dragging it again, slower, helps. The arrows of the scroll bar do nothing, on AmigaOS 3.1 neither.
- **Version**: 3.15
- **License**: GPL-2.0-or-later (Docs/AmiBlitz3.guide, "Program Licenses"; some of the libraries that come with it have their own)
- **Get it**: <https://github.com/AmiBlitz/AmiBlitz3/releases>
- **Needs**: Only for its debugger and the programs in `Tools`, which ask for it but start without it: reqtools.library, from <https://aminet.net/package/util/libs/ReqToolsUsr>, in `Libs`. A tool that is started by itself, not from the editor, has to be told of that drawer, which has more that the tools need: `lxa --assign-add LIBS=AmiBlitz3.15/Libs AmiBlitz3.15/Tools/AB3LibsManager`. Or copy the files of `Libs` into `LIBS:`, the drawer for all programs
- **Install**: Unpack the archive; its drawer `AmiBlitz3.15` is used as it is; the editor and the compiler need no other library.
- **Start**: `python3 -m rdd play AmiBlitz3.15`, with the program at `lxa-apps/AmiBlitz3.15/AmiBlitz3`

<a id="AmigaWriterDemo2.20"></a>
## AmigaWriter (demo version)

Word processor with frames, footnotes and TrueType fonts (demo version).

![AmigaWriter (demo version): an invitation in the program's own TrueType font, with a picture that the text flows around and a text box with a border](apps/AmigaWriterDemo2.20.png)

- **Rating**: Platinum, with lxa 0.15.0
- **What was tested**: Workflow. A letter was typed, corrected, searched and replaced, marked, cut and pasted, with other sizes, bold, italic, underlined and centered text. A leaflet got a picture that the text flows around, moved and made smaller, a text box and a footnote, and was shown as a whole page. The windows for paragraphs, characters, boxes, the document and the settings were opened, one of its own documents and a Word document of its own were read, with fonts replaced, and it was left with a text not saved. The pictures are the same as on AmigaOS 3.1. It was used on a screen with 8 colors and, with a graphics card, with 256, where its fonts are smoothed.
- **Known faults**: The Compugraphic fonts CG Times and CG Triumvirate of Workbench 3.1 are in its lists but cannot be used, because lxa has no bullet.library yet: its manual and its advertisement, which are set in them, ask for another font. The picture in its window About is dithered in another way than on AmigaOS 3.1. As there, JPEG pictures stay empty frames without a datatype for them, and the spelling checker found nothing in words that are wrong. Not tried: printing, exporting as RTF or ASCII, chapters, the table of contents and linked text boxes.
- **Version**: 2.20
- **License**: Demo version of a commercial program, given out by its publisher, HAAGE & PARTNER, on Aminet (ReadMe in the program's directory, and the readme on Aminet)
- **Get it**: <https://aminet.net/package/text/dtp/AW2.20-Demo>
- **Demo version**: It cannot save: Save only shows the window About. By its readme it prints the word DEMO over each page.
- **Needs**: The font helvetica.font of Workbench 3.1.
- **Install**: The archive is `AW2.20-Demo.lha`. Its drawer `AmigaWriter2Demo/68K-Version` becomes `AmigaWriterDemo2.20`; copy `AmigaWriter2Demo/sys-libs/wizard.library` into its `libs`. The installer, NewWPA8 and SetPatch are not needed.
- **Start**: `python3 -m rdd play AmigaWriterDemo2.20`, with the program at `lxa-apps/AmigaWriterDemo2.20/AmigaWriterDemo`

<a id="AQB-0.8.2"></a>
## AQB

BASIC compiler with integrated editor.

![AQB with a short BASIC program in the editor and the window it draws into](apps/AQB-0.8.2.png)

- **Rating**: Platinum, with lxa 0.15.0
- **What was tested**: Workflow. An example was opened with the file requester and saved under a new name; a typed program was compiled and run. Saved files and pictures are the same as on AmigaOS 3.1.
- **Known faults**: None seen in the test.
- **Version**: 0.8.2
- **License**: MIT (LICENSE in the project's repository)
- **Get it**: <https://github.com/gooofy/aqb/releases>
- **Install**: The archive is `aqb-0.8.2.lha`. Rename its directory `aqb` to `AQB-0.8.2`.
- **Start**: `python3 -m rdd play AQB-0.8.2`, with the program at `lxa-apps/AQB-0.8.2/aqb`

<a id="Asm-One"></a>
## ASM-One

68000 assembler IDE for AmigaOS.

![ASM-One with a short program in the editor](apps/Asm-One.png)

- **Rating**: Platinum, with lxa 0.15.0
- **What was tested**: Starts, and more than what it shows first was compared with AmigaOS 3.1. Its choice of a screen mode was used with the mouse; the editor was not compared with AmigaOS 3.1.
- **Known faults**: None seen in the test.
- **Version**: 1.48
- **License**: freeware, released on Aminet by its author (readme of the package)
- **Get it**: <https://aminet.net/package/dev/asm/ASM-One>
- **Needs**: reqtools.library: from <https://aminet.net/package/util/libs/ReqToolsUsr>, in that archive's `ReqTools/libs`
- **Install**: Unpack the archive in a new directory `lxa-apps/Asm-One/bin/ASM-One`: it has none of its own. reqtools.library goes into `Libs` there.
- **Start**: `python3 -m rdd play Asm-One`, with the program at `lxa-apps/Asm-One/bin/ASM-One/ASM-One_V1.48`

<a id="ASMPro1.23"></a>
## Asm-Pro

68000 to 68060 assembler with its own editor and debugger.

![Asm-Pro with an example in the editor, the registers in the debugger, and the window that the example opens](apps/ASMPro1.23.png)

- **Rating**: Platinum, with lxa 0.15.0
- **What was tested**: Workflow. A program was typed, assembled and run, its symbols, memory and code were looked at, a mistake was found by its line and corrected, single steps were made in the debugger with its registers, and source and program were saved and loaded again. The menus, the file requester and three windows of preferences were used. Asm-Pro assembled its own source: 211356 bytes, the same as on AmigaOS 3.1, as are the other saved programs and every compared picture.
- **Known faults**: Commands started with `Y` run, while on AmigaOS 3.1 most of them end with "not enough memory available". The free memory shown, the times and the size of the proposed stack are lxa's own. Not tried: a printer, plugins, saved preferences, the FPU and MMU views, other processors than the 68020 and programs that take over the hardware.
- **Version**: 1.23
- **License**: source released by its author, 2000 (AsmPro_OpenSource.readme)
- **Get it**: <https://aminet.net/package/dev/asm/ASMPro1.23>
- **Needs**: The older package 1.18, <https://aminet.net/package/dev/asm/AsmPro1.18src>, and reqtools.library, <https://aminet.net/package/util/libs/ReqToolsUsr>. Its source, <https://aminet.net/package/dev/asm/ASMPro1.23src>, has the include files
- **Install**: Version 1.23 is an update, so the order matters. First unpack `AsmPro1.18src.zip` and rename its directory `AsmPro` to `lxa-apps/ASMPro1.23`. Then unpack `ASMPro1.23.lha` over it, replacing files. Put `reqtools.library` from the directory `ReqTools/libs` of `ReqToolsUsr.lha` into a new directory `Libs` there, and unpack `ASMPro1.23src.lha` into a new directory `Source` there. To begin: choose a screen mode and accept the workspace, then type `r rings.s` to load the example, `a` to assemble and `j` to run it. Esc changes between the command line and the editor.
- **Start**: `python3 -m rdd play ASMPro1.23`, with the program at `lxa-apps/ASMPro1.23/ASMPro`

<a id="DICE-nx3.20"></a>
## DICE-nx

C compiler with assembler, linker, make and the editor dme.

![DICE-nx: its editor dme with an example in C, the shell in which it was compiled, and the curve that it draws](apps/DICE-nx3.20.png)

- **Rating**: Platinum, with lxa 0.15.0
- **What was tested**: Workflow. Programs of one and of several files were compiled, assembled, linked and run, with floating point and with a window of their own, built with dmake, and refused with the right messages where they had mistakes. DICE-nx built its own assembler and its own dmake from their sources: the files are the same as those of the archive. In dme a text was typed, searched, changed with commands and saved, with two windows and its menus. Compiled files, texts and pictures are the same as on AmigaOS 3.1.
- **Known faults**: dme draws a changed page more slowly than on AmigaOS 3.1. Its command `execute` starts nothing, on AmigaOS 3.1 neither: it needs a device `NULL:` that is not there. The archive has no libraries for register arguments and for profiling. Not tried: dme's ARexx port, programs for AmigaOS 1.3 or for a ROM, the profiler, and the tools that make libraries and headers for other compilers.
- **Version**: 3.20
- **License**: BSD-3-Clause (LICENSE in the program's directory)
- **Get it**: <https://github.com/dice-nx/dice-nx>
- **Install**: The archive is `DICE-nx-3.20.0.lha`. Its directory `DICE-nx-3.20.0` becomes `DICE-nx3.20`. Nothing needs to be installed. The compiler runs in the shell window below the editor: save the text with F9, then type `dcc curves.c -lm` and `curves` there. `doc/dme.doc` and `doc/dcc.doc` describe the commands.
- **Start**: `python3 -m rdd play DICE-nx3.20`, with the program at `lxa-apps/DICE-nx3.20/bin/dme`

<a id="DirectoryOpus5"></a>
## Directory Opus 5

File manager with its own desktop.

![The desktop of Directory Opus 5 with two listers, one of them with icons, and a button bank](apps/DirectoryOpus5.png)

- **Rating**: Platinum, with lxa 0.15.0
- **What was tested**: Workflow. Files were copied, renamed and deleted with two listers, a drawer was made, the settings and a file's pop-up menu were opened; all looks the same as on AmigaOS 3.1.
- **Known faults**: Its on-line help does not open, because lxa cannot show AmigaGuide texts yet; the same goes for all that it leaves to the Workbench's MultiView, which is not part of lxa.
- **Version**: 5.108
- **License**: AROS Public License 1.1 (COPYING and README.md of the source repository; parts of others: Help/THIRD_PARTY_NOTICES.md)
- **Get it**: <https://github.com/BlitterStudio/dopus5/releases>
- **Install**: Unpack the archive, rename its drawer `DOpus5` to `DirectoryOpus5`, and copy the contents of `IconSets/MagicWB/DOpus5` over it. Only this drawer is needed.
- **Start**: `python3 -m rdd play DirectoryOpus5`, with the program at `lxa-apps/DirectoryOpus5/DirectoryOpus`

<a id="M2Amiga4.4"></a>
## M2Amiga

Modula-2 compiler with its own editor.

![M2Amiga's editor on its own screen with an example in Modula-2 that it has just compiled: no mistake was found](apps/M2Amiga4.4.png)

- **Rating**: Platinum, with lxa 0.15.0
- **What was tested**: Workflow. An example was edited, compiled, linked and run from the editor. A compiler error was found with the editor's keys, three modules were built with m2make, and M2Debug showed where a program had crashed. Pictures, texts and compiled programs are the same as on AmigaOS 3.1, also when M2Amiga's own m2make was built from its sources.
- **Known faults**: M2Debug misses a very short click (under about 0.07 seconds) into one of its windows that is not active: the window becomes active, and the click has to be made again. Not tried: the compiler's options, large programs in M2Debug, a screen of the graphics card, `m2cache`, `LoadRes`, `m2project`, `M2LibLink`, and the tools that show object and symbol files. The debugger looks at a program after it has crashed; it has no single steps, on AmigaOS 3.1 neither.
- **Version**: 4.4
- **License**: MIT (README in the program's directory)
- **Get it**: <https://m2amiga.claudio.ch/>
- **Install**: The archive is `binaries-4.4.zip`. Its directory `M2Amiga-4.4` becomes `M2Amiga4.4`. The editor and its messages are in German. Ctrl-\ compiles the text; Ctrl-X and then ! run a command, such as `m2l Rosette`, which links it.
- **Start**: `python3 -m rdd play M2Amiga4.4`, with the program at `lxa-apps/M2Amiga4.4/m2emacs`

<a id="PageStreamDemo2.22"></a>
## PageStream (demo version)

Desktop publishing program with columns, drawing tools and outline fonts (demo version).

![PageStream (demo version): the first page of a small garden newspaper with a headline, a text in the left column, a picture and a filled box in the right one, on its screen with 16 colors](apps/PageStreamDemo2.22.png)

- **Rating**: Platinum, with lxa 0.15.0
- **What was tested**: Workflow. A leaflet was laid out: columns, an ASCII text that flows from one to the next, words made bold, italic, outlined, underlined and larger, the text centered and set left, all six typefaces, a typing mistake put right, hyphenation in narrow columns, a second page, the master page and views from the full page to 200 %. Boxes, a circle, a line and a polygon were drawn, filled, put in order, moved, made smaller and grouped, and a picture was placed that the text flows around. The windows for fonts, fill patterns, the printer and printing were opened, and it was left with a document not saved. The pictures are the same as on AmigaOS 3.1. It was used by hand on its screens with 4 and 16 colors.
- **Known faults**: None known in lxa. lxa has no printer: what is printed to PAR: or SER: is lost. Printing to a file does nothing, on AmigaOS 3.1 neither. Of the program itself, on AmigaOS 3.1 as well: pictures are drawn in black and white, a second text cursor or the frame of a new column can stay behind until the page is drawn again, the arrows of the scroll bars move once a click, and the spelling checker found nothing to say about a correct text. Not tried: documents and templates (none come with the demo), kerning, tags, color separation, the drivers for other printers, and pictures other than IFF.
- **Version**: 2.22
- **License**: Demo version of a commercial program, given out by its publisher, Soft-Logik Publishing, on Aminet (ReadMe in the program's directory)
- **Get it**: <https://aminet.net/package/text/dtp/pgs22demo>
- **Demo version**: It cannot save: Save, Save As, Save As Template and Export/Graphics are disabled. By its readme it prints a banner across each page.
- **Install**: The archive is `pgs22demo.lha`. Its drawer becomes `PageStreamDemo2.22`; nothing else has to be copied.
- **Start**: `python3 -m rdd play PageStreamDemo2.22`, with the program at `lxa-apps/PageStreamDemo2.22/PageStream2Demo`

<a id="ProTracker4.1"></a>
## ProTracker

Music tracker for Amiga modules.

![ProTracker with a short tune of our own in the pattern editor; the letters are the program's own](apps/ProTracker4.1.png)

- **Rating**: Platinum, with lxa 0.15.0
- **What was tested**: Workflow. A module was loaded with the disk page, notes were typed, and it was saved and loaded again; the file, the settings, the help and a sample's page are the same as on AmigaOS 3.1. What it gives the sound chip was compared for 34 seconds of a tune with samples, slides, vibrato and other effects: every value is the same. Recording notes while it plays was tried on lxa only: they are on the screen within 65 ms, and the tune scrolls evenly.
- **Known faults**: It needs the graphics card (`lxa --rtg`), because its other display is made by the Amiga's display hardware, which lxa does not show. It never waits, so it keeps one core of the computer busy for as long as it runs, also when it does nothing. The window on the Workbench that it offers instead of its own screen needs a Workbench with more colors than lxa's. Only modules with four tracks were tried; modules with more, AHI, MIDI and sampling were not.
- **Version**: 4.1.2.1
- **License**: freely distributable (ProTracker4.1.guide, "Copyright and licence")
- **Get it**: <https://github.com/akustikrausch/protracker4/releases>
- **Needs**: Only for modules packed with PowerPacker: powerpacker.library, from <https://aminet.net/package/util/libs/pplib16>, in a new directory `libs` beside the program
- **Install**: Unpack the archive; its drawer `ProTracker41` is used as it is. Start it with `lxa --rtg ProTracker41`.
- **Start**: `python3 -m rdd play ProTracker4.1`, with the program at `lxa-apps/ProTracker4.1/ProTracker41`

<a id="Scout"></a>
## Scout

System monitor (MUI).

![Scout with its list of the open libraries](apps/Scout.png)

- **Rating**: Platinum, with lxa 0.15.0
- **What was tested**: Starts. What it shows first was compared with AmigaOS 3.1; working with it was not.
- **Known faults**: None seen in the test.
- **Version**: 37.290
- **License**: freeware, may be copied unchanged (help/english/scout-39.guide, "Copyright")
- **Get it**: <https://aminet.net/package/util/moni/Scout_os3>
- **Needs**: MUI 3.8 (shareware, not included): <https://aminet.net/package/util/libs/mui38usr>
- **Install**: Two copies are needed: what is in `MUI/Libs` of the MUI archive goes into `Scout/libs`, then what is in `Scout/MUI` into `Scout/libs/mui`. MUI's installer is not used.
- **Start**: `python3 -m rdd play Scout`, with the program at `lxa-apps/Scout/Scout.os3`

<a id="Typeface"></a>
## Typeface

Bitmap font editor (BGUI).

![Typeface with the topaz font and the & character in the editor](apps/Typeface.png)

- **Rating**: Platinum, with lxa 0.15.0
- **What was tested**: Starts. What it shows first was compared with AmigaOS 3.1; working with it was not.
- **Known faults**: None seen in the test.
- **Version**: 1.24
- **License**: freely distributable for no more than a nominal fee, not as part of a commercial package; copyright of the author (Typeface.guide)
- **Get it**: <https://aminet.net/package/text/font/Typeface124>
- **Start**: `python3 -m rdd play Typeface`, with the program at `lxa-apps/Typeface/Typeface`

<a id="vim-5.3"></a>
## Vim

Vi IMproved text editor.

![Vim with a short text in insert mode](apps/vim-5.3.png)

- **Rating**: Platinum, with lxa 0.15.0
- **What was tested**: Starts, and more than what it shows first was compared with AmigaOS 3.1. Text was typed and looks the same.
- **Known faults**: None seen in the test.
- **Version**: 5.3
- **License**: charityware: free to use and copy (README.txt, "COPYING", and doc/uganda.txt)
- **Get it**: <https://aminet.net/package/text/edit/vim53big>
- **Install**: Unpack also <https://aminet.net/package/text/edit/vim53rt>, with the help and a library that Vim needs; both archives fill the same directory `vim-5.3`.
- **Start**: `python3 -m rdd play vim-5.3`, with the program at `lxa-apps/vim-5.3/Vim`

<a id="SnoopDos"></a>
## SnoopDos

DOS/exec call monitor (patches library vectors).

![SnoopDos with the window that chooses which functions to watch](apps/SnoopDos.png)

- **Rating**: Silver, with lxa 0.17.0
- **What was tested**: Starts. What it shows first was compared with AmigaOS 3.1; working with it was not.
- **Known faults**: None is known. SnoopDos lists what the program does that takes the pictures on AmigaOS 3.1, so the two pictures can never be the same.
- **Version**: 3.11
- **License**: freely distributable, not for profit and unchanged (SnoopDos.guide, "Distribution")
- **Get it**: <https://aminet.net/package/util/moni/SnoopDos>
- **Install**: Unpack the archive in a new directory `lxa-apps/SnoopDos`: it has none of its own.
- **Start**: `python3 -m rdd play SnoopDos`, with the program at `lxa-apps/SnoopDos/snoopdos`

<a id="SysInfo"></a>
## SysInfo

System information utility.

![SysInfo 4.4 after its speed test; the numbers depend on the computer that lxa runs on](apps/SysInfo.png)

- **Rating**: Silver, with lxa 0.17.0
- **What was tested**: Workflow. The pages for memory, boards and disk drives were opened, the lists of libraries and devices shown, the instruction cache switched off and on, the speed measured and the window for printing opened. Apart from the faults below, all looks the same as on AmigaOS 3.1; the measured numbers were not compared.
- **Known faults**: The MMU is shown as not in use, no expansion boards are found, the lists of libraries, devices, resources, ports and tasks differ, and so do some addresses in memory. The speed it measures depends on your computer. The clock rate it then gives, 7.09 MHz, is wrong on any fast computer, with AmigaOS 3.1 in an emulator, too.
- **Version**: 4.4
- **License**: freely distributable, not for profit and unchanged; its authors ask for a donation (SysInfo.guide, "Distribution conditions" and "Donations")
- **Get it**: <https://aminet.net/package/util/moni/SysInfo>
- **Install**: Make the directory `lxa-apps/SysInfo/bin` and unpack the archive there, so that its directory `SysInfo` is in `bin`.
- **Start**: `python3 -m rdd play SysInfo`, with the program at `lxa-apps/SysInfo/bin/SysInfo/SysInfo`

## Other programs

These programs are sold or shareware, their terms are not known to us, or they are other versions of free programs above. lxa does not contain them and does not say where to get them. A program that is not on this page has not been tried, or there was nothing to compare; the names belong to their owners.

| Program | Version | What it is | Rating | Tested | With lxa |
|---|---|---|---|---|---|
| AmiBlitz3 | 3.7.4 | BASIC compiler with its own editor | Gold | workflow | 0.15.0 |
| AmigaBASIC | 1.2 | Microsoft BASIC interpreter for the Amiga | Gold | workflow | 0.17.0 |
| AmigaOberon (OEd) | 3.10 | Oberon-2 compiler with the OEd editor | Silver | workflow | 0.15.0 |
| Art Department Professional | 2.5.1 | ASDG image processing | Platinum | workflow | 0.17.0 |
| Asm-Pro | 1.17 | 68000 assembler with its own editor | Platinum | start and more | 0.15.0 |
| Aztec C | 5.0a | Manx Aztec C compiler (command line) | Platinum | workflow | 0.17.0 |
| BeckerText II | 2.x | Data Becker word processor (German) | Silver | workflow | 0.17.0 |
| Blitz Basic 2 | 1.70 | BASIC compiler and IDE (Acid Software) | Platinum | start | 0.15.0 |
| Cluster 2 | 2.00 | Oberon-like compiler IDE (custom-rendered UI) | Gold | workflow | 0.15.0 |
| Deluxe Paint V | 5.2 | Electronic Arts' bitmap paint program | Silver | workflow | 0.15.0 |
| Devpac | 3.18 | HiSoft 68000 assembler IDE | Platinum | start | 0.15.0 |
| Directory Opus | 4.12 | Two-pane file manager | Gold | start | 0.15.0 |
| EdWord Professional | 6.0 | Text editor | Gold | start and more | 0.15.0 |
| Final Writer (German) | 5.05 | SoftWood word processor | Silver | workflow | 0.15.0 |
| FontView | 3.1 | Font viewer | Gold | start and more | 0.15.0 |
| GadToolsBox | 3.0 | GadTools GUI designer / source generator | Platinum | start | 0.17.0 |
| GFA-BASIC | 3.041 | GFA BASIC interpreter | Silver | workflow | 0.15.0 |
| KickPascal 2 | 2.0 | Integrated Pascal development environment | Gold | workflow | 0.15.0 |
| MaxonBASIC | 3.00 | BASIC compiler IDE (German) | Platinum | start | 0.15.0 |
| MaxonDevelop (Maxon C++ 4 Pro) | 4.0 | C/C++ IDE | Bronze | start and more | 0.15.0 |
| PageStream | 2.1 | Desktop publishing program (Soft-Logik) | Platinum | workflow | 0.15.0 |
| Personal Paint | 2.1 | Cloanto bitmap paint program | Silver | start | 0.15.0 |
| Professional Page | 4.0a | Desktop publishing program (Gold Disk) | Silver | workflow | 0.15.0 |
| ProWrite | 3.3 | New Horizons word processor | Silver | workflow | 0.15.0 |
| ReDit | 2.0 | Resource / GUI editor | Gold | start | 0.15.0 |
| ReSource | 6.06 | Interactive disassembler | Platinum | start | 0.15.0 |
| SIGMAth (demo) | 2.2 | Mathematics package demo (German) | Silver | start | 0.15.0 |
| SIGMAth 2 | 2.0 | Mathematics package (German) | Platinum | start | 0.15.0 |
| Sonix | 2.0 | Aegis music sequencer | Gold | workflow | 0.15.0 |

What differs from AmigaOS 3.1:

- **AmiBlitz3** (3.7.4): It shows another amount of free memory, and the blinking cursor of the editor is on in the first picture and off in that of AmigaOS 3.1.
- **AmigaBASIC** (1.2): It shows another number of free bytes at its start.
- **AmigaOberon (OEd)** (3.10): While a compiled program runs there is one window more than on AmigaOS 3.1; the picture is the same.
- **BeckerText II** (2.x): The saved file names another printer driver than the one AmigaOS 3.1 writes.
- **Cluster 2** (2.00): The blinking cursor of the editor is on in the first picture and off in that of AmigaOS 3.1.
- **Deluxe Paint V** (5.2): With lxa 0.15.0 the window for the screen mode did not show the chosen mode below its list, and menus had other widths. Repaired since; the rating is from before.
- **Directory Opus** (4.12): It shows another amount of free memory and another time, and one scroll bar has another length.
- **EdWord Professional** (6.0): Its clock showed another time at the start.
- **Final Writer (German)** (5.05): The saved file differs from the one AmigaOS 3.1 writes in a few places, which the program seems never to fill in.
- **FontView** (3.1): The list of fonts lacks the outline fonts (CGTimes and others).
- **GFA-BASIC** (3.041): Text in another font than topaz is written too close together (example SOFTFONT).
- **KickPascal 2** (2.0): The Amiga key and the check mark in its menus have other colors.
- **MaxonDevelop (Maxon C++ 4 Pro)** (4.0): With lxa 0.15.0 the information window closed at once. It stays now, but it says already that all is done where AmigaOS 3.1 still names a file it loads, and it has 8 gadgets instead of 9. The rating is from before.
- **Personal Paint** (2.1): One dot of the picture differs. With lxa 0.15.0 an internal mark of a button differed, which nobody sees. Repaired since; the rating is from before.
- **Professional Page** (4.0a): AmigaOS 3.1 shows the page in gray with remains of closed requesters; lxa shows it white.
- **ProWrite** (3.3): The saved file differs in a few bytes from the one AmigaOS 3.1 writes. With lxa 0.15.0 the title and the scroll bars were not brought up to date, and a part of the closed Save window stayed on the screen; both are repaired since.
- **ReDit** (2.0): It shows another amount of free memory.
- **SIGMAth (demo)** (2.2): The picture shows its title on AmigaOS 3.1, and its window Analysis on lxa.
- **Sonix** (2.0): It shows another amount of free memory, and the button at the top right of its screen is one line less high than on AmigaOS 3.1.

---

This page is generated by `python3 -m rdd appgallery public`; the pictures were taken on lxa. What the pictures show was written for them and did not come with the programs.

Amiga and AmigaOS are trademarks of their respective owners. lxa is an independent project, not affiliated with or endorsed by them. Other names belong to their owners.
