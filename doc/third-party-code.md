# Third-party code in lxa

lxa's own code is MIT licensed. Code ported from other projects keeps its
original license header and lives in its own directory together with the
license text.

**The list is [share/lxa/THIRD-PARTY.md](../share/lxa/THIRD-PARTY.md)**: the
third-party code and data built into lxa, and the libraries of the host it is
linked with, with version, author, terms and origin. What is not settled is
called an open point there; Phase 290 of the roadmap works on these. The list is installed with lxa, together with the
license texts it needs, so it never sends its reader to a source file for the
terms. Whoever adds, replaces or removes something changes the list in the same
commit. `tests/rdd/test_third_party.py` compares some of the terms with it;
nothing guarantees that it is complete.

**These parts are not MIT licensed.** LGPL code (Regina) is allowed and stays
under its own license; the README's License section names them too.

**No library of somebody else's is shipped** (decided 2026-12-30). A program
brings such a library along, or the user puts it into `LIBS:`
([configuration.md](configuration.md#libraries-that-amigaos-does-not-have));
lxa names the ones that are not there. req, reqtools, powerpacker and
bgui.library, which older versions had, were taken out, and arp.library before
them. Tests that need one take it from an installed application (`rdd: app
library` in a probe) and are skipped without it.

**Nothing of `amiga.lib`.** The cross-compiler adds its `libamiga.a`, a file of
unknown terms, to every program unless it is told not to. lxa's build leaves it
out (`link_amiga()` in `src/alib/CMakeLists.txt`) and takes those functions from
[src/alib](../src/alib/README.md), lxa's own. ctest `alib_check` fails when a
program of the build has a part of `libamiga.a`.

**AROS code may not be ported (decided 2026-10-10).** AROS is a reference
only. The two AROS components ported before that decision were replaced by
lxa's own code in Phase 245: the BCPL support (`doc/bcpl.md`) and the
colorwheel, gradientslider and tapedeck gadget classes
(`doc/gadget-classes.md`).

**Artwork is lxa's own.** The images
of icon.library's built-in default icons (`GetDefDiskObject()`) were byte copies
of the AmigaOS 3.1 icons until v0.11.90; they are now drawn by
`tools/gen_icon_defaults.py` (MIT). Only their sizes and depth follow 3.1.
The glyphs of topaz 8 and 9 (`doc/rom-fonts.md`), the images of gadgets and menus
and the pointers, all in `src/look/default.look`, were read off AmigaOS 3.1 up to
version 0.16.1; since then they are drawn for lxa (MIT), in 3.1's sizes. The glyphs were
entered by hand as rows of pixels, and nothing was read from 3.1's font, but
some came out like 3.1's: of 190 glyphs each, 55 of topaz 8 and 16 of topaz 9 are
the same, and 41 and 10 more differ in one to three pixels. The glyphs were chosen
one by one on 2026-12-31 with these numbers known. The images of an empty checkbox
are the same, too. ctest `own_look_check` compares all of them with 3.1's, prints
these numbers and fails when another glyph of more than 12 pixels becomes the same
(`doc/look.md`); `tests/rdd/test_artwork.py` compares the numbers here with the check's.
