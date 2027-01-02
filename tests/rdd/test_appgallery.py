"""The app gallery: a public page of free apps (doc/apps.md) and a private one
of all apps.  Needs neither the apps nor an emulator."""
import contextlib
import io
import json
import os
import re
import sys
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))

from rdd import appgallery, bundle, compat, corpus  # noqa: E402

LICENCE = {"name": "MIT", "stated_in": "LICENSE"}
GALLERY = {"get": "https://example.org/free", "picture": "a program in the editor"}


def manifest(directory, **kw):
    return dict({"dir": directory, "name": directory, "version": "1.0", "description": "test app",
                 "executable": directory}, **kw)


def free(directory, **kw):
    return manifest(directory, **dict({"public": True, "licence": LICENCE, "gallery": GALLERY}, **kw))


def rated(rating="gold", coverage="startup"):
    return {"rating": rating, "coverage": coverage, "last_tested": "0.15.0", "scenarios": {}, "divergences": []}


def database(manifests, **ratings):
    return {"generated": "2026-12-27",
            "apps": {n: ratings.get(n, rated()) for n in manifests}}


# what must not make an app public
NOT_PUBLIC = [{}, {"public": False}, {"public": "true"}, {"public": 1}, {"public": None}, {"public": "yes"},
              {"public": False, "licence": LICENCE, "gallery": GALLERY}, {"licence": LICENCE, "gallery": GALLERY}]


class ManifestFields(unittest.TestCase):
    def errors(self, m):
        return corpus.validate(m, "Foo")

    def test_valid(self):
        self.assertEqual(self.errors(free("Foo")), [])
        self.assertEqual(self.errors(manifest("Foo", licence={"name": "commercial"})), [])
        self.assertEqual(self.errors(manifest("Foo", public=False)), [])

    def test_a_public_app_says_its_licence_and_where_it_is_stated(self):
        for bad in (dict(licence=None), dict(licence={"name": "MIT"}), dict(licence={"stated_in": "x"}),
                    dict(licence={"name": " ", "stated_in": "x"}), dict(licence={"name": "MIT", "stated_in": ""}),
                    dict(gallery={"picture": "x"}), dict(gallery={"get": "https://example.org"}),
                    dict(gallery=dict(GALLERY, get="Aminet")),
                    dict(gallery=dict(GALLERY, no_picture="both"))):
            m = free("Foo", **{k: v for k, v in bad.items() if v is not None})
            for k, v in bad.items():
                if v is None:
                    del m[k]
            self.assertNotEqual(self.errors(m), [], bad)

    def test_wrong_types(self):
        for bad in (dict(public="true"), dict(public=1), dict(licence="MIT"), dict(licence={"nme": "MIT"}),
                    dict(gallery=[]), dict(gallery={"rating": "platinum"}), dict(gallery={"tested": 1})):
            self.assertNotEqual(self.errors(manifest("Foo", **bad)), [], bad)

    def test_default_is_no(self):
        for m in NOT_PUBLIC:
            self.assertFalse(corpus.is_public(manifest("Foo", **m)), m)
        self.assertTrue(corpus.is_public(free("Foo")))


class Base(unittest.TestCase):
    def setUp(self):
        d = tempfile.TemporaryDirectory(prefix="test-appgallery-")
        self.addCleanup(d.cleanup)
        self.d = d.name
        self.page = os.path.join(self.d, "doc", "apps.md")
        self.pictures = os.path.join(self.d, "doc", "apps")
        os.makedirs(self.pictures)

    def picture(self, name, directory=None):
        directory = directory or self.pictures
        os.makedirs(directory, exist_ok=True)
        bundle.write_palette_png(os.path.join(directory, name + ".png"), 2, 2, [[0, 0, 0]], bytes(4))


class PublicPage(Base):
    def write(self, manifests, db=None):
        return appgallery.write_public(manifests, db or database(manifests), self.page)

    def test_no_private_app_gets_in(self):
        """among the free ones, which have a picture and an address"""
        for m in NOT_PUBLIC:
            manifests = {"Free": free("Free"), "Secret": manifest("Secret", **m)}
            self.assertEqual([e["app"] for e in appgallery.entries(manifests, database(manifests))], ["Free"], m)
        valid = [m for m in NOT_PUBLIC if not corpus.validate(manifest("Secret", **m), "Secret")]
        self.assertGreater(len(valid), 2)
        manifests = {"Secret%d" % i: manifest("Secret%d" % i, **m) for i, m in enumerate(valid)}
        manifests["Free"] = free("Free")
        manifests["SecretAlias"] = {"dir": "SecretAlias", "alias_of": "Secret0"}
        self.picture("Free")
        self.write(manifests)
        with open(self.page) as f:
            text = f.read()
        self.assertIn("Free", text)
        self.assertNotIn("Secret", appgallery.without_others(text))
        self.assertIn("Secret0", appgallery.others_of(text))
        self.assertEqual(os.listdir(self.pictures), ["Free.png"])

    def test_the_page_says_with_which_lxa_its_programs_were_rated(self):
        """not with which the last one was, perhaps of an app that is not there"""
        manifests = {"Free": free("Free"), "Other": free("Other"), "Secret": manifest("Secret")}
        for name in ("Free", "Other"):
            self.picture(name)
        for other, text in (("0.9.0", "They were rated with lxa 0.9.0."),
                            ("0.10.0", "They were rated with lxa 0.9.0 to 0.10.0.")):
            self.write(manifests, database(manifests, Free=dict(rated(), last_tested="0.9.0"),
                                           Other=dict(rated(), last_tested=other),
                                           Secret=dict(rated(), last_tested="0.17.0")))
            with open(self.page) as f:
                page = f.read()
            self.assertIn(text, page)
            # an entry names its own only when they differ
            self.assertEqual(re.findall(r"\*\*Rating\*\*: (.*)", page),
                             ["Gold"] * 2 if other == "0.9.0" else ["Gold, with lxa 0.9.0", "Gold, with lxa 0.10.0"])

    def test_an_alias_is_as_public_as_its_app(self):
        """its name is often that of the app, in other letters"""
        self.picture("Free")
        secret, alias = manifest("Secret"), {"dir": "FREE", "alias_of": "Free"}
        self.write({"Free": free("Free"), "FREE_alias": alias})
        with self.assertRaises(appgallery.GalleryError):
            self.write({"Free": free("Free"), "FREE_alias": dict(alias, alias_of="Secret"), "Secret": secret})

    def test_a_text_that_names_a_private_app_is_refused(self):
        self.picture("Free")
        secret = manifest("scrt", name="Secret Paint (Demo)")
        for text in ("Successor of Secret Paint", "like SCRT", "see secret paint 4"):
            for m in (free("Free", description=text), free("Free", gallery=dict(GALLERY, faults=text)),
                      free("Free", licence=dict(LICENCE, stated_in=text))):
                with self.assertRaises(appgallery.GalleryError, msg=text):
                    self.write({"Free": m, "scrt": secret})
        self.assertFalse(os.path.exists(self.page))

    def test_other_names_of_a_private_app(self):
        """People shorten names, and so may a text: `also_called` lists them."""
        secret = manifest("scrt", name="Secret Paint Professional", also_called=["SecPaint", "Secret Paint"])
        self.assertEqual(corpus.validate(secret, "scrt"), [])
        for text in ("like SecPaint", "as in Secret Paint"):
            with self.assertRaises(appgallery.GalleryError, msg=text):
                self.write({"Free": free("Free", description=text), "scrt": secret})
        for bad in ("SecPaint", [], [""], [1]):
            self.assertNotEqual(corpus.validate(dict(secret, also_called=bad), "scrt"), [], bad)

    def test_another_version_of_a_public_app(self):
        """A development version may be in the catalogue: the page has the
        program's name, but nothing about that version."""
        self.picture("Free")
        dev = manifest("Free-dev", name="Free", version="9.1a2")
        self.write({"Free": free("Free"), "Free-dev": dev})
        for text in ("newer: 9.1a2", "see Free-dev"):
            with self.assertRaises(appgallery.GalleryError, msg=text):
                self.write({"Free": free("Free", description=text), "Free-dev": dev})

    def test_an_old_version_of_the_same_free_program(self):
        """Its directory may have the name of the program's file; its version
        stays off the page."""
        old = manifest("ABCpro", name="ABC-Pro", version="1.7", licence={"name": "MIT", "stated_in": "readme"})
        new = dict(name="ABC-Pro", version="2.3", executable="ABCpro")
        self.picture("ABCpro2.3")
        self.write({"ABCpro": old, "ABCpro2.3": free("ABCpro2.3", **new)})
        with self.assertRaises(appgallery.GalleryError):
            self.write({"ABCpro": old, "ABCpro2.3": free("ABCpro2.3", **dict(new, description="better than 1.7"))})
        with self.assertRaises(appgallery.GalleryError):
            self.write({"ABCpro": dict(old, licence={"name": "commercial"}), "ABCpro2.3": free("ABCpro2.3", **new)})

    def test_how_to_install(self):
        m = {"Free": free("Free", gallery=dict(GALLERY, install="Put foo into Libs."))}
        self.assertIn("- **Install**: Put foo into Libs.\n", appgallery.render_public(m, database(m)))

    def demo(self, **kw):
        return free("PaintDemo", **dict({
            "name": "Paint 2 demo", "description": "drawing program", "executable": "Paint 2",
            "licence": {"name": "free distribution", "stated_in": "ReadMe of the demo", "demo": "cannot save"},
            "gallery": dict(GALLERY, get="https://example.org/Paint-2-demo", picture="Paint 2 demo")}, **kw))

    def test_a_demo_is_shown_as_one(self):
        m = {"PaintDemo": self.demo(), "Free": free("Free")}
        text = appgallery.render_public(m, database(m))
        self.assertIn("**Demo version**: cannot save", text)
        self.assertIn("ReadMe of the demo", text)
        self.assertEqual(text.count("Demo version"), 1)
        self.assertIn("drawing program (demo version)", text)

    def test_a_demo_does_not_make_the_full_version_public(self):
        full = manifest("Paint2", name="Paint 2", licence={"name": "commercial"})
        m = {"Paint2": full, "PaintDemo": self.demo()}
        self.picture("PaintDemo")
        self.write(m)
        with open(self.page) as f:
            text = f.read()
        self.assertFalse(corpus.is_public(full))
        self.assertNotIn("Paint2", appgallery.without_others(text))
        self.assertEqual([e["app"] for e in appgallery.entries(m, database(m))], ["PaintDemo"])
        # nor may the demo's entry speak of the full version, or its picture be there
        for more in (dict(description="like Paint 2"), dict(gallery=dict(GALLERY, picture="Paint 2 at work"))):
            with self.assertRaises(appgallery.GalleryError, msg=more):
                self.write({"Paint2": full, "PaintDemo": self.demo(**more)})
        self.picture("Paint2")
        with self.assertRaises(appgallery.GalleryError):
            self.write(m)

    def test_a_free_successor_of_a_private_program(self):
        """Its name begins with that of the older version, which is not free."""
        old = manifest("Lister", name="Lister", licence={"name": "commercial"})
        new = dict(name="Lister 5", gallery=dict(GALLERY, picture="Lister 5 with two windows"))
        self.picture("Lister5")
        self.write({"Lister": old, "Lister5": free("Lister5", **new)})
        for text in ("better than Lister", "Lister 4 has no icons"):
            with self.assertRaises(appgallery.GalleryError, msg=text):
                self.write({"Lister": old, "Lister5": free("Lister5", **dict(new, description=text))})

    def test_a_private_program_with_a_longer_name(self):
        """The name of a public app does not hide that of a private one which
        only begins with it."""
        old = manifest("Lister", name="Lister", licence={"name": "commercial"})
        big = manifest("Suite", name="Lister 5 Magellan", licence={"name": "commercial"})
        new = dict(name="Lister 5", gallery=dict(GALLERY, picture="Lister 5 with two windows"))
        self.picture("Lister5")
        self.write({"Lister": old, "Suite": big, "Lister5": free("Lister5", **new)})
        with self.assertRaises(appgallery.GalleryError):
            self.write({"Lister": old, "Suite": big,
                        "Lister5": free("Lister5", **dict(new, description="Not Lister 5 Magellan"))})

    def test_a_demo_says_so_in_its_name_and_names_the_source(self):
        self.assertEqual(corpus.validate(self.demo(), "PaintDemo"), [])
        self.assertNotEqual(corpus.validate(self.demo(name="Paint 2"), "PaintDemo"), [])
        for licence in ({"name": "free distribution", "demo": "cannot save"},
                        {"name": "free distribution", "stated_in": "ReadMe", "demo": ""}):
            self.assertNotEqual(corpus.validate(self.demo(licence=licence), "PaintDemo"), [], licence)

    def test_trademarks(self):
        m = {"Free": free("Free")}
        self.assertIn("not affiliated with or endorsed by", appgallery.render_public(m, database(m)))

    def test_a_picture_of_another_app_is_refused(self):
        self.picture("Free")
        self.picture("Secret")
        with self.assertRaises(appgallery.GalleryError):
            self.write({"Free": free("Free"), "Secret": manifest("Secret")})

    def test_a_missing_picture_is_an_error(self):
        with self.assertRaises(appgallery.GalleryError):
            self.write({"Free": free("Free")})

    def test_an_app_without_a_picture_says_why(self):
        words = {"get": GALLERY["get"], "no_picture": "The program brings a font along that must not be here."}
        apps = {"Free": free("Free", gallery=words)}
        with open(self.write(apps), encoding="utf-8") as f:
            text = f.read()
        self.assertIn("The program brings a font along that must not be here.", text)
        self.assertNotIn("![", text)
        # it is taken for the private gallery only
        self.assertEqual(appgallery.picture_path("Free", apps["Free"], self.d), os.path.join(self.d, "pictures", "Free.png"))
        self.picture("Free")
        with self.assertRaises(appgallery.GalleryError):
            self.write(apps)

    def test_what_was_tested(self):
        self.picture("Free")
        self.write({"Free": free("Free")})
        with open(self.page) as f:
            self.assertIn("Starts", f.read())
        m = free("Free", gallery=dict(GALLERY, tested="Open a file and save it."))
        self.write({"Free": m}, database({"Free": m}, Free=rated("platinum", "workflow")))
        with open(self.page) as f:
            self.assertIn("Workflow. Open a file and save it.", f.read())

    def test_the_words_follow_the_ratings(self):
        """A text cannot claim more, or hide more, than the runs show."""
        tested = dict(GALLERY, tested="Open a file and save it.")
        for m, e in ((free("Free", gallery=tested), rated()),              # only its start was run
                     (free("Free"), rated("gold", "workflow")),            # which workflow?
                     (free("Free"), rated("silver")),                      # what is wrong?
                     (free("Free"), rated("bronze")), (free("Free"), rated("garbage"))):
            with self.assertRaises(appgallery.GalleryError, msg=e):
                appgallery.entries({"Free": m}, database({"Free": m}, Free=e))
        m = free("Free", gallery=dict(GALLERY, faults="A line is missing."))
        self.assertIn("A line is missing.", str(appgallery.entries({"Free": m}, database({"Free": m}, Free=rated("silver")))))

    def test_more_than_the_start_was_tested(self):
        """An app may have a scenario beside the one for its start that is no
        whole workflow: the page must not say that nothing else was tried."""
        two = dict(rated(), scenarios={"a.yaml": {}, "b.yaml": {}})
        m = free("Free", gallery=dict(GALLERY, tested="Text was typed."))
        e = appgallery.entries({"Free": m}, database({"Free": m}, Free=two))[0]
        self.assertIn("Text was typed.", e["tested"])
        self.assertNotIn("was not", e["tested"])
        self.assertEqual(e["coverage"], "start and more")
        m = free("Free")
        with self.assertRaises(appgallery.GalleryError):
            appgallery.entries({"Free": m}, database({"Free": m}, Free=two))

    def test_untested_claims_no_comparison(self):
        m = free("Free")
        e = appgallery.entries({"Free": m}, database({"Free": m}, Free=rated("untested")))[0]
        self.assertIn("not compared", e["tested"].lower())


class OtherPrograms(unittest.TestCase):
    """The section of doc/apps.md about the programs that are not free."""
    def section(self, manifests, **ratings):
        db = database(manifests, **ratings)
        text = appgallery.render_public(dict(manifests, Free=free("Free")), dict(db, apps=dict(db["apps"], Free=rated())))
        return appgallery.others_of(text)

    def rows(self, *args, **ratings):
        return re.findall(r"^\| (?!Program |---)(.*) \|$", self.section(*args, **ratings), re.M)

    def test_a_row_says_what_is_known(self):
        m = {"scrt": manifest("scrt", name="Secret Paint", version="2.1", description="paint program",
                              gallery={"tested": "A line was drawn."})}
        self.assertEqual(self.rows(m, scrt=rated("platinum", "workflow")),
                         ["Secret Paint | 2.1 | paint program | Platinum | workflow | 0.15.0"])
        self.assertEqual(self.rows({"scrt": dict(m["scrt"], gallery={})}),
                         ["Secret Paint | 2.1 | paint program | Gold | start | 0.15.0"])

    def test_it_comes_after_the_free_ones_which_are_not_in_it(self):
        m = {"Secret": manifest("Secret"), "Free": free("Free")}
        text = appgallery.render_public(m, database(m))
        self.assertGreater(text.index("## Other programs"), text.index("**Start**"))
        self.assertNotIn("| Free |", appgallery.others_of(text))
        self.assertEqual(appgallery.without_others(text).count("Secret"), 0)
        self.assertIn(appgallery.TRADEMARKS, appgallery.without_others(text))

    def test_neither_picture_nor_address(self):
        m = {"Secret": manifest("Secret", source="Disk 17", notes=["from a box"], executable="bin/Scr1",
                                gallery={"get": "https://example.org/secret", "picture": "a secret window",
                                         "install": "Unpack secret.lha.", "needs": "gold.library"})}
        text = self.section(m)
        for word in ("https", "example", "window", "lha", "gold.library", "Disk 17", "box", "Scr1", "!["):
            self.assertNotIn(word, text)

    def test_a_text_that_says_where_a_program_is_gets_refused(self):
        for text in ("See http://example.org.", "See www.example.org.", "From secret.adf.", "From SECRET.LHA.",
                     "From secret.dms.", "In /home/me/secret.", "In /mnt/disk.", "[here](secret.md)", "![x](y.png)",
                     "Serial number 123.", "serialno 5", "See ftp.example.org.", "On example.net/biz.", "me@example.org",
                     "In /opt/amiga/x.", "In ../apps/x.", "In ./x.", "DH0:Apps/x", "From secret.img.", "secret.scp",
                     "secret.exe"):
            for bad in (dict(gallery={"faults": text}), dict(description=text), dict(name=text), dict(version=text)):
                with self.assertRaises(appgallery.GalleryError, msg=bad):
                    self.section({"Secret": manifest("Secret", **bad)})

    def test_words_that_only_look_like_places(self):
        """such as those of the real descriptions"""
        for text in ("GUI designer / source generator", "C/C++ IDE", "It has no req.library.", "V3.1/V2.0, 16.5 or more",
                     "It writes to PAR: or SER: only.", "The window Info... is empty."):
            self.assertIn(text, self.section({"Secret": manifest("Secret", description=text)}))

    def test_sorted_by_name_whatever_the_rating_and_the_case(self):
        m = {n: manifest(n, gallery={"faults": "Wrong."}) for n in ("beta", "Alpha", "Gamma")}
        self.assertEqual([r.split(" |")[0] for r in self.rows(m, Gamma=rated("platinum"), Alpha=rated("bronze"))],
                         ["Alpha", "beta", "Gamma"])

    def test_one_row_for_each_program_and_version(self):
        faults = {"faults": "Wrong."}
        m = {"Cop1": manifest("Cop1", name="Paint", gallery=faults), "Cop2": manifest("Cop2", name="paint", gallery=faults),
             "Cop0": manifest("Cop0", name="Paint", version="0.9"), "COP1_alias": {"dir": "COP1", "alias_of": "Cop1"},
             "Cop3": manifest("Cop3", name="Free"), "FreeOld": manifest("FreeOld", name="Free", version="0.5")}
        db = dict(Cop1=rated("platinum"), Cop2=rated("silver"))
        rows = self.rows(m, **db)
        self.assertEqual([r.split(" | ")[:2] for r in rows], [["Free", "0.5"], ["Paint", "0.9"], ["paint", "1.0"]])
        self.assertIn("Silver", rows[2])            # of two copies the lower rating: no claim is too high

    def test_untested_ones_are_left_out(self):
        m = {"Dark": manifest("Dark"), "Secret": manifest("Secret")}
        self.assertNotIn("Dark", self.section(m, Dark=rated("untested")))

    def test_one_that_is_not_to_be_listed(self):
        """Its manifest says why; the private page has it all the same."""
        dev = manifest("Dev", name="Free", version="2.0a1", gallery={"unlisted": "An unreleased version."})
        m = {"Dev": dev, "Secret": manifest("Secret")}
        self.assertEqual(corpus.validate(dev, "Dev"), [])
        text = self.section(m)
        self.assertNotIn("2.0a1", text)
        self.assertNotIn("unreleased", text)
        self.assertIn("| Secret |", text)
        self.assertEqual(len(appgallery.entries(m, database(m), private=True)), 2)
        self.assertNotEqual(corpus.validate(free("Free", gallery=dict(GALLERY, unlisted="No.")), "Free"), [])
        self.assertNotEqual(corpus.validate(manifest("Dev", gallery={"unlisted": ""}), "Dev"), [])

    def test_a_demo_is_named_as_one(self):
        demo = {"name": "commercial", "stated_in": "ReadMe", "demo": "cannot save"}
        self.assertNotEqual(corpus.validate(manifest("Secret", licence=demo), "Secret"), [])
        self.assertEqual(corpus.validate(manifest("Secret", name="Secret (demo)", licence=demo), "Secret"), [])

    def test_known_differences_have_a_line_each(self):
        m = {"Secret1": manifest("Secret1"), "Secret2": manifest("Secret2"),
             "Secret3": manifest("Secret3", gallery={"faults": "It has no help."}),
             "Secret0": manifest("Secret0", version="3", gallery={"faults": "The title is missing."})}
        text = self.section(m, Secret1=rated("platinum"), Secret3=rated("platinum"), Secret0=rated("silver"))
        self.assertEqual(re.findall("^- (.*)$", text, re.M),
                         ["**Secret0** (3): The title is missing.",
                          "**Secret2** (1.0): Small differences in the picture; nothing else seen in the test.",
                          "**Secret3** (1.0): It has no help."])

    def test_no_section_without_such_programs(self):
        m = {"Free": free("Free")}
        text = appgallery.render_public(m, database(m))
        self.assertNotIn("ther programs", text)
        self.assertEqual(appgallery.without_others(text), text)


class PrivatePage(Base):
    def setUp(self):
        super().setUp()
        self.out = os.path.join(self.d, "private")
        self.manifests = {"Free": free("Free"), "Secret": manifest("Secret", licence={"name": "commercial"})}

    def write(self, out=None):
        return appgallery.write_private(self.manifests, database(self.manifests), out or self.out, self.pictures)

    def test_all_apps_with_their_pictures(self):
        self.picture("Free")
        self.picture("Secret", os.path.join(self.out, "pictures"))
        path = self.write()
        with open(path) as f:
            text = f.read()
        for src in re.findall(r'<img[^>]* src="([^"]+)"', text):
            self.assertTrue(os.path.isfile(os.path.join(self.out, src)), src)
        self.assertEqual(sorted(re.findall(r'src="pictures/(\w+)\.png"', text)), ["Free", "Secret"])

    def test_a_missing_picture_is_said(self):
        with open(self.write()) as f:
            self.assertEqual(f.read().count("No picture"), 2)

    def test_texts_are_escaped(self):
        self.manifests["Secret"]["name"] = "A<b>&"
        with open(self.write()) as f:
            self.assertIn("A&lt;b&gt;&amp;", f.read())

    def test_refused_in_a_git_work_tree(self):
        tree = os.path.join(self.d, "tree")
        os.makedirs(os.path.join(tree, "sub"))
        for marker in ("directory", "file"):        # a repository, a worktree
            git = os.path.join(tree, ".git")
            if marker == "directory":
                os.mkdir(git)
            else:
                os.rmdir(git)
                with open(git, "w") as f:
                    f.write("gitdir: elsewhere\n")
            link = os.path.join(self.d, "link-" + marker)
            os.symlink(os.path.join(tree, "sub"), link)
            for out in (tree, os.path.join(tree, "sub"), os.path.join(tree, "new", "deep"), link,
                        os.path.join(link, "new")):
                with self.assertRaises(appgallery.GalleryError, msg=out):
                    self.write(out)
                with self.assertRaises(appgallery.GalleryError, msg=out):
                    appgallery.picture_path("Secret", self.manifests["Secret"], out)
        self.assertEqual(sorted(os.listdir(tree)), [".git", "sub"])
        self.assertEqual(os.listdir(os.path.join(tree, "sub")), [])

    @unittest.skipUnless(os.path.lexists(os.path.join(ROOT, ".git")), "an unpacked archive, no repository")
    def test_the_command_refuses_this_repository(self):
        for out in ("build/apps", "doc"):
            with contextlib.redirect_stderr(io.StringIO()) as err:
                self.assertEqual(appgallery.main(["private", "--out", os.path.join(ROOT, out)]), 1)
            self.assertIn("git", err.getvalue())

    def test_default_place_is_outside(self):
        self.assertFalse(appgallery.in_work_tree(appgallery.PRIVATE_DIR))


class Shape(unittest.TestCase):
    """A pixel of the picture is as wide as it is high."""
    def test_scale(self):
        for mode, scale in ((0x29004, (1, 1)), (0x29000, (1, 2)), (0x21000, (2, 2)), (0x21004, (2, 1)),
                            (0x8000, (1, 2)), (0x50041000, (1, 1))):
            self.assertEqual(appgallery.pixel_scale(mode), scale, hex(mode))

    def test_enlarge(self):
        self.assertEqual(appgallery.enlarge(2, 1, b"\1\2", (2, 2)), (4, 2, b"\1\1\2\2" * 2))


class Committed(unittest.TestCase):
    """doc/apps.md is what the generator makes of the committed data."""
    @classmethod
    def setUpClass(cls):
        cls.manifests, cls.db = corpus.load(), compat.load_db()
        with open(appgallery.PUBLIC_PAGE, encoding="utf-8") as f:
            cls.text = f.read()

    def test_page_is_current(self):
        self.assertEqual(self.text, appgallery.render_public(self.manifests, self.db),
                         "run: cd tools && python3 -m rdd appgallery public")

    def test_no_private_app(self):
        apps = corpus.apps(self.manifests)
        public = {n for n, m in apps.items() if m.get("public") is True}
        text = appgallery.without_longer_names(appgallery.without_others(self.text), self.manifests)
        self.assertTrue(public)
        self.assertLess(len(public), len(apps))
        self.assertEqual({f for f in os.listdir(appgallery.PUBLIC_PICTURES)}, {n + ".png" for n in public if "no_picture" not in apps[n]["gallery"]})
        shown = {apps[n]["name"] for n in public}
        for n, m in self.manifests.items():
            if m.get("alias_of", n) not in public:
                words = {n, m.get("name", n), m["dir"], *m.get("also_called", ())}
                if words & shown:       # another version of a public app
                    words = (set() if corpus.is_free(m) else words - shown) | {m["version"]}
                for word in words:
                    self.assertIsNone(re.search(r"(?<!\w)%s(?!\w)" % re.escape(word), text, re.I), word)
        self.assertNotIn(os.path.basename(appgallery.PRIVATE_DIR), self.text)

    def test_the_other_programs(self):
        text = appgallery.others_of(self.text)
        rows = [r.split(" | ") for r in re.findall(r"^\| (?!Program |---)(.*) \|$", text, re.M)]
        apps = corpus.apps(self.manifests)
        self.assertEqual(sorted((r[0], r[1]) for r in rows),
                         sorted({(m["name"], m["version"]) for n, m in apps.items()
                                 if m.get("public") is not True and self.db["apps"][n]["rating"] != "untested"
                                 and "unlisted" not in m.get("gallery", {})}))
        self.assertNotIn("0.9.0a1", self.text)
        self.assertEqual([r[0].casefold() for r in rows], sorted(r[0].casefold() for r in rows))
        free_ones = {(m["name"], m["version"]) for m in apps.values() if m.get("public") is True}
        self.assertFalse(free_ones & {(r[0], r[1]) for r in rows})
        for word in ("http", "www.", "![", "](", ".adf", ".lha", ".dms", ".lzx", ".zip", "/home", "/mnt", "/media",
                     "lxa-apps", "serial", "archive", "floppy", "own copy", "<img", "<a "):
            self.assertNotIn(word, text.lower())
        for m in apps.values():
            if m.get("public") is not True:
                for private in [m["executable"], m.get("source"), *m.get("notes", ())]:
                    if private and len(private) > 12:
                        self.assertNotIn(private, text)

    def test_what_differs_is_said_in_words_of_its_own(self):
        for name, m in corpus.apps(self.manifests).items():
            if m.get("public") is not True and self.db["apps"][name]["rating"] in ("gold", "silver", "bronze", "garbage"):
                self.assertTrue(m.get("gallery", {}).get("faults"), name)

    def test_every_app_can_be_shown_privately(self):
        self.assertEqual(len(appgallery.entries(self.manifests, self.db, private=True)),
                         len(corpus.apps(self.manifests)))

    def test_every_app_with_a_window_has_a_capture_scenario(self):
        for name, m in corpus.apps(self.manifests).items():
            if m.get("kind") == "cli":      # no window to show
                continue
            scn = appgallery.capture_scenario(name)
            self.assertEqual(scn.manifest_name, name)
            self.assertEqual([a["name"] for k, a in scn.steps if k == "snapshot"], ["picture"], name)


class CacheKey(unittest.TestCase):
    def test_what_the_gallery_says_does_not_repeat_reference_runs(self):
        from unittest import mock
        from rdd import scenario
        keys = []
        with tempfile.TemporaryDirectory() as d, mock.patch.object(scenario, "APPS_META", d):
            path = os.path.join(d, "foo.yaml")
            with open(path, "w") as f:
                f.write("app: {manifest: Foo}\nsteps: [launch]\n")
            for m in (manifest("Foo"), free("Foo"), manifest("Foo", start={"stack": 9999})):
                with open(os.path.join(d, "Foo.json"), "w") as f:
                    json.dump(m, f)
                with mock.patch.object(scenario.appfiles, "listing", return_value=[]):
                    keys.append(scenario.Scenario(path).cache_key("build"))
        self.assertEqual(keys[0], keys[1])
        self.assertNotEqual(keys[0], keys[2])


if __name__ == "__main__":
    unittest.main()
