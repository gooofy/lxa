# Third-party files in lxa

lxa's own code is under the MIT License (`LICENSE` beside this file in an
installation, at the top of the repository). This file lists what is not
lxa's own: files that an installation of lxa contains, code and data that are
built into it, and libraries it is linked with. The terms are quoted, not
interpreted. What is not settled is called an **open point**.

`src/`, `samples/`, `tests/` and `doc/` are directories of lxa's repository.
`tests/rdd/test_third_party.py` checks the shipped files against their
checksums.

## Libraries that are shipped as files

These files are in `System/Libs`, exactly as in the packages named below.
Programs that run on lxa use them; they are not part of AmigaOS 3.1.

| File | Version | SHA-256 |
|---|---|---|
| `powerpacker.library` | 36.10 (28.9.93) | `3f17ca541ec190bd2bdb899bb10ec150908c9e55bca3fac4237426c343d49819` |
| `req.library` | 2.8 (6.7.93) | `9d69d8a6fd100c3c91631be344901ba3af8c634401011ac25d13df2e497f41ac` |
| `reqtools.library` | 38.1436 (20.2.97), of ReqTools 2.9a | `d5503f425e9a5524a785a624864fcfafff4229e551e7bdd1cd4a0371843ba504` |
| `gadgets/bgui_bar.gadget` | 41.10 (3.5.00) | `4682f9d6a2766267cf793a01d5736ad42e01cbdcc21e46b04f3c79c9a5b51b4b` |
| `gadgets/bgui_layoutgroup.gadget` | 41.10 (3.5.00) | `2ce9d2ade206fac167553c62d0dbbc752a88fde07bb0b459f4121f1d143cea46` |
| `gadgets/bgui_palette.gadget` | 41.10 (29.5.99) | `f853df9893a1a5ff2308481cc87657720eedcb3f58652497c3885d5634e71f92` |
| `gadgets/bgui_popbutton.gadget` | 41.10 (29.5.99) | `d4f6f7d2b2938e48fe5e393f718f9b56c4eee8db705f97ceb5da053a09a47acb` |
| `gadgets/bgui_treeview.gadget` | 41.10 (29.5.99) | `1405e3b60fedc117ba75f99db99da851033ae5553f3b0658f84f78644aa2912c` |

### powerpacker.library

**powerpacker.library is Copyright (c) Nico François.** lxa includes it for the
programs that use it.

- From: PPLib release 1.6, <https://aminet.net/package/util/libs/pplib16>.
- Terms (its file `DISTRIBUTION`): "They may be freely distributed as long as no
  more than a nominal fee is charged to cover time and copying costs." "None of
  these files may be distributed on its own, the entire package must be
  distributed as one whole." "There is one exception to the above. If your
  program is freely distributable and uses powerpacker.library you have
  permission to include powerpacker.library with your distribution. Your
  program's documentation should state that your program uses
  powerpacker.library and that the library is Copyright (c) Nico François."
  "powerpacker.library cannot be included with commercial distributions without
  written permission from the author."
- **Open point**: lxa itself does not use the library, only programs on lxa do.

### req.library

**Req.library is Copyright (c) 1989, 1990 by C.W. Fox and Bruce Dawson. It is
'FreeWare'.**

- From: <https://aminet.net/package/util/libs/ReqLib28>. Its `ReadMe`: "version
  2.8, which is a patched version of req.library 2.7", with one bug in closing
  libraries fixed. **Who made the patch is not said**, and the package contains
  no terms.
- Terms of release 1.2 (`read.me`, October 1989, Fred Fish disk 400): "It is
  freely distributable. No charge may be made for it's distribution, except for
  a nominal media fee. Feel free to distribute and use this library with your
  programs, along with a notice that the library is 'FreeWare'."
- `req.doc` of the same release: "The requester library must be distributed with
  the documentation file (req.doc), and the three include files (req.h,
  reqbase.h and reqbase.i)."
- `req.doc` of release 2.5 (Fred Fish disk 419) has no such sentence: "Req.library
  is a freely distributable library that may be used in commercial products
  without paying any royalties." "Req.library is not public domain." It asks
  those who supply the source of their program to include the archive of
  req.library as well.
- **Open points**: the patch by somebody unnamed; lxa does not contain the
  documentation and include files.

### reqtools.library

**ReqTools is Copyright (c) Nico François and Magnus Holmgren.** lxa includes
reqtools.library for the programs that use it.

- From: <https://aminet.net/package/util/libs/ReqToolsUsr>.
- Terms (`ReqTools.guide`, "Distribution"): "They may be freely distributed as
  long as no more than a nominal fee is charged to cover time and copying
  costs." The files must remain unmodified and the package whole, with one
  exception: "If you plan to release a freely distributable program (either
  public domain, freeware or shareware), you may include
  'libs/reqtools.library'". "you must state in your documentation that your
  program uses reqtools.library and that ReqTools is Copyright (c) Nico François
  and Magnus Holmgren."
- **Open point**: as with powerpacker.library, only programs on lxa use it.

### BGUI gadget classes

From the user archive of BGUI 41.10 (`bgui.lha`, May 2000). Its `LICENSE` is the
one quoted under BGUI below.

## Built from source

| Part | Version | Where it ends up | Source |
|---|---|---|---|
| BGUI, with changes for lxa | 41.11 | `System/Libs/bgui.library` | `src/bgui/` |
| Regina REXX, with changes for lxa | 3.9.6 | `System/System/ARexx` | `src/regina/`, <https://regina-rexx.sourceforge.io/> |
| Musashi, the 680x0 emulation, with changes for lxa | 3.32 | `lxa`, `liblxa` | `src/lxa/m68k*` |
| SoftFloat, the arithmetic of the FPU | 2b | `lxa`, `liblxa` | `src/lxa/softfloat*` |
| `___mulsi3` and its relatives, from libnix ("license: public domain" in the file) | - | `lxa.rom` | `src/rom/amath.c` |
| Examples of the "Amiga ROM Kernel Reference Manual" | - | `System/Samples` | `samples/` |

The programs for the Amiga side are linked with startup code and routines of the
m68k-amigaos toolchain (libnix, libgcc). **Open point**: their terms have not
been looked at.

### BGUI

Copyright, from the headers of the files that are compiled:

- all but those in the last item, which have none: (C) Copyright 1998 Manuel Lemos, 1996-1997
  Ian J. Einman, 1993-1996 Jan van den Baard, 1993-1996 Jaba Development, "All
  Rights Reserved"
- `stkext.c`, besides these: Copyright (c) 2011, The AROS Development Team;
  (C) Janne Jalkanen 1998
- headers that are included, besides: (C) Copyright 1999 BGUI development team
  (`libraries_bgui.h`, `libraries_bgui_macros.h`); Copyright (C) 1997 Bernardo Innocenti (`bgui_compilerspecific.h`)
- `endtag.c`, `miscc.c` and the headers `bgui.library_rev.h`, `bgui_locale.h`
  and `aros/class-protos.h` have no notice; `lxa_shims.c` is lxa's own

The licence (`src/bgui/LICENSE`):

> BGUI - BOOPSI Graphical User Interface
> (C) Copyright 1997-2000 BGUI Developers Team
> (C) Copyright 1996-1997 Ian Einman
> (C) Copyright 1993-1995 Jan van den Baard
>
> Permission to use and copy this software and its documentation for any
> purpose is hereby granted without fee, provided, however, that the above
> copyright notice appear in all copies, that both that copyright notice and
> this permission notice appear in supporting documentation. The authors
> make no representations about the suitability of this software for any
> purpose. It is provided "as is", without express or implied warranty.

**Open points**: the licence speaks of using and copying and does not mention
modification, and lxa's BGUI is modified. `stkext.c` has a copyright line of
AROS and does not say under which licence that part is; notes in the headers of
other files (`libfunc.c`, `classes.c`, ...) tell of changes made for AROS.

### Regina REXX

Copyright (C) 1992-1994 Anders Christensen, 1998-2001 Mark Hessling, 2002 Staf
Verhaegen, 2003, 2005 Florian Große-Coosmann, from the headers of its files.
GNU Library General Public License, version 2 or later: `COPYING-LIB` beside
this file in an installation, `src/regina/COPYING-LIB` in the repository. The
source, with every change of lxa's marked and listed in `README.lxa`, is in
`src/regina/`.

Five of the files that go into `System/System/ARexx` name other terms:

- `yaccsrc.c` and `yaccsrc.h`, a parser made by GNU Bison: Copyright (C) 1984,
  1989-1990, 2000-2015, 2018-2021 Free Software Foundation, Inc.; GNU General
  Public License 3 or later, with Bison's exception: "you may create a larger
  work that contains part or all of the Bison parser skeleton and distribute
  that work under terms of your choice". (`yaccsrc.c` also has Regina's own
  notice, with the Library General Public License.)
- `utsname.h`: Copyright (C) 1992 Anders Christensen; GNU General Public License
  2 or later. `os_other.c` and `unxfuncs.c` include it.
- `mygetopt.c` and `mygetopt.h`: Copyright (C) 1987-1993 Free Software
  Foundation, Inc., altered by Mark Hessling; GNU General Public License 2 or
  later. `rexx.c` uses them in Regina's own `main()`, which lxa does not call.

Seven of Regina's files have no notice: `instore.c`, `mt.h`, `mt_notmt.c`,
`mt_notmt.h`, `regina64.h`, `rexxbif.c`, `wrappers.h`.

**Open point**: `utsname.h`, `mygetopt.c` and `mygetopt.h` are under the GNU
General Public License, not the Library one.

### Musashi

> Copyright Karl Stenerud.  All rights reserved.
>
> Permission is hereby granted, free of charge, to any person obtaining a copy
> of this software and associated documentation files (the "Software"), to deal
> in the Software without restriction, including without limitation the rights
> to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
> copies of the Software, and to permit persons to whom the Software is
> furnished to do so, subject to the following conditions:
>
> The above copyright notice and this permission notice shall be included in
> all copies or substantial portions of the Software.
>
> THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
> IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
> FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
> AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
> LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
> OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
> THE SOFTWARE.

Two of its files come from MAME and say something else:

- `m68kmmu.h`: "By R. Belmont. Copyright Nicola Salmoria and the MAME Team. Visit
  http://mamedev.org for licensing and usage restrictions."
- `m68kfpu.c` has no licence header.

MAME publishes its present versions of both (`m68kmmu.h`, `m68kfpu.cpp` in
`src/devices/cpu/m68000`, seen 2026-12-28) under BSD-3-Clause, copyright holders
R. Belmont, Hans Ostermeyer, Sven Schnelle, and Karl Stenerud, R. Belmont. lxa's
are older revisions. **Open point**: change to the present ones.

### SoftFloat

As repackaged by MAME (`src/lxa/softfloat/README.txt`). `mamesf.h`, which belongs
to it, has no notice; the others have this one:

> Written by John R. Hauser.  This work was made possible in part by the
> International Computer Science Institute, located at Suite 600, 1947 Center
> Street, Berkeley, California 94704.  Funding was partially provided by the
> National Science Foundation under grant MIP-9311980.  The original version
> of this code was written as part of a project to build a fixed-point vector
> processor in collaboration with the University of California at Berkeley,
> overseen by Profs. Nelson Morgan and John Wawrzynek.  More information
> is available through the Web page `http://www.cs.berkeley.edu/~jhauser/
> arithmetic/SoftFloat.html'.
>
> THIS SOFTWARE IS DISTRIBUTED AS IS, FOR FREE.  Although reasonable effort has
> been made to avoid it, THIS SOFTWARE MAY CONTAIN FAULTS THAT WILL AT TIMES
> RESULT IN INCORRECT BEHAVIOR.  USE OF THIS SOFTWARE IS RESTRICTED TO PERSONS
> AND ORGANIZATIONS WHO CAN AND WILL TAKE FULL RESPONSIBILITY FOR ALL LOSSES,
> COSTS, OR OTHER PROBLEMS THEY INCUR DUE TO THE SOFTWARE, AND WHO FURTHERMORE
> EFFECTIVELY INDEMNIFY JOHN HAUSER AND THE INTERNATIONAL COMPUTER SCIENCE
> INSTITUTE (possibly via similar legal warning) AGAINST ALL LOSSES, COSTS, OR
> OTHER PROBLEMS INCURRED BY THEIR CUSTOMERS AND CLIENTS DUE TO THE SOFTWARE.
>
> Derivative works are acceptable, even for commercial purposes, so long as
> (1) the source code for the derivative work includes prominent notice that
> the work is derivative, and (2) the source code includes prominent notice with
> these four paragraphs for those parts of this code that are retained.

### Examples of the ROM Kernel Reference Manual

Programs after the examples of the manual; many of them are changed for lxa's
tests. 17 of the sources have the line "Copyright (c) 1992 Commodore-Amiga,
Inc.", and five of those the whole text:

> Copyright (c) 1992 Commodore-Amiga, Inc.
>
> This example is provided in electronic form by Commodore-Amiga, Inc. for
> use with the "Amiga ROM Kernel Reference Manual: Libraries", 3rd Edition,
> published by Addison-Wesley (ISBN 0-201-56774-1).
>
> The "Amiga ROM Kernel Reference Manual: Libraries" contains additional
> information on the correct usage of the techniques and operating system
> functions presented in these examples.  The source and executable code
> of these examples may only be distributed in free electronic form, via
> bulletin board or as part of a fully non-commercial and freely
> redistributable diskette.  Both the source and executable code (including
> comments) must be included, without modification, in any copy.  This
> example may not be published in printed form or distributed with any
> commercial product.  However, the programming techniques and support
> routines set forth in these examples may be used in the development
> of original executable software products for Commodore Amiga computers.
>
> All other rights reserved.
>
> This example is provided "as-is" and is subject to change; no
> warranties are made.  All use is at your own risk. No liability or
> responsibility is assumed.

**Open point**: the text asks for source and program together, without
modification, and excludes commercial products. Many of the programs are
modified, and an installation has the programs only.

## Data taken from AmigaOS 3.1

lxa's source has these tables, which were read off a running AmigaOS 3.1 and are
part of `lxa.rom`:

- **The fonts topaz 8 and topaz 9** (`src/rom/romfont_data.h`): made from what
  `Text()` draws there; the glyphs are byte-identical to 3.1's
  (`doc/rom-fonts.md`).
- **The images of the window and screen gadgets, the menu checkmark and the
  Amiga key** (`src/rom/lxa_sysi_data.h`): made from pictures of 3.1's.
- **A check glyph** of 22x11 pixels (`src/rom/lxa_gadtools.c`): 3.1's.
- **The first copper list, `GfxBase->copinit`** (192 bytes, in
  `src/rom/exec.c`): 3.1's values.

**Open point**: under which terms these may be passed on is not settled.

## Libraries of the host

An installation of lxa does not contain these. `lxa` is linked with them and
uses those of the system. The licences are those Fedora's packages name.

| Library | Used for | Licence |
|---|---|---|
| GNU readline (needs libtinfo of ncurses: MIT) | the input line of the built-in debugger; lxa cannot be built without it | GPL-3.0-or-later |
| SDL2 | windows, input, sound; lxa cannot be built without it | Zlib |
| SDL2_mixer | linked if it is there, nothing of it is called | Zlib |
| libpng | pictures of windows and screens | libpng's own, "zlib" in the package |
| zlib | linked along with libpng | Zlib |
| the C library (glibc) | - | LGPL-2.1-or-later and others |
| libxcb, libxcb-xfixes, libX11-xcb, libwayland-client, loaded at run time | the host's clipboard; not waiting for the host when a picture is shown | X11; MIT |

**Open point**: readline's licence matters to everybody who passes on a built
`lxa`.

The tests contain Unity (Copyright (c) 2007-2021 Mike Karlesky, Mark VanderVoord,
Greg Williams; MIT; `tests/unit/unity/`). It is not installed.

## arp.library is not shipped

ARP is the AmigaDOS Resource Project. Its `ArpReadMe` (release 1.3) says about
passing it on:

> The ARP Installation program and accompanying documentation may be freely
> distributed provided no changes or additions to the materials are made.

and to developers, in section 3:

> For applications developers who would like to use arp.library or include the
> ARP commands with their commercial software packages: We encourage this use of
> arp.library and place only minimal restrictions on your distribution intended
> to help insure that you distribute verified copies of the latest version of
> the ARP library and command programs. [...] You are also welcome to use
> arp.library without registering for support, but we request that you register
> with us if you want to include a copy of any part of the ARP distribution with
> your release.

lxa does not ship it for two reasons. The file it had was version 40.2, which
somebody else made from the original; its README says it "has been constructed
without the Arp authors' permission". And registration, for which the ArpReadMe
of 1989 names a postal address, is hardly possible any more.

Programs that need `arp.library` and do not bring it along do not find it, as on
a fresh AmigaOS 3.1. If such a program gives up, lxa says
`lxa: <program> could not open arp.library`.

The library of ARP 1.3 is version 39.1, 17100 bytes, SHA-256
`bfb3acda349e0e9b3e68395d50958575a62b38096b17b98e6e848720150aa17a`.
There are two ways to it:

- <https://aminet.net/package/misc/antiq/ARP_13> has it inside of the
  installation program `ArpInstall`. After `lha x ARP_13.lha`, on Linux:

      dd if=ARP_13/ArpInstall of=arp.library bs=1 skip=200 count=17100

- <https://aminet.net/package/text/edit/vim53rt>, the files of Vim 5.3, has it
  as `vim-5.3/libs/arp.library`.

Put it into a drawer `libs` beside the program that needs it, where lxa looks by
itself, or into `LIBS:`, which is `~/.lxa/System/Libs`.

An update of lxa removes no file: an `arp.library` 40.2 of an earlier version
that is in `~/.lxa/System/Libs` stays there and works as before.
