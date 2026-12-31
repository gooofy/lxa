# Pictures of lxa's own look

`<scenario>/<snapshot>.png`: what lxa itself drew the last time somebody looked at
it. The pixels are the pens of the Amiga's screen, the palette is the screen's own;
nothing is scaled.

**They are no reference.** What is right comes from AmigaOS 3.1 only (AGENTS.md
§1a rule 1), and its pictures cannot be in this repository, because they show its
fonts and gadgets. These here show that something has *changed*, to everybody who
has a clone, not that it was correct before.

The scenarios are those of all goldens that run a program of lxa's own or a free one
and show no artwork of AmigaOS 3.1 (`is_public()` in `tools/rdd/pictures.py`), and those in `tests/scenarios/pictures`, which
add what no public golden shows: topaz 9, 2 and 16 colors, a color font. The look is
`tests/look/other.look` (`LOOK` in `tools/rdd/pictures.py`), whatever look the other
tests run with; `rdd pictures` takes no picture with another.

## A test `pictures_<scenario>` fails

It names the picture here, the new one, and one that shows in red where they differ
(both in `build/pictures-failed/<scenario>/`). Look at them:

- nobody wanted to change that: it is a fault;
- the change was the purpose: check it against 3.1 (the golden, a probe), then
  write the new pictures and commit them with the change that made them:

```bash
cd tools
python3 -m rdd pictures                       # compare all
python3 -m rdd pictures --update <scenario>   # write those that differ
```

Two runs give the same picture, also on a busy machine. If they do not, find out why;
there is no tolerance. A program that is not installed is skipped (77).
`pictures_lint` checks that every such scenario has pictures, that no other has, that
git knows them, and that they hold nothing but the picture.
