# The look of lxa

The font, the gadget images and the mouse pointers of lxa are one file, a *look*. lxa comes with a look of its own, drawn
for lxa and under its MIT license (`src/look/default.look`). It has the sizes of AmigaOS 3.1's, so windows, gadgets and
texts are in the same places, but it does not look the same.

lxa does not contain the original look of AmigaOS. If you have an Amiga or an emulator with AmigaOS, you can save it
there and load it into lxa:

1. [Save the original look](#saving-the-original-look), in an emulator or on a real Amiga.
2. [Switch it on](#switching-a-look-on-and-off), for one run or for good.

You can also [make a look of your own](#making-a-look-of-your-own).

## Saving the original look

lxa brings an Amiga program for this, `SaveLook`. You run it on the Amiga, not in lxa: in lxa it saves the look that lxa
has. After the first start of lxa it is the file `~/.lxa/System/Tools/SaveLook` on Linux. AmigaOS 3.1 is best;
[other versions](#amigaos-versions) lack some parts.

### With FS-UAE

You need an FS-UAE configuration that starts your Workbench. FS-UAE can show a directory of Linux as an Amiga hard drive;
that is how the program gets in and the file gets out.

1. Make a directory and copy SaveLook into it:

   ```bash
   mkdir ~/look
   cp ~/.lxa/System/Tools/SaveLook ~/look/
   ```

2. Add these lines to your configuration, the file that ends in `.fs-uae`. If it has a `hard_drive_1` already, take the
   next free number:

   ```ini
   hard_drive_1 = $HOME/look
   hard_drive_1_label = Look
   ```

3. Start FS-UAE. On the Workbench open a Shell and type:

   ```
   Look:SaveLook TO Look:original.look
   ```

   Leave the mouse alone until it is done. In an emulator at the speed of an A1200 that takes less than a minute.
4. The file is now `~/look/original.look` on Linux. Quit FS-UAE and put it where lxa's files are:

   ```bash
   cp ~/look/original.look ~/.lxa/
   ```

### With a real Amiga

These steps have not been tried on a real Amiga yet.

1. Bring the file `~/.lxa/System/Tools/SaveLook` to the Amiga the way you bring other files there: a memory card, a disk,
   the network, a serial cable. It has 24 KB.
2. In a Shell, in the drawer where it is, type `SaveLook TO RAM:original.look`. If the Shell says that the file is not
   executable, type `Protect SaveLook rwed` first. Leave the mouse alone until it is done: about two minutes on an A500
   without an accelerator.
3. Bring `RAM:original.look` back to Linux before you switch the Amiga off, and save it as `~/.lxa/original.look`. It has
   about 160 KB. Transfer it as a binary file: lxa refuses it when a byte was changed on the way.

The section [SaveLook in detail](#savelook-in-detail) has its return codes and what it saves.

## Switching a look on and off

For good, in `~/.lxa/config.ini`:

```ini
[display]
look = ~/.lxa/original.look
```

For one run, or for all that a shell of Linux starts:

```bash
lxa --look ~/.lxa/original.look myapp
export LXA_LOOK=~/.lxa/original.look
```

`--look` counts before `LXA_LOOK`, and that before `config.ini`.

To go back to lxa's own look, take the line out of `config.ini`. For one run `lxa --look own myapp` does it, whatever the
settings are. (A file with the name `own` is `./own`.) More about paths: [configuration.md](configuration.md#display).

The file is read once, when lxa starts, and may have 1 MB. What it leaves out comes from lxa's own look. When it cannot be
used, lxa takes its own look altogether and says so in one line, with the line of the file if the reason is there; the
program runs as usual and its return code stays:

```
lxa: the look original.look cannot be used, lxa's own is: line 8000: the file ends here, in the middle of a picture
```

A look's pointers are what you see in lxa's window while a program shows none of its own. With `--rootless`, or with
`pointer = host` in `config.ini`, you see the pointer of your own desktop ([configuration.md](configuration.md#display)).

Programs find the same amount of free memory and the fonts at the same addresses, whatever the look.

## Making a look of your own

A look file is text: a picture is made of rows, with one letter or digit per pixel. Any text editor can change it.

1. Copy `src/look/default.look` from lxa's source. Without the source, let lxa save its own look into a file of the
   current directory: `lxa --look own SYS:Tools/SaveLook TO my.look`. It looks at the fonts in `FONTS:` for the sizes of
   the menus' check mark and Amiga key; without Workbench 3.1's fonts there it saves only a few of them. The other sizes
   keep lxa's images.
2. Change the pictures. The letter A of topaz 8 looks like this (`#` is a pixel of the letter):

   ```
   glyph 65 loc 264 8
   ...##...
   ..####..
   .##..##.
   .##..##.
   .######.
   .##..##.
   .##..##.
   ........
   ```

   The sizes must stay as they are. Images and pointers use other letters and digits; the head of `src/lxa/look.h` explains
   them, and the whole format.
3. A file that SaveLook made has a check number in its last line, `end 58cf8b65`. Make it `end`, or lxa refuses the
   changed file.
4. Try it with `lxa --look my.look myapp`. If something is wrong, lxa names the line.

A look file may leave out whole parts: a font, an image, a pointer. They come from lxa's own look. A file with nothing but the
default pointer is a look, too. The first line must be `LXA-LOOK 1` and the last one `end`.

Whether a file with the letters and images of AmigaOS may be passed on is not settled, so keep the original look to
yourself.

## SaveLook in detail

`SYS:Tools/SaveLook` is an Amiga program that writes the look of the AmigaOS it runs on into a file:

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

## Programs with lxa's own look

47 programs were run through 227 scenarios, once with lxa's own look and once with the original one (Phase 294). Texts,
places, files and return codes are the same, but for what depends on the moment: a clock, the free memory, how far a text
is typed when the picture is taken, the order in which texts are drawn, a help bubble. An image that is drawn in other steps
takes another number of cycles, so such things come a little earlier or later. Three scenarios fail, with both looks and
before there were two as well: `sweep-ace`, `workflow-aztecc` and `workflow-amigabasic`. The last two run since Task S4.

The mouse pointers of Deluxe Paint V, Personal Paint and Final Writer were compared with AmigaOS 3.1 by eye, in 13 places,
with the original look loaded: shape, colors and place agree.

Some things look different from 3.1 in a way that is not only a matter of taste:

- lxa's screen depth gadget shows a dark window behind one with a bright frame and a dark shadow. Where the shine pen is
  also the background pen (Professional Page 4) the frame cannot be seen, where the shadow pen is (ProWrite) the dark
  parts cannot; the other half shows what it is.
- lxa's Amiga key is narrower than the image, with columns in the menu's background on both sides. In a menu nobody sees
  that; a program that puts the image into its window (ADPro) shows a narrow white stripe on each side.
- Programs that bring images of their own, drawn to match 3.1 (cycle gadgets, arrows, check marks), show them beside lxa's.

A bold `W` of topaz 8 closes up with both looks: the font has no room for the second stroke.

## For developers

- `src/look/default.look` is a source file: edit it by hand and keep it lxa's own. SaveLook, run on lxa
  with Workbench 3.1's fonts in `FONTS:`, saves the same, to the byte once it is packed: that includes its choice where
  rows of an image are equal (`rows`). Without those fonts the file has fewer sizes of the menus' images. Never put
  anything into it that was read off AmigaOS. ctest `own_look_check` (`tools/rdd/artwork.py`) compares each of its glyphs and images with 3.1's and
  searches the repository and an installation for 3.1's artwork; it needs the private captures. What is the
  same in both is named there, but for glyphs of up to 12 pixels. A glyph of more than 12 pixels that is not named must not
  become the same; the check prints how many are the same and how many differ in up to three pixels
  ([third-party-code.md](third-party-code.md)). One picture is excepted by name, that of ProTracker in `doc/apps`: the
  program draws the letters in it from its own data.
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
