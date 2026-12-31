# The look of lxa

Fonts, gadget images and mouse pointers are one file, a *look*: readable text, one letter or digit per pixel
(the format is described in `src/lxa/look.h`). lxa.rom is built with `src/look/default.look`, lxa's own artwork under the
MIT license. It has the sizes of AmigaOS 3.1's, so windows, gadgets and texts are in the same places, but it does not look
the same. Who wants the original look saves it on an Amiga of their own with [SaveLook](#savelook-the-look-of-your-own-amiga);
lxa does not contain it.

## Choosing a look

```
lxa --look original.look myapp          # for one run
export LXA_LOOK=~/original.look         # for all that this shell starts
```

or for good, in `~/.lxa/config.ini`:

```ini
[display]
look = ~/.lxa/original.look
```

The first of these three that is given counts. `own` instead of a file is lxa's own look, so `--look own` puts a setting
aside for one run; a file with that name is `./own`. More about paths: [configuration.md](configuration.md#display).

The file is read once, when lxa starts, and may have 1 MB. What it leaves out comes from lxa's own look. When it cannot be
used, lxa takes its own look altogether and says so in one line, with the line of the file if the reason is there; the
program runs as usual and its return code stays:

```
lxa: the look original.look cannot be used, lxa's own is: line 8000: the file ends here, in the middle of a picture
```

A look's pointers are what you see in lxa's window while a program shows none of its own. With `--rootless`, or with
`pointer = host` in `config.ini`, you see the pointer of your own desktop ([configuration.md](configuration.md#display)).

Programs find the same amount of free memory and the fonts at the same addresses, whatever the look.

## SaveLook: the look of your own Amiga

`SYS:Tools/SaveLook` is an Amiga program that writes the look of the AmigaOS it runs on into such a file. It is part of
lxa, but made to run on a real Amiga or in an emulator:

```
SaveLook [TO <file>] [QUIET]
```

Without `TO` the file is `RAM:original.look`, about 160 KB. QUIET leaves out the progress, not what is wrong. It also
starts from the Workbench, if you give it an icon.

While it works the file has another name, `original.look.new`, and at the end an older one is `original.look.old` for a
moment. Files of yours with such names stay as they are; SaveLook takes the next free one (`.ne1`, `.ol1`, ...).

| Return code | |
|---|---|
| 0 | The file is complete. |
| 5 | The file is there, but without something: this AmigaOS lacks it or has it in a size that lxa cannot use, a font could not be loaded, or there was not enough memory, if only for a moment. Each such part is named ("Left out: ..."), and lxa takes it from its own look. |
| 20 | Nothing was written: the disk is full or write-protected, the name is that of a drawer, there is not enough memory, Ctrl-C, ... An older file of that name is as it was; should even giving it its name back fail, SaveLook tells the name that it has now. |

What it needs: AmigaOS 2.04 (Kickstart 37) or later, any processor, 1 MB of memory. Measured in an emulator at the speed of
the machine: about 110 seconds on an A500 with a 68000, 40 on an A1200 and 10 on an A4000/040.

It only asks AmigaOS to draw, on a hidden screen of its own, and looks at the pixels. So the colors, the fonts and the
depth of your Workbench make no difference. Your Workbench is as before afterwards, also after Ctrl-C.

### What is saved

- topaz 8 and 9, the fonts in the ROM.
- The images of windows, scrollers, checkboxes and radio buttons in all sizes and states, for the look of AmigaOS 2, for
  programs with the older look and for screens with two colors; and which of their rows are repeated in larger title bars
  (not when one of the images that these rows belong to was left out).
- The menus' check mark and Amiga key. Their size follows the font, so SaveLook looks at every bitmap font in `FONTS:`
  and saves each size once. Sizes of fonts that your disk lacks come from lxa's look; that is no error, also when
  `FONTS:` lists a font whose file is missing, or a name that an earlier drawer of `FONTS:` has, too, which AmigaOS never
  opens (SaveLook names both). Outline fonts are
  not looked at, because they have any size. lxa has room for the sizes that Workbench 3.1's fonts need and for some
  more; when there are too many, SaveLook says how many it left out.
- The arrow of cycle gadgets and the check mark of scaled checkboxes. The arrows of GadTools' scrollers and listviews are no artwork: GadTools draws plain lines by a formula of the size, so they are in no look file.
- The mouse pointer as AmigaOS has it before anybody changes it in the Pointer preferences.
- The busy pointer. No call of AmigaOS hands it out, so SaveLook's window becomes the active one for a moment and shows
  it; its pixels are then in the sprite that `GfxBase->SimpleSprites` names, a documented structure. This is the one part
  that depends on your settings: when the normal pointer was changed in the Pointer preferences, SaveLook cannot know
  whether the busy one is still the original, and leaves it out. It also does when the mouse moves
  or another window becomes the active one all the time in the last seconds.

### AmigaOS versions

| Version | |
|---|---|
| 3.1 (40.63 on a 68000, 40.70 on a 68040) | complete |
| 3.2 (47.96) | Return code 5: the arrows and the size gadget for high resolution (`hi`) have other sizes there. The rest is saved, and lxa can use it. |
| 2.04, 2.1 | Not tried. There are no menu images, no scaled check mark and no busy pointer before 3.0; SaveLook names them, with return code 5. |
| 1.3 | "SaveLook needs AmigaOS 2.04 (Kickstart 37) or later." |

### Programs with lxa's own look

47 programs of the collection were run through 227 scenarios with both looks (Phase 294). Texts, places, files and return
codes are the same; what a program shows about time or free memory can differ, because an image that is drawn in other
steps takes another number of cycles. Some things look different from 3.1 in a way that is not only a matter of taste:

- lxa's screen depth gadget has bright upper left and dark lower right edges, 3.1's has its outline in one pen. On a
  screen whose shine pen is also the background pen (Professional Page 4) half of the edges cannot be seen.
- lxa's Amiga key is narrower than the image and leaves the columns to its right in the menu's background. In a menu
  nobody sees that; a program that puts the image into its window (ADPro) shows a white stripe there.
- Programs that bring images of their own, drawn to match 3.1 (cycle gadgets, arrows, check marks), show them beside lxa's.

A bold `W` of topaz 8 closes up with both looks: the font has no room for the second stroke.

### For developers

- `src/look/default.look` is a source file: edit it by hand and keep it lxa's own. SaveLook, run on lxa, saves the same,
  to the byte once it is packed: that includes its choice where rows of an image are equal (`rows`). Never put anything into it that was
  read off AmigaOS. ctest `own_look_check` (`tools/rdd/artwork.py`) compares each of its glyphs and images with 3.1's and
  searches the repository and an installation for 3.1's artwork; it needs the private captures. What is the
  same in both is named there, but for glyphs of up to 12 pixels. A glyph of more than 12 pixels that is not named must not
  become the same; the check prints how many are the same and how many differ in up to three pixels
  ([third-party-code.md](third-party-code.md)).
- The outer edge of a window lies above its gadgets until one of them is drawn alone. So the images' outermost columns and
  rows have the pen that the edge has there, or a click changes the frame (probes `intuition/edgesame*`).
- `tests/rdd/test_savelook.py` runs SaveLook on lxa, where it must give back lxa's look, and on the 3.1 reference, where
  the result must equal `look/original.look` among the private captures.
- lxa's tests ignore `LXA_LOOK` and `config.ini`. Pictures of AmigaOS 3.1 are compared with `look/original.look` of the
  private captures, everything else runs with lxa's own look or, with `LXA_TEST_LOOK=<file>`, with that one in its place
  (a relative path begins at the repository). `tests/look/other.look` is such a file, made from lxa's own by
  `tests/look/make_other.py`, which has the rule: all tests must pass with it, too. Run the script when default.look changes.
  A look that a test asks for and that lxa cannot use fails the test with lxa's reason; lxa goes on with its own look
  only for the user. The same holds for an `original.look` without a part, a menu size of lxa's own look or a height of
  the repeated rows. `lxa_get_look()` tells which look liblxa has.
- `tests/pictures` has pictures of lxa in its own look, to notice changes (its README.md).
- `mklook <file> <out> <size>` (`build/target/rom/`) checks and packs a complete file.
