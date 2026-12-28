# Third-party code in lxa

lxa's own code is MIT licensed. Code ported from other projects keeps its
original licence header and lives in its own directory together with the
licence text.

**The one list is [share/lxa/THIRD-PARTY.md](../share/lxa/THIRD-PARTY.md)**:
every third-party file that lxa ships or builds in, with version, author,
terms and origin. It is installed with lxa. Whoever adds, replaces or removes
such a file changes it there in the same commit
(`tests/rdd/test_third_party.py` compares the shipped libraries with it).

**These parts are not MIT licensed.** LGPL code (Regina) is allowed and stays
under its own licence, as BGUI stays under its own; the README's License
section names them too.

**Shipped libraries are unmodified files.** A file in `share/lxa/System/Libs`
is exactly that of the package the list names, under terms that allow it, and
the author's own version. One exception is known: `req.library` 2.8 is
somebody's correction of the authors' 2.7. `arp.library` was removed because
its terms do not allow it to be passed on by itself; tests that need it take it from an installed application
(`rdd: app library` in a probe) and are skipped without it.

**AROS code may not be ported (decided 2026-10-10).** AROS is a reference
only. The two AROS components ported before that decision were replaced by
lxa's own code in Phase 245: the BCPL support (`doc/bcpl.md`) and the
colorwheel, gradientslider and tapedeck gadget classes
(`doc/gadget-classes.md`).

**Artwork is lxa's own too.** The images of icon.library's built-in default
icons (`GetDefDiskObject()`) were byte copies of the AmigaOS 3.1 icons until
v0.11.90; they are now drawn by `tools/gen_icon_defaults.py` (MIT). Only their
sizes and depth follow 3.1.
