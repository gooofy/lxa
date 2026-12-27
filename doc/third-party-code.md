# Third-party code in lxa

lxa's own code is MIT licensed. Code ported from other projects keeps its
original licence header and lives in its own directory together with the
licence text. Every ported component is listed here.

**These parts are not MIT licensed.** LGPL code (BGUI, Regina) is allowed
and stays under its own licence; the README's License section names it too.

**AROS code may not be ported (decided 2026-10-10).** AROS is a reference
only. The two AROS components ported before that decision were replaced by
lxa's own code in Phase 245: the BCPL support (`doc/bcpl.md`) and the
colorwheel, gradientslider and tapedeck gadget classes
(`doc/gadget-classes.md`).

**Artwork is lxa's own too.** The images of icon.library's built-in default
icons (`GetDefDiskObject()`) were byte copies of the AmigaOS 3.1 icons until
v0.11.90; they are now drawn by `tools/gen_icon_defaults.py` (MIT). Only their
sizes and depth follow 3.1.

| Component | Directory | Origin | Licence | Phase |
|---|---|---|---|---|
| BGUI | `src/bgui/` | BGUI | LGPL | - |
| reqtools.library (the binary as in ReqToolsUsr, unchanged; Copyright (c) Nico François and Magnus Holmgren) | `share/lxa/System/Libs/` | ReqTools | its guide allows to include it in freely distributable programs | - |
| Regina REXX 3.9.6 (the ARexx interpreter, `SYS:System/ARexx`; lxa's changes in `src/regina/README.lxa`) | `src/regina/` | Regina REXX | LGPL | 250 |
