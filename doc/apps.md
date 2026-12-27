# Applications on lxa

Amiga programs that run on lxa, with a rating of how well. Everybody may copy them, on the terms that each entry names. State: lxa 0.15.0, ratings of 2026-12-27.

**The programs are not part of lxa.** Each entry says where to get the program; the version there can be newer than the one tested. Unpack it into the directory `lxa-apps` beside the lxa repository, under the name given in the entry, then start it with `rdd play`, which works on a copy of its own:

```bash
cd tools
python3 -m rdd play AQB
```

Any other Amiga program starts with `lxa --screen path/to/program`.

## Ratings

A rating is the result of running the same steps on lxa and on AmigaOS 3.1 in an emulator, and comparing the two. It says nothing about what was not tried. "Start" means that only what the program shows first was compared, "workflow" that the program was used: open, edit, save and the like.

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
| [AQB](#AQB) | BASIC compiler with integrated editor | Platinum | workflow |
| [Scout](#Scout) | System monitor (MUI) | Platinum | start |
| [Typeface](#Typeface) | Bitmap font editor (BGUI) | Platinum | start |
| [AmiBlitz 3](#AmiBlitz3) | BASIC compiler with its own editor | Gold | workflow |
| [ACE BASIC (AIDE)](#ACE) | ACE BASIC compiler with the AIDE integrated environment | Silver | start |
| [Asm-Pro](#ASMPro) | 68000 assembler with its own editor | Silver | start |
| [SnoopDos](#SnoopDos) | DOS/exec call monitor (patches library vectors) | Silver | start |
| [Vim](#vim-5.3) | Vi IMproved text editor | Silver | start |

<a id="AQB"></a>
## AQB

BASIC compiler with integrated editor.

![AQB with a short BASIC program in the editor and the window it draws into](apps/AQB.png)

- **Rating**: Platinum
- **What was tested**: Whole workflow. An example was opened with the file requester and saved under a new name; the saved file is the same as on AmigaOS 3.1.
- **Known faults**: None seen in the test.
- **Version**: 0.9.0a1
- **Licence**: MIT (LICENSE in the project's repository)
- **Get it**: <https://github.com/gooofy/aqb>
- **Start**: `python3 -m rdd play AQB`, with the program at `lxa-apps/AQB/aqb`

<a id="Scout"></a>
## Scout

System monitor (MUI).

![Scout with its list of the open libraries](apps/Scout.png)

- **Rating**: Platinum
- **What was tested**: Starts. What it shows first was compared with AmigaOS 3.1; working with it was not.
- **Known faults**: None seen in the test.
- **Version**: 37.290
- **Licence**: freeware, may be copied unchanged (help/english/scout-39.guide, "Copyright")
- **Get it**: <https://aminet.net/package/util/moni/Scout_os3>
- **Needs**: MUI 3.8 (shareware, not included), the NList classes and identify.library
- **Start**: `python3 -m rdd play Scout`, with the program at `lxa-apps/Scout/Scout.os3`

<a id="Typeface"></a>
## Typeface

Bitmap font editor (BGUI).

![Typeface with the topaz font and the & character in the editor](apps/Typeface.png)

- **Rating**: Platinum
- **What was tested**: Starts. What it shows first was compared with AmigaOS 3.1; working with it was not.
- **Known faults**: None seen in the test.
- **Version**: 1.24
- **Licence**: freely distributable, copyright of the author (Typeface.guide)
- **Get it**: <https://aminet.net/package/text/font/Typeface124>
- **Start**: `python3 -m rdd play Typeface`, with the program at `lxa-apps/Typeface/Typeface`

<a id="AmiBlitz3"></a>
## AmiBlitz 3

BASIC compiler with its own editor.

![AmiBlitz 3 with a short program in the editor and the window it draws into](apps/AmiBlitz3.png)

- **Rating**: Gold
- **What was tested**: Whole workflow. An example was opened with the file requester and saved under a new name; the saved file is the same as on AmigaOS 3.1.
- **Known faults**: Small differences in the picture; nothing else seen in the test.
- **Version**: 3.7.4
- **Licence**: GPL-2.0-or-later (Docs/Amiblitz3.guide, "Program Licenses"; some of the libraries that come with it have their own)
- **Get it**: <https://github.com/AmiBlitz/AmiBlitz3>
- **Start**: `python3 -m rdd play AmiBlitz3`, with the program at `lxa-apps/AmiBlitz3/Amiblitz3`

<a id="ACE"></a>
## ACE BASIC (AIDE)

ACE BASIC compiler with the AIDE integrated environment.

![The main window of AIDE](apps/ACE.png)

- **Rating**: Silver
- **What was tested**: Starts. What it shows first was compared with AmigaOS 3.1; working with it was not.
- **Known faults**: Many button labels are drawn in white instead of black and are hard to read; two groups of round buttons stand too close together.
- **Version**: 2.4b / AIDE 2.04
- **Licence**: GPL (ACE); AIDE is freely distributable (README_FIRST and Gnu_Public_Lisence.html; aide/AIDE.doc)
- **Get it**: <https://aminet.net/package/dev/basic/ace_final>
- **Start**: `python3 -m rdd play ACE`, with the program at `lxa-apps/ACE/aide/AIDE v2.04`

<a id="ASMPro"></a>
## Asm-Pro

68000 assembler with its own editor.

![Asm-Pro with a short program in the editor](apps/ASMPro.png)

- **Rating**: Silver
- **What was tested**: Starts. What it shows first was compared with AmigaOS 3.1; working with it was not.
- **Known faults**: In the window that chooses the screen mode the Ok and Cancel buttons and some labels are not drawn; the buttons work.
- **Version**: 1.17
- **Licence**: source released by its author, 2000 (AsmPro_OpenSource.readme)
- **Get it**: <https://aminet.net/package/dev/asm/ASMPro1.23>
- **Needs**: reqtools.library
- **Start**: `python3 -m rdd play ASMPro`, with the program at `lxa-apps/ASMPro/AsmPro`

<a id="SnoopDos"></a>
## SnoopDos

DOS/exec call monitor (patches library vectors).

![SnoopDos with the window that chooses which functions to watch](apps/SnoopDos.png)

- **Rating**: Silver
- **What was tested**: Starts. What it shows first was compared with AmigaOS 3.1; working with it was not.
- **Known faults**: In the Functions window two headings are cut off and letters are underlined that should not be; some menu entries differ slightly.
- **Version**: 3.11
- **Licence**: freely distributable, not for profit and unchanged (SnoopDos.guide, "Distribution")
- **Get it**: <https://aminet.net/package/util/moni/SnoopDos>
- **Start**: `python3 -m rdd play SnoopDos`, with the program at `lxa-apps/SnoopDos/snoopdos`

<a id="vim-5.3"></a>
## Vim

Vi IMproved text editor.

![Vim with a short text in insert mode](apps/vim-5.3.png)

- **Rating**: Silver
- **What was tested**: Starts. What it shows first was compared with AmigaOS 3.1; working with it was not.
- **Known faults**: Vim takes no keys unless it is started with the option -f, as for the picture; AmigaOS 3.1 does not need that.
- **Version**: 5.3
- **Licence**: charityware: free to use and copy (README.txt, "COPYING", and doc/uganda.txt)
- **Get it**: <https://aminet.net/package/text/edit/vim53big>
- **Start**: `python3 -m rdd play vim-5.3`, with the program at `lxa-apps/vim-5.3/Vim`

---

This page is generated by `python3 -m rdd appgallery public`; the pictures were taken on lxa. What the pictures show was written for them and did not come with the programs.

Amiga and AmigaOS are trademarks of their respective owners. lxa is an independent project, not affiliated with or endorsed by them. Other names belong to their owners.
