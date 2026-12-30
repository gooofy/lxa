# lxa's own look (0.17.0): design
Status: approved by the user, 2026-12-30. Plan: `doc/plans/2026-12-30-own-look.md`.

## Why
lxa looks exactly like AmigaOS 3.1, with a font and images read off it. The parts alone may be harmless; the whole might not be. An own look is
safer, makes screenshots of lxa recognizable, and is nicer. Whoever wants 3.1's look brings it from an own Amiga.

## Decided by the user
- Shipped default: own artwork (draft H): font 8x8 and 10x9 (font.py), Motif window gadgets, diamonds for radio buttons, solid A key, up and down arrows for
  the cycle gadget, white menus whose selected entry is reversed. Colors of 2.x, all sizes as on 3.1.
- An option loads the original artwork; not an easy switch. An Amiga program extracts it from a real Amiga or FS-UAE; instructions are shipped, its output never.
- Claims of a pixel-perfect 3.1 look go; "own artwork, which can be replaced".

## How
1. Source of the artwork: one text file, `src/look/default.look` (readable, every glyph and image drawn in letters). The build packs it into one area of
   `lxa.rom`. `original.look` has the same format, and lxa packs it with the same code, so there is one format, one reader and one packer.
2. `SaveLook` (Amiga program, in SYS:Tools and as a file for an emulator): opens topaz 8 and 9 and the system images in all sizes, states and depths,
   draws them, writes one file `original.look`. Runs on 2.04 and later; what a version lacks is left out and said. The probes that made today's tables
   are the model. Its output on the reference must give today's tables, byte by byte.
3. lxa: `look = <file>` in config.ini, and an option on the command line for one run. Read at start; checked (sizes, version, checksum); anything wrong with it:
   one message, own look. It replaces that area of the ROM in memory before the machine starts, so programs find the same addresses and the same free memory.
4. Tests in two groups. (a) Against 3.1: goldens, probes, reference pictures run with the original look; that file and the pictures of 3.1 are in the
   private goldens repository; without it they are skipped. (b) Public: pictures of lxa in its own look, made by lxa, plainly named as such (they show
   change, not correctness), and tests that need no picture (trees, texts, sizes). Rule 4 of AGENTS.md 1a stays for (a).
5. Out of the public tree: romfont_data.h, lxa_sysi_data.h in today's form, romfont.ref.out, probes that print 3.1's images, the check glyph, pictures of 3.1.
   They stay in history and in 0.16.x. Of a reference capture only the pictures go; window trees, texts and sizes are facts and stay public.
   Also 3.1's: the mouse pointer (`_intuition_default_pointer`). The busy pointer's origin is not recorded: treated the same.
6. README, gallery, desktop picture: new pictures. A page "The look of lxa": how to get 3.1's back, step by step for FS-UAE and a real Amiga.

## Not part of it
Themes chosen in a window; other fonts; icons of a Workbench; scaling of the font. The first copper list (192 bytes of register values) stays.

## Open, to be measured first
- Radio buttons: 3.1's have 17x9 pixels, the draft's diamond is 11 rows high: redraw it in 9.
- Programs that copy a system image's pixels or compare them; programs that draw their own checkmark or key beside ours.
- The two mouse pointers: drawn and shown to the user, too.
- Two-color and lores screens, old look (1.3 programs): the same shapes in those sizes; drawn and shown to the user before they are built in.

## Order
A. SaveLook and the loader (3.1's look still built in). B. Tests in two groups. C. Own artwork as default, original out of the tree. D. Texts, pictures, release.
After each part everything is tested and lxa is usable.
