"""The app gallery: what runs on lxa, how well, and a picture of each app.

    python3 -m rdd appgallery capture [App...] [--private DIR] [--build DIR]
    python3 -m rdd appgallery public
    python3 -m rdd appgallery private [--out DIR]

There are two pages of the same kind.  ``public`` writes doc/apps.md, with the
pictures in doc/apps/: only the apps whose manifest says ``"public": true``
(apps/README.md), which are those that everybody may copy.  ``private`` writes
index.html with all apps of the catalogue, by default into ../lxa-apps-gallery
beside the repository.  It refuses a directory inside a git work tree, so that
nothing of it can be committed by mistake.

Both come from the ratings (apps/compat.yaml), the manifests and one picture
per app.  ``capture`` takes the pictures on lxa, from the scenarios in
tests/scenarios/gallery/<App>.yaml: that of a public app goes to doc/apps/,
any other to the private gallery.  A program for the Shell has no picture.

The words cannot say more than the runs showed: "whole workflow" stands only
where a workflow was rated, and a rating of silver or less needs a sentence
about what is wrong (``gallery`` in the manifest).
"""

import argparse
import html
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

from rdd import bundle, compat, corpus
from rdd.scenario import ROOT, Scenario, ScenarioError

PUBLIC_PAGE = os.path.join(ROOT, "doc", "apps.md")
PUBLIC_PICTURES = os.path.join(ROOT, "doc", "apps")
PRIVATE_DIR = os.path.normpath(os.path.join(ROOT, "..", "lxa-apps-gallery"))
CAPTURES = os.path.join(ROOT, "tests", "scenarios", "gallery")
SNAPSHOT = "picture"

LEGEND = [
    ("platinum", "Everything compared is the same as on AmigaOS 3.1: pictures, windows, menus, saved files."),
    ("gold", "The same, except for small differences in the picture."),
    ("silver", "Every step works, but something looks or is saved differently."),
    ("bronze", "It starts, but a later step fails that works on AmigaOS 3.1."),
    ("garbage", "It crashes or does not open its window."),
    ("untested", "There is no usable comparison with AmigaOS 3.1."),
]


TRADEMARKS = ("Amiga and AmigaOS are trademarks of their respective owners. lxa is an independent project, not "
              "affiliated with or endorsed by them. Other names belong to their owners.")


class GalleryError(Exception):
    pass


# -- where things may go --------------------------------------------------------

def in_work_tree(path):
    """Whether `path`, which need not exist yet, is in a git work tree."""
    d = os.path.realpath(path)
    while not os.path.lexists(os.path.join(d, ".git")):
        if os.path.dirname(d) == d:
            return False
        d = os.path.dirname(d)
    return True


def _private_place(directory):
    if in_work_tree(directory):
        raise GalleryError("%s is inside a git work tree: the private gallery must stay outside" % directory)
    return directory


def picture_path(name, manifest, private_dir):
    """The file for the picture of an app."""
    if corpus.is_public(manifest) and "no_picture" not in manifest["gallery"]:
        return os.path.join(PUBLIC_PICTURES, name + ".png")
    return os.path.join(_private_place(private_dir), "pictures", name + ".png")


# -- the facts of an app --------------------------------------------------------

def _program(m):
    return "%s/%s" % (m["dir"], m["executable"])


def _tested(name, rated, words):
    said = words.get("tested")
    if rated["rating"] == compat.UNTESTED:
        return "Not compared with AmigaOS 3.1."
    if compat.coverage_of(rated) == "workflow":
        if not said:
            raise GalleryError("%s: rated by a workflow, gallery.tested must say which" % name)
        return "Workflow. " + said
    if len(rated.get("scenarios", {})) > 1:
        if not said:
            raise GalleryError("%s: rated by more than its start, gallery.tested must say what" % name)
        return "Starts, and more than what it shows first was compared with AmigaOS 3.1. " + said
    if said:
        raise GalleryError("%s: only its start was rated, so gallery.tested claims too much" % name)
    return "Starts. What it shows first was compared with AmigaOS 3.1; working with it was not."


def _faults(name, rated, words):
    said = words.get("faults")
    if said:
        return said
    if rated["rating"] == "platinum":
        return "None seen in the test."
    if rated["rating"] == "gold":
        return "Small differences in the picture; nothing else seen in the test."
    if rated["rating"] == compat.UNTESTED:
        return "Not known."
    raise GalleryError("%s: rated %s, gallery.faults must say what is wrong" % (name, rated["rating"]))


def entries(manifests, db, private=False):
    """What the page says about each app, the best rating first.  Without
    `private` only the public apps."""
    out = []
    for name, m in corpus.apps(manifests).items():
        if not (private or corpus.is_public(m)):
            continue
        errors = corpus.validate(m, name)
        if errors:
            raise GalleryError("; ".join(errors))
        rated = db.get("apps", {}).get(name)
        if not rated:
            raise GalleryError("%s: no entry in compat.yaml" % name)
        words, licence = m.get("gallery", {}), m.get("licence", {})
        out.append({"app": name, "name": m["name"], "version": m["version"],
                    "description": m["description"] + (" (demo version)" if licence.get("demo") else ""),
                    "licence": licence.get("name", "not known"), "stated_in": licence.get("stated_in"),
                    "get": words.get("get"), "install": words.get("install"), "needs": words.get("needs"), "rating": rated["rating"],
                    "coverage": "workflow" if compat.coverage_of(rated) == "workflow"
                    else "start and more" if len(rated.get("scenarios", {})) > 1 else "start",
                    "tested": _tested(name, rated, words), "faults": _faults(name, rated, words),
                    "picture": words.get("picture", "%s on lxa" % m["name"]), "public": corpus.is_public(m),
                    "no_picture": words.get("no_picture"), "program": _program(m), "demo": licence.get("demo"),
                    "last_tested": rated.get("last_tested")})
    return sorted(out, key=lambda e: (-compat.rank(e["rating"]), e["name"].casefold()))


# -- the public page ------------------------------------------------------------

def _names_part(m, manifests):
    """Whether the name of a public app contains that of one that is not public:
    a free successor, or a demo of the full version."""
    return any(isinstance(o, dict) and not corpus.is_public(o) and o.get("name") and o["name"] != m["name"] and
               re.search(r"(?<!\w)%s(?!\w)" % re.escape(o["name"]), m["name"], re.I) for o in manifests.values())


def without_longer_names(text, manifests):
    """The text without what names a public app whose name may contain that of
    another one: a demo, or a free successor.  The full or older version is an
    app of its own and not public; so is one whose name goes on after that of
    the public app, and its name stays in the text."""
    private = {n for name, m in corpus.apps(manifests).items() if not corpus.is_public(m)
               for n in {name, m.get("dir", name), m.get("name", name)} | set(m.get("also_called", ())) if n}
    for name, m in corpus.apps(manifests).items():
        if corpus.is_public(m) and (m["licence"].get("demo") or _names_part(m, manifests)):
            own = {name, m["name"], m["gallery"]["get"], _program(m)}
            for word in sorted(own, key=len, reverse=True):
                longer = sorted((n for n in private if word.casefold() in n.casefold() and len(n) > len(word)),
                                key=len, reverse=True)
                text = re.sub("(%s)|%s" % ("|".join(r"(?<!\w)(?i:%s)(?!\w)" % re.escape(n) for n in longer) or "(?!)",
                                           re.escape(word)), lambda found: found.group(1) or "", text)
    return text


def _check_names(text, manifests):
    """No app that is not public may be named, nor the version of one that has
    the name of a public app."""
    text = without_longer_names(text, manifests)
    public = {m["name"].casefold() for m in manifests.values() if corpus.is_public(m)}
    for name, m in manifests.items():
        if isinstance(m, dict) and not corpus.is_public(manifests.get(m.get("alias_of"), m)):
            names = {name, m.get("dir", name), m.get("name", name)} | set(m.get("also_called", ()))
            if m.get("name", "").casefold() in public:
                # an old version of a free program: its directory has the program's name
                names = {n for n in names if n.casefold() not in public and not corpus.is_free(m)} | {m["version"]}
            for word in names | {re.sub(r"\s*\(.*\)", "", n) for n in names}:
                if word and re.search(r"(?<!\w)%s(?!\w)" % re.escape(word), text, re.I):
                    raise GalleryError("the public page would name %s, which is not public" % word)


def render_public(manifests, db):
    """The text of doc/apps.md."""
    shown = entries(manifests, db)
    several = len({e["last_tested"] for e in shown if e["last_tested"]}) > 1     # then each entry says which
    lines = [
        "# Applications on lxa", "",
        "Amiga programs that run on lxa, with a rating of how well. Their authors gave them away free of charge; "
        "the terms are in each entry. They were %s." % compat.rated_with(shown), "",
        "**The programs are not part of lxa.** To try one:", "",
        "1. Build lxa, see [Building from Source](../README.md#building-from-source). The command below also needs "
        "Python 3 with PyYAML.",
        "2. Get the program from the address in its entry; the version there can differ from the one tested. "
        "Most come as `.lha` archives, which `lha x` unpacks.",
        "3. Put it into the directory `lxa-apps` beside the lxa repository (or the one that `LXA_APPS` names), so "
        "that the program is where its entry says, with the same capital letters in the first directory name.",
        "4. Start it from the repository with `rdd play`, which works on a copy of its own:", "",
        "```bash", "cd tools", "python3 -m rdd play %s" % (shown[0]["app"] if shown else "<App>"), "```", "",
        "Any other Amiga program starts with `lxa path/to/program`.", "",
        "## Ratings", "",
        "A rating is the result of running the same steps on lxa and on AmigaOS 3.1 in an emulator, and "
        "comparing the two. It says nothing about what was not tried. \"Start\" means that only what the "
        "program shows first was compared, \"workflow\" that it was also used, for what its entry names.", "",
        "The pictures on this page show lxa's own look. The comparison itself was made with the fonts, "
        "gadget images and pointers of AmigaOS 3.1 loaded into lxa ([look.md](look.md)), because only then "
        "can two screens be compared pixel by pixel. So where an entry says that pictures are the same, it "
        "means those, not the ones shown here.", "",
        "| Rating | Meaning |", "|---|---|"]
    lines += ["| **%s** | %s |" % (r.capitalize(), text) for r, text in LEGEND]
    lines += ["", "## Overview", "", "| Program | What it is | Rating | Tested |", "|---|---|---|---|"]
    lines += ["| [%s](#%s) | %s | %s | %s |" % (e["name"], e["app"], e["description"], e["rating"].capitalize(),
                                               e["coverage"]) for e in shown]
    for e in shown:
        lines += ["", '<a id="%s"></a>' % e["app"], "## %s" % e["name"], "", e["description"] + ".", "",
                  "*%s*" % e["no_picture"] if e["no_picture"] else "![%s](apps/%s.png)" % (e["picture"], e["app"]), "",
                  "- **Rating**: %s%s" % (e["rating"].capitalize(),
                                          ", with lxa %s" % e["last_tested"] if several and e["last_tested"] else ""),
                  "- **What was tested**: %s" % e["tested"],
                  "- **Known faults**: %s" % e["faults"],
                  "- **Version**: %s" % e["version"],
                  "- **License**: %s (%s)" % (e["licence"], e["stated_in"]),
                  "- **Get it**: <%s>" % e["get"]]
        if e["demo"]:
            lines.append("- **Demo version**: %s" % e["demo"])
        for label, key in (("Needs", "needs"), ("Install", "install")):
            if e[key]:
                lines.append("- **%s**: %s" % (label, e[key]))
        lines.append("- **Start**: `python3 -m rdd play %s`, with the program at `lxa-apps/%s`" % (
            e["app"], e["program"]))
    lines += ["", "---", "", "This page is generated by `python3 -m rdd appgallery public`; the pictures were "
              "taken on lxa. What the pictures show was written for them and did not come with the programs.", "", TRADEMARKS, ""]
    text = "\n".join(lines)
    _check_names(text, manifests)
    return text


def write_public(manifests, db, page=PUBLIC_PAGE):
    """Write the page; its pictures are in the directory beside it."""
    text = render_public(manifests, db)
    pictures = os.path.splitext(page)[0]
    there = set(os.listdir(pictures)) if os.path.isdir(pictures) else set()
    wanted = {e["app"] + ".png" for e in entries(manifests, db) if not e["no_picture"]}
    if there - wanted:
        raise GalleryError("%s holds what belongs to no public app: %s" % (pictures, ", ".join(sorted(there - wanted))))
    if wanted - there:
        raise GalleryError("no picture of %s: run `rdd appgallery capture`" % ", ".join(sorted(wanted - there)))
    with open(page, "w", encoding="utf-8") as f:
        f.write(text)
    return page


# -- the private page -----------------------------------------------------------

CSS = """
:root{--bg:#fbfbfa;--fg:#1d1d1b;--muted:#6b6b66;--line:#e2e1dc;--card:#fff}
@media (prefers-color-scheme:dark){:root{--bg:#171716;--fg:#ecebe6;--muted:#a3a29b;--line:#33332f;--card:#1f1f1d}}
body{margin:0;padding:24px 16px;background:var(--bg);color:var(--fg);font:15px/1.5 system-ui,sans-serif}
main{max-width:1320px;margin:0 auto}h1{margin:0}h2{margin:0;font-size:18px}
.sub,dt{color:var(--muted)}
.apps{display:grid;grid-template-columns:repeat(auto-fill,minmax(400px,1fr));gap:16px;margin-top:24px}
article{background:var(--card);border:1px solid var(--line);border-radius:8px;padding:14px;overflow-wrap:anywhere}
article img{width:100%;height:auto;margin:10px 0}
.none{padding:40px 0;text-align:center;color:var(--muted)}
.r{float:right;font-weight:600}
dl{display:grid;grid-template-columns:auto 1fr;gap:2px 12px;margin:0;font-size:14px}dd{margin:0}
"""


def render_private(shown, db, have):
    """The text of index.html; `have`: the apps with a picture."""
    esc = html.escape
    parts = ["<!doctype html><html lang=en><head><meta charset=utf-8>",
             "<meta name=viewport content='width=device-width,initial-scale=1'>",
             "<title>Applications on lxa (private)</title><style>%s</style></head><body><main>" % CSS,
             "<h1>Applications on lxa</h1>",
             "<p class=sub>Private: all %d applications of the catalog, %s.</p>" % (len(shown), esc(compat.rated_with(shown))), "<dl>"]
    parts += ["<dt>%s</dt><dd>%s</dd>" % (r.capitalize(), esc(text)) for r, text in LEGEND]
    parts.append("</dl><div class=apps>")
    for e in shown:
        parts.append("<article><span class=r>%s</span><h2>%s %s</h2><div class=sub>%s</div>" % (
            e["rating"].capitalize(), esc(e["name"]), esc(e["version"]), esc(e["description"])))
        parts.append('<img alt="%s" src="pictures/%s.png">' % (esc(e["picture"]), esc(e["app"])) if e["app"] in have
                     else "<div class=none>No picture</div>")
        rows = [("Tested", e["tested"]), ("Known faults", e["faults"]),
                ("License", e["licence"] + (" (%s)" % e["stated_in"] if e["stated_in"] else "")),
                ("Demo version", e["demo"]), ("Get it", e["get"]), ("Needs", e["needs"]),
                ("Install", e["install"]), ("Start", "python3 -m rdd play %s" % e["app"]),
                ("Shown publicly", "yes" if e["public"] else "no")]
        parts.append("<dl>%s</dl></article>" % "".join(
            "<dt>%s</dt><dd>%s</dd>" % (k, esc(v)) for k, v in rows if v))
    parts.append("</div></main></body></html>\n")
    return "\n".join(parts)


def write_private(manifests, db, out=PRIVATE_DIR, public_pictures=PUBLIC_PICTURES):
    """Write index.html with all apps; the public pictures are copied to it."""
    _private_place(out)
    shown = entries(manifests, db, private=True)
    pictures = os.path.join(out, "pictures")
    os.makedirs(pictures, exist_ok=True)
    for e in shown:
        source = os.path.join(public_pictures, e["app"] + ".png")
        if e["public"] and os.path.isfile(source):
            shutil.copyfile(source, os.path.join(pictures, e["app"] + ".png"))
    have = {e["app"] for e in shown if os.path.isfile(os.path.join(pictures, e["app"] + ".png"))}
    page = os.path.join(out, "index.html")
    with open(page, "w", encoding="utf-8") as f:
        f.write(render_private(shown, db, have))
    return page


# -- pictures -------------------------------------------------------------------

HIRES, SUPERHIRES, LACE, BOARD = 0x8000, 0x20, 0x4, 0x50000000


def pixel_scale(display_id):
    """(x, y): how often to repeat a pixel of this screen mode so that the
    picture has the shape it has on a monitor."""
    if display_id >= BOARD:
        return 1, 1
    wide = 4 if display_id & HIRES and display_id & SUPERHIRES else 2 if display_id & HIRES else 1
    x, y = 4 // wide, 2 if display_id & LACE else 4
    return (x // 2, y // 2) if x > 1 else (x, y)


def enlarge(w, h, pens, scale):
    """The picture with each pixel repeated -> (w, h, pens)."""
    sx, sy = scale
    rows = [b"".join(pens[i:i + 1] * sx for i in range(y * w, (y + 1) * w)) for y in range(h)]
    return w * sx, h * sy, b"".join(r * sy for r in rows)


def capture_scenario(name):
    path = os.path.join(CAPTURES, name + ".yaml")
    try:
        return Scenario(path)
    except (OSError, ScenarioError) as e:
        raise GalleryError("%s: no scenario for its picture (%s)" % (name, e)) from e


def capture(name, target, build=None):
    """Run the app's scenario on lxa and write its picture to `target`."""
    scn = capture_scenario(name)
    with tempfile.TemporaryDirectory(prefix="rdd-picture-") as tmp:
        out = os.path.join(tmp, "lxa")
        cmd = [sys.executable, "-m", "rdd.backend_lxa", scn.path, out, "--look", "own"] + (["--build", build] if build else [])
        run = subprocess.run(cmd, cwd=ROOT, capture_output=True, text=True, errors="replace",
                             env=dict(os.environ, PYTHONPATH=os.path.join(ROOT, "tools")))
        if run.returncode:
            try:
                with open(os.path.join(out, "result.json")) as f:
                    why = compat._first_error(json.load(f))
            except (OSError, ValueError):
                why = run.stderr[-500:]
            raise GalleryError("%s: %s" % (name, why))
        shot = os.path.join(out, SNAPSHOT)
        w, h, pens = bundle.read_palette_png(os.path.join(shot, "screen.png"))
        with open(os.path.join(shot, "palette.json")) as f:
            palette = json.load(f)
        with open(os.path.join(shot, "tree.json")) as f:
            mode = json.load(f)["screens"][0]["display_id"]
        os.makedirs(os.path.dirname(target), exist_ok=True)
        w, h, pens = enlarge(w, h, pens, pixel_scale(mode))
        bundle.write_palette_png(target, w, h, palette, pens)
    return target


# -- command line ---------------------------------------------------------------

def main(argv=None):
    ap = argparse.ArgumentParser(prog="rdd appgallery", description="the public and the private app gallery")
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("capture", help="take the pictures on lxa")
    p.add_argument("apps", nargs="*", help="manifest names (default: all)")
    p.add_argument("--private", default=PRIVATE_DIR, help="the private gallery (default: %(default)s)")
    p.add_argument("--build")
    sub.add_parser("public", help="write doc/apps.md")
    p = sub.add_parser("private", help="write the page with all apps")
    p.add_argument("--out", default=PRIVATE_DIR, help="where to (default: %(default)s)")
    a = ap.parse_args(argv)
    manifests = corpus.load()
    apps = corpus.apps(manifests)
    try:
        if a.cmd == "public":
            print("written: %s" % write_public(manifests, compat.load_db()))
        elif a.cmd == "private":
            print("written: %s" % write_private(manifests, compat.load_db(), os.path.abspath(a.out)))
        else:
            failed = 0
            for name in a.apps or sorted((n for n, m in apps.items() if m.get("kind") != "cli"), key=str.casefold):
                if name not in apps:
                    raise GalleryError("no app %r" % name)
                try:
                    print("picture: %s" % capture(name, picture_path(name, apps[name], os.path.abspath(a.private)),
                                                  a.build and os.path.abspath(a.build)), flush=True)
                except GalleryError as e:
                    failed += 1
                    print("rdd appgallery: %s" % e, file=sys.stderr)
            return 1 if failed else 0
    except GalleryError as e:
        print("rdd appgallery: %s" % e, file=sys.stderr)
        return 1
    return 0
