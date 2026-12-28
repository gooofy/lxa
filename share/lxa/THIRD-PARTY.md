# Third-party files in lxa

lxa's own code is under the MIT License (`LICENSE`). What is listed here is not
lxa's own: files that an installation of lxa contains, and code that is built
into it. `tests/rdd/test_third_party.py` checks the shipped files against their
checksums. Paths such as `src/` and `doc/` are those of lxa's repository; how
such code is treated there: `doc/third-party-code.md`.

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
- Terms (its file `DISTRIBUTION`): freely distributable for no more than a
  nominal fee, only the whole package, and unmodified. "There is one exception
  to the above. If your program is freely distributable and uses
  powerpacker.library you have permission to include powerpacker.library with
  your distribution. Your program's documentation should state that your program
  uses powerpacker.library and that the library is Copyright (c) Nico François."
  "powerpacker.library cannot be included with commercial distributions without
  written permission from the author."

### req.library

**Req.library is Copyright (c) 1989, 1990 by C.W. Fox and Bruce Dawson.**

- From: <https://aminet.net/package/util/libs/ReqLib28>. Its `ReadMe`: "version
  2.8, which is a patched version of req.library 2.7", with one bug in closing
  libraries fixed. It does not say who made the patch.
- Terms: FreeWare, freely distributable, no charge except a nominal fee for the
  media (documentation of release 1.22). "Req.library is a freely distributable
  library that may be used in commercial products without paying any royalties.
  [...] Req.library is not public domain." (`req.doc` of release 2.5)

### reqtools.library

**ReqTools is Copyright (c) Nico François and Magnus Holmgren.**

- From: <https://aminet.net/package/util/libs/ReqToolsUsr>.
- Terms (`ReqTools.guide`, "Distribution"): freely distributable for no more
  than a nominal fee, unmodified, only the whole package; a freely distributable
  program may include `libs/reqtools.library` and has to state that it uses
  reqtools.library, and the copyright.

### BGUI gadget classes

(C) Copyright 1997-2000 BGUI Developers Team, 1996-1997 Ian Einman, 1993-1995
Jan van den Baard. From the user archive of BGUI 41.10 (`bgui.lha`, May 2000),
under the licence in the next section.

## Built from source

| Part | Version | Copyright | Licence | Source |
|---|---|---|---|---|
| BGUI (`System/Libs/bgui.library`, with changes for lxa) | 41.11 | BGUI Developers Team, Manuel Lemos, Ian J. Einman, Jaba Development, Jan van den Baard | its own, below | `src/bgui/` |
| Regina REXX (`System/System/ARexx`; lxa's changes: `README.lxa`) | 3.9.6 | Anders Christensen, Mark Hessling and others | GNU Library General Public License 2 (`src/regina/COPYING-LIB`) | `src/regina/`, <https://regina-rexx.sourceforge.io/> |
| Musashi, the 680x0 emulation in `lxa` (with lxa's changes) | 3.32 | Karl Stenerud | MIT (in `src/lxa/m68k.h`) | `src/lxa/m68k*` |
| - its MMU part | - | Nicola Salmoria and the MAME Team; by R. Belmont | "Visit http://mamedev.org for licensing and usage restrictions" | `src/lxa/m68kmmu.h` |
| SoftFloat, the FPU arithmetic in `lxa` (as repackaged by MAME, with changes) | 2b | John R. Hauser | its own, in the source files: free, derivative works allowed if they say so | `src/lxa/softfloat*` |
| `___mulsi3` and its relatives in the ROM | - | - | public domain, from libnix | `src/rom/amath.c` |
| Examples from the "Amiga ROM Kernel Reference Manual" (`System/Samples`), many of them changed for the tests | - | (c) 1992 Commodore-Amiga, Inc. | Commodore's own, in the source files | `samples/` |

The licence of BGUI (`src/bgui/LICENSE`):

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

The programs for the Amiga side are linked with libnix and libgcc of the
m68k-amigaos toolchain. `lxa` uses SDL2 and libpng of the host system. The tests
contain Unity (MIT, `tests/unit/unity/`), which is not installed.

## arp.library is not shipped

The authors of ARP, the AmigaDOS Resource Project, allow only their complete
archives to be passed on, unchanged. Programs that need `arp.library` and do not
bring it along do not find it, as on a fresh AmigaOS 3.1. If such a program
gives up, lxa says `lxa: <program> could not open arp.library`.

The library of ARP 1.3 is version 39.1, 17100 bytes, SHA-256
`bfb3acda349e0e9b3e68395d50958575a62b38096b17b98e6e848720150aa17a`. There are two ways to it:

- <https://aminet.net/package/misc/antiq/ARP_13> has it inside of the
  installation program `ArpInstall`. After `lha x ARP_13.lha`, on Linux:

      dd if=ARP_13/ArpInstall of=arp.library bs=1 skip=200 count=17100

- <https://aminet.net/package/text/edit/vim53rt>, the files of Vim 5.3, has it
  as `vim-5.3/libs/arp.library`.

Put it into a drawer `libs` beside the program that needs it, where lxa looks by
itself, or into `LIBS:`, which is `~/.lxa/System/Libs`.

lxa contained version 40.2 before, somebody else's change of that library. An
update of lxa removes no file, so an `arp.library` that is in
`~/.lxa/System/Libs` stays there and works as before.
