# Third-party files in lxa

lxa's own code is under the MIT License (`LICENSE` beside this file in an
installation, at the top of the repository). This file lists what is not
lxa's own: code and data that are built into the files of an installation, and
the libraries of the host that lxa is linked with. An installation has no
ready-made program or library of others. The terms are quoted, not interpreted.
What is not settled is called an **open point**.

`src/`, `samples/`, `tests/` and `doc/` are directories of lxa's repository.

Libraries by others that Amiga programs need, such as reqtools.library, are not
part of lxa: see "Libraries that lxa does not have" at the end.

## Built from source

| Part | Version | Where it ends up | Source |
|---|---|---|---|
| Regina REXX, with changes for lxa | 3.9.6 | `System/System/ARexx` | `src/regina/`, <https://regina-rexx.sourceforge.io/> |
| Musashi, the 680x0 emulation, with changes for lxa | 3.32 | `lxa`, `liblxa` | `src/lxa/m68k*` |
| FPU and MMU of the 680x0 emulation, from MAME, with changes for lxa | 2026-12-02 | `lxa`, `liblxa` | `src/lxa/m68kfpu.c`, `m68kmmu.h` |
| Berkeley SoftFloat, the arithmetic of the FPU | 3e | `lxa`, `liblxa` | `src/lxa/softfloat3/` |
| `___mulsi3` and its relatives, from libnix ("license: public domain" in the file) | - | `lxa.rom` | `src/rom/amath.c` |

The programs for the Amiga side are also linked with parts of the cross-compiler,
see "Parts of the cross-compiler" below.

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
that its FPU uses; `src/lxa/softfloat3/README.lxa` lists the four files that are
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
2026-12-30). `lxa.rom` contains none of them. The same libraries are in the
programs that a build makes for lxa's tests, which are not installed.

The compiler's `libamiga.a`, a file without source, origin or terms that seems to
be Commodore's `amiga.lib` in another format, is in no program of a build, tests
included: lxa has its own functions of that kind (`src/alib`, MIT), and ctest
`alib_check` reads the linker's map of every program.
**Version 0.17.0**: its list says that nothing in an installation contains any of
`libamiga.a`. That is wrong: `SYS:Tools/SaveLook`, once built, has the calls of
libraries from it. The release itself was source only, without that program.

| Library | Ends up in |
|---|---|
| libnix, with `ncrt0.o` and `libstubs.a` | all commands and programs, some of `System/Libs` |
| libgcc | `System/System/ARexx`, `System/Libs/gadgets/gradientslider.gadget` |
| newlib's `libc.a` | most of `System/Libs`, all of `System/Devs` |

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

## Only in the repository: examples of the ROM Kernel Reference Manual

`samples/` has programs that lxa's tests run. They are not installed.

Some are written after the examples of the manual, many of them changed for the
tests. 12 of the sources have the line "Copyright (c) 1992 Commodore-Amiga,
Inc.", and four of those the whole text:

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
modification, and excludes commercial products. Many of the sources are
modified. lxa's own programs are to replace them one by one.

## Data taken from AmigaOS 3.1

lxa's source has this table, which was read off a running AmigaOS 3.1 and is part
of `lxa.rom`:

- **The first copper list, `GfxBase->copinit`** (192 bytes, in
  `src/rom/exec.c`): 3.1's values. Programs read it; it is values for registers,
  no artwork.

The fonts topaz 8 and 9, the images of gadgets and menus and the pointers
(`src/look/default.look`) are drawn for lxa, under lxa's MIT license. They have
the sizes of 3.1's, and some of the glyphs came out the same as 3.1's or nearly so
(numbers in `doc/third-party-code.md` of the source). Up to version 0.16.1 they were 3.1's.

**Open point**: under which terms the copper list may be passed on is not
settled. It stays, because programs read it.

## Libraries of the host

An installation of lxa does not contain these. `lxa` is linked with them and
uses those of the system. The licenses are those Fedora's packages name.

| Library | Used for | License |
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

## Libraries that lxa does not have

Many Amiga programs need libraries that never belonged to AmigaOS. lxa ships
none of them. A program brings its own along, in a drawer `libs` beside it, or
the user puts the library there or, for all programs, into `LIBS:`, which is
`~/.lxa/System/Libs`. lxa names those that are not there when a program needs them.
Five that are often needed, and where they are:

| Library | Copyright | Package |
|---|---|---|
| `arp.library` | the ARP authors | <https://aminet.net/package/text/edit/vim53rt> |
| `bgui.library`, with `gadgets/bgui_*.gadget` | (C) BGUI Developers Team, Ian Einman, Jan van den Baard | <https://aminet.net/package/dev/gui/bgui> |
| `powerpacker.library` | (c) Nico François | <https://aminet.net/package/util/libs/pplib16> |
| `req.library` | (c) C.W. Fox and Bruce Dawson | <https://aminet.net/package/util/libs/ReqLib28> |
| `reqtools.library` | (c) Nico François and Magnus Holmgren | <https://aminet.net/package/util/libs/ReqToolsUsr> |

lxa 0.16.0 and older had the last four. An update of lxa removes no file: what
an earlier version put into `~/.lxa/System/Libs` stays there and works as before.

### arp.library

ARP is the AmigaDOS Resource Project. The library of its release 1.3 is version 39.1, 17100 bytes, SHA-256
`bfb3acda349e0e9b3e68395d50958575a62b38096b17b98e6e848720150aa17a`.
There are two ways to it:

- <https://aminet.net/package/misc/antiq/ARP_13> has it inside of the
  installation program `ArpInstall`. After `lha x ARP_13.lha`, on Linux:

      dd if=ARP_13/ArpInstall of=arp.library bs=1 skip=200 count=17100

- <https://aminet.net/package/text/edit/vim53rt>, the files of Vim 5.3, has it
  as `vim-5.3/libs/arp.library`.

