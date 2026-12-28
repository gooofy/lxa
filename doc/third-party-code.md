# Third-party code in lxa

lxa's own code is MIT licensed. Code ported from other projects keeps its
original licence header and lives in its own directory together with the
licence text.

**The list is [share/lxa/THIRD-PARTY.md](../share/lxa/THIRD-PARTY.md)**: the
third-party files that lxa ships, code and data built into it, and the
libraries of the host it is linked with, with version, author, terms and
origin. What is not settled is called an open point there; Phase 290 of the
roadmap works on these. The list is installed with lxa, together with the
licence texts it needs, so it never sends its reader to a source file for the
terms. Whoever adds, replaces or removes something changes the list in the same
commit. `tests/rdd/test_third_party.py` compares only the shipped libraries
with it; for the rest nothing guarantees that it is complete.

**These parts are not MIT licensed.** LGPL code (Regina) is allowed and stays
under its own licence, as BGUI stays under its own; the README's License
section names them too.

**Shipped libraries are unmodified files.** A file in `share/lxa/System/Libs`
is exactly that of the package the list names, under terms that allow it, and
the author's own version. One exception is known: `req.library` 2.8 is
somebody's correction of the authors' 2.7. `arp.library` was removed: the file
was somebody else's version, made without the authors' permission, and they ask
those who include a part of ARP to register, which is hardly possible any more.
Tests that need it take it from an installed application (`rdd: app library`
in a probe) and are skipped without it.

**AROS code may not be ported (decided 2026-10-10).** AROS is a reference
only. The two AROS components ported before that decision were replaced by
lxa's own code in Phase 245: the BCPL support (`doc/bcpl.md`) and the
colorwheel, gradientslider and tapedeck gadget classes
(`doc/gadget-classes.md`).
One file with an AROS copyright line is left: `src/bgui/stkext.c` ("Copyright
(c) 2011, The AROS Development Team"), which came with the BGUI sources and is
compiled into bgui.library. It is to be replaced by lxa's own code (Phase 290).

**Artwork: icons are lxa's own, fonts and gadget images are not.** The images
of icon.library's built-in default icons (`GetDefDiskObject()`) were byte copies
of the AmigaOS 3.1 icons until v0.11.90; they are now drawn by
`tools/gen_icon_defaults.py` (MIT). Only their sizes and depth follow 3.1.
The glyphs of topaz 8 and 9 (`src/rom/romfont_data.h`, `doc/rom-fonts.md`) and
the images of the window and screen gadgets (`src/rom/lxa_sysi_data.h`) are
3.1's, read off the reference machine. Their terms are an open point.
