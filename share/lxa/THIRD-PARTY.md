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
| FPU and MMU of the 680x0 emulation, from MAME, with changes for lxa | 2026-12-02 | `lxa`, `liblxa` | `src/lxa/m68kfpu.c`, `m68kmmu.h` |
| Berkeley SoftFloat, the arithmetic of the FPU | 3e | `lxa`, `liblxa` | `src/lxa/softfloat3/` |
| `___mulsi3` and its relatives, from libnix ("license: public domain" in the file) | - | `lxa.rom` | `src/rom/amath.c` |
| Examples of the "Amiga ROM Kernel Reference Manual" | - | `System/Samples` | `samples/` |

The programs for the Amiga side are also linked with parts of the cross-compiler,
see "Parts of the cross-compiler" below.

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

Two of the files that go into `System/System/ARexx` name other terms:

- `yaccsrc.c` and `yaccsrc.h`, a parser made by GNU Bison: Copyright (C) 1984,
  1989-1990, 2000-2015, 2018-2021 Free Software Foundation, Inc.; GNU General
  Public License 3 or later, with Bison's exception: "you may create a larger
  work that contains part or all of the Bison parser skeleton and distribute
  that work under terms of your choice". (`yaccsrc.c` also has Regina's own
  notice, with the Library General Public License.)

Seven of Regina's files have no notice: `instore.c`, `mt.h`, `mt_notmt.c`,
`mt_notmt.h`, `regina64.h`, `rexxbif.c`, `wrappers.h`.

Three files of Regina's are under the GNU General Public License, not the Library
one: `utsname.h`, `mygetopt.c` and `mygetopt.h`. lxa's copy does not have them,
nor the `main()` that needed the last two.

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

Two of its files are under another license, see the next section.

### FPU and MMU, from MAME

`src/lxa/m68kfpu.c` and `src/lxa/m68kmmu.h` are adapted from `m68kfpu.cpp` and
`m68kmmu.h` in `src/devices/cpu/m68000` of MAME, <https://github.com/mamedev/mame>,
revision `09b87967d55cdb020684871afac1db584485fb68` (2026-12-02). MAME as a whole
is under the GNU General Public License; each of its files is under the license in its
header, for these two "license:BSD-3-Clause". The copyright holders named there:

- `m68kfpu.cpp`: Karl Stenerud, R. Belmont
- `m68kmmu.h`: R. Belmont, Hans Ostermeyer, Sven Schnelle

What lxa changed and added is Copyright (c) 2025-2026 G. Bartsch, under the same
license:

> Redistribution and use in source and binary forms, with or without
> modification, are permitted provided that the following conditions are
> met:
>
> 1. Redistributions of source code must retain the above copyright
>    notice, this list of conditions and the following disclaimer.
>
> 2. Redistributions in binary form must reproduce the above copyright
>    notice, this list of conditions and the following disclaimer in the
>    documentation and/or other materials provided with the distribution.
>
> 3. Neither the name of the copyright holder nor the names of its
>    contributors may be used to endorse or promote products derived from
>    this software without specific prior written permission.
>
> THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS
> IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED
> TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A
> PARTICULAR PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL THE COPYRIGHT
> HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
> SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED
> TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
> PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF
> LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING
> NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
> SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

### SoftFloat

Berkeley SoftFloat, by John R. Hauser, <https://github.com/ucb-bar/berkeley-softfloat-3>,
revision `c7108fe3ed4138751b141840b1cc359af0f1d445` (2026-12-18). lxa has the parts
that its FPU uses; `src/lxa/softfloat3/README.lxa` lists the three files that are
changed. The license (`src/lxa/softfloat3/COPYING.txt`), "BSD-3-Clause":

> Copyright 2011, 2012, 2013, 2014, 2015, 2016, 2017, 2018 The Regents of the
> University of California.  All rights reserved.
>
> Redistribution and use in source and binary forms, with or without
> modification, are permitted provided that the following conditions are met:
>
>  1. Redistributions of source code must retain the above copyright notice,
>     this list of conditions, and the following disclaimer.
>
>  2. Redistributions in binary form must reproduce the above copyright
>     notice, this list of conditions, and the following disclaimer in the
>     documentation and/or other materials provided with the distribution.
>
>  3. Neither the name of the University nor the names of its contributors
>     may be used to endorse or promote products derived from this software
>     without specific prior written permission.
>
> THIS SOFTWARE IS PROVIDED BY THE REGENTS AND CONTRIBUTORS "AS IS", AND ANY
> EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
> WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE, ARE
> DISCLAIMED.  IN NO EVENT SHALL THE REGENTS OR CONTRIBUTORS BE LIABLE FOR ANY
> DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
> (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
> LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
> ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
> (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
> THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

### Parts of the cross-compiler

The Amiga programs and disk libraries are made with m68k-amigaos-gcc
(<https://codeberg.org/bebbo/amiga-gcc>), whose linker adds what they use of the
libraries below. Which parts these are was read from the linker's maps of a whole
installation, their terms from the sources of the same compiler (GCC 6.5.0b, seen
2026-12-30). `lxa.rom` contains none of them.

| Library | Ends up in |
|---|---|
| libnix, with `ncrt0.o` and `libstubs.a` | all commands and programs, some of `System/Libs` |
| libgcc | `System/System/ARexx`, one library, one test program |
| newlib's `libc.a` | some of `System/Libs`, one device |
| `libamiga.a` | `bgui.library`, most programs in `System/Samples` |

**libnix**, by Matthias Fleischer and Gunther Nikl, changed by Stefan Franke. Its
`README.md`: "This is Public Domain." Its manual: "This package is public domain.
That means that you can copy, use and modify it without any problems". The
startup code, `ncrt0.S`, has the line "(c) by M.Fleischer and G.Nikl Wed Apr 13
17:44 1994"; the other files that are used have no notice.

**libgcc**: Copyright (C) 1989-2016 Free Software Foundation, Inc.; GNU General
Public License 3 or later with the GCC Runtime Library Exception 3.1: "You have
permission to propagate a work of Target Code formed by combining the Runtime
Library with Independent Modules, even if such propagation would otherwise
violate the terms of GPLv3, provided that all Target Code was generated by
Eligible Compilation Processes. You may then convey such a combination under
terms of your choice, consistent with the licensing of the Independent Modules."
A compilation with GCC alone is such a process. Its floating point routines for
the 68000 (`fpgnulib.c`), used by ARexx, have this notice:

> gnulib support for software floating point.
> Copyright (C) 1991 by Pipeline Associates, Inc.  All rights reserved.
> Permission is granted to do *anything* you want with this file,
> commercial or otherwise, provided this message remains intact.  So there!
> I would appreciate receiving any updates/patches/changes that anyone
> makes, and am willing to be the repository for said changes (am I
> making a big mistake?).
>
> Pat Wood
> Pipeline Associates, Inc.
> pipeline!phw@motown.com or
> sun!pipeline!phw or
> uunet!motown!pipeline!phw
>
> 05/01/91 -- V1.0 -- first release to gcc mailing lists
> 05/04/91 -- V1.1 -- added float and double prototypes and return values
>                  -- fixed problems with adding and subtracting zero
>                  -- fixed rounding in truncdfsf2
>                  -- fixed SWAP define and tested on 386

**newlib**: `memset`, `strcat`, `strcmp`, `strcpy`, `strlen` and the integer
arithmetic. `memset` (`memset.S` for the 68k) has this notice:

> a-memset.s -- memset, optimised for fido asm
>
> Copyright (c) 2007 mocom software GmbH & Co KG)
>
> The authors hereby grant permission to use, copy, modify, distribute,
> and license this software and its documentation for any purpose, provided
> that existing copyright notices are retained in all copies and that this
> notice is included verbatim in any distributions. No written agreement,
> license, or royalty fee is required for any of the authorized uses.
> Modifications to this software may be copyrighted by their authors
> and need not follow the licensing terms described here, provided that
> the new terms are clearly indicated on the first page of each file where
> they apply.

`strcpy` and `strlen` are by W. Eric Norum, Saskatchewan Accelerator Laboratory,
University of Saskatchewan. They have no terms of their own, nor have the others,
and for such files `COPYING.NEWLIB` says:

> Copyright (c) 1994-2009  Red Hat, Inc. All rights reserved.
>
> This copyrighted material is made available to anyone wishing to use,
> modify, copy, or redistribute it subject to the terms and conditions
> of the BSD License.   This program is distributed in the hope that
> it will be useful, but WITHOUT ANY WARRANTY expressed or implied,
> including the implied warranties of MERCHANTABILITY or FITNESS FOR
> A PARTICULAR PURPOSE.  A copy of this license is available at
> http://www.opensource.org/licenses. Any Red Hat trademarks that are
> incorporated in the source code or documentation are not subject to
> the BSD License and may only be used or replicated with the express
> permission of Red Hat, Inc.

**libamiga.a** is in the compiler's repository as a ready-made file, without
source, origin or terms. Nearly all of its parts have the names of those of
`amiga.lib`, the link library of Commodore's developer kits, and are dated 1994
and 1995: it seems to be that library in another format. The compiler's README
says of the kit it brings along: "Hyperion, unknown license...". **Open point**:
its terms are not known. `bgui.library` uses six of its parts (`CoerceMethod`,
`DoMethod`, `DoSuperMethod`, `GetSetCheckRexxVar`, `HotKey`, `NewList`); the
commands, `System/System` and `System/Rexxc` use none.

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
| SDL2 | windows, input, sound; lxa cannot be built without it | Zlib |
| libpng | pictures of windows and screens | libpng's own, "zlib" in the package |
| zlib | linked along with libpng | Zlib |
| the C library (glibc) | - | LGPL-2.1-or-later and others |
| libxcb, libxcb-xfixes, libX11-xcb, libwayland-client, loaded at run time | the host's clipboard; not waiting for the host when a picture is shown | X11; MIT |

Where SDL2 is sdl2-compat, as on Fedora, it loads SDL3 (Zlib and others). None of
these licenses keeps anybody from passing on a built `lxa`.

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
