# ROM fonts (topaz 8 and topaz 9)

graphics.library's built-in fonts are lxa's own drawings, in `src/look/default.look`
(MIT license), which the build packs into `lxa.rom` (`src/rom/lxa_look.h`). Another
look file can replace them for a run, for example the original one, saved on your
own Amiga ([look.md](look.md)). Some of the glyphs came out like 3.1's
([third-party-code.md](third-party-code.md)).

What programs can rely on is as on AmigaOS 3.1 (KS 40.70), measured on the reference
machine as a black box (AGENTS.md §1a rule 5): topaz 8 is 8x8, baseline 6, flags
`ROMFONT|DESIGNED`, `ln_Pri` 10; topaz 9 is 10x9 (`tf_XSize` 10), baseline 6, style
`EXTENDED`, flags `ROMFONT|TALLDOT|DESIGNED`, `ln_Pri` 0. Both cover characters
32-255 with no `CharSpace`/`CharKern` tables; characters 128-159 use the default
glyph. `OpenFont()` without an exact size returns the closest size (5, 7 -> 8;
10..20 -> 9) and `ta_YSize` 0 matches nothing.

topaz 8's glyphs lie in the strike in the order of the characters, each 8 pixels
wide, from 32 to 127 and from 161 to 255, then the default glyph; 160 is the space.
`tf_Modulo` is 192, as on 3.1. Programs that read the strike without `tf_CharLoc`
find them there. topaz 9's are packed by lxa.

The probe `tests/probes/graphics/romfont.c` prints all fields and tables, a hash of
the strike and every glyph as `Text()` draws it. Its output on 3.1 shows 3.1's
glyphs, so it is with the private captures, and the repository has stars in their
place: `ref_expected_outputs` compares the fields everywhere, and the glyphs where
the original look and the captures are there ([rdd-snapshot.md](rdd-snapshot.md)).
