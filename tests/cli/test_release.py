"""tools/release.sh in a repository of its own, whose origin is a bare repository beside it.
`gh` is a stand-in that writes down what it is asked.  No network."""

import hashlib
import os
import re
import shutil
import subprocess
import tarfile
import tempfile
import unittest

import hostenv

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
URL = "https://github.com/example/lxa.git"
NOTES = """lxa 1.2.3 does more.

![Picture](https://raw.githubusercontent.com/example/lxa/v1.2.3/doc/a.png)
See the [changelog](https://github.com/example/lxa/blob/v1.2.3/CHANGELOG.md).
"""
# release: "" none, "draft" or "public"; fails: the next `release create` fails
GH = """#!/bin/sh
cd "$(dirname "$0")"
echo "$@" >> asked
case "$1 $2" in
    "release view")
        case $(cat release) in
            draft) echo "true https://github.com/example/lxa/releases/tag/untagged-1" ;;
            public) echo "false https://github.com/example/lxa/releases/tag/v1.2.3" ;;
            offline) echo "error connecting to api.github.com" >&2; exit 1 ;;
            *) echo "release not found" >&2; exit 1 ;;
        esac ;;
    "release create")
        if [ -e fails ]; then rm fails; echo "HTTP 502" >&2; exit 1; fi
        while [ "$1" != --notes-file ]; do shift; done
        cat "$2" > notes
        echo public > release ;;
    *) exit 9 ;;
esac
"""


@unittest.skipUnless(shutil.which("git") and shutil.which("bash"), "needs git and bash")
class ReleaseTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.dir = temp.name
        self.repo, self.origin, self.out, self.bin = (os.path.join(self.dir, d) for d in ("repo", "origin", "out", "bin"))
        for d in (self.repo, self.bin, os.path.join(self.dir, "home")):
            os.mkdir(d)
        self.env = hostenv.private(os.path.join(self.dir, "home"), GIT_CONFIG_NOSYSTEM="1", GIT_TERMINAL_PROMPT="0",
                                   PATH=self.bin + os.pathsep + os.environ["PATH"])
        for name in [k for k in self.env if k.startswith("GIT_") and k not in ("GIT_CONFIG_NOSYSTEM", "GIT_TERMINAL_PROMPT")]:
            del self.env[name]
        self.git("init", "-q", "--bare", "-b", "main", self.origin)
        self.git("init", "-q", "-b", "main", self.repo)
        for name, value in (("user.name", "x"), ("user.email", "x"), ("remote.origin.url", URL),
                            ("url.%s.insteadOf" % self.origin, URL)):       # git goes there, whatever the address says
            self.git("config", name, value)
        self.write("src/include/lxa_version.h", '#define LXA_VERSION_STRING  "1.2.3"\n')
        self.write("CHANGELOG.md", "# Changelog\n\n## Unreleased\n\n## 1.2.3\n\nSummary.\n\n- news\n\n## 1.2.2\n\n- old\n")
        self.write("README.md", "**Version 1.2.3**: fine.\n")
        self.write("doc/releases/1.2.3.md", NOTES)
        self.write("doc/a.png", "picture")
        os.mkdir(os.path.join(self.repo, "tools"))
        shutil.copy(os.path.join(ROOT, "tools", "release.sh"), os.path.join(self.repo, "tools"))
        self.write("run.sh", "#!/bin/sh\n", 0o755)
        self.write("gh", GH, 0o755, self.bin)
        self.gh("release", "")
        self.commit()

    # -- helpers

    def write(self, name, text, mode=0o644, where=None):
        path = os.path.join(where or self.repo, name)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w") as f:
            f.write(text)
        os.chmod(path, mode)

    def gh(self, name, text=None):
        path = os.path.join(self.bin, name)
        if text is not None:
            self.write(name, text, where=self.bin)
        if not os.path.exists(path):
            return ""
        with open(path) as f:
            return f.read()

    def git(self, *args, where=None):
        return subprocess.run(["git", *args], cwd=where or self.repo, env=self.env, check=True, text=True,
                              stdin=subprocess.DEVNULL, stdout=subprocess.PIPE).stdout.strip()

    def commit(self, push=True):
        self.git("add", "-A")
        self.git("commit", "-q", "-m", "change")
        if push:
            self.git("push", "-q", "origin", "main")

    def release(self, *args, answer="", **env):
        p = subprocess.run(["bash", os.path.join(self.repo, "tools", "release.sh"), *args], cwd=self.dir,
                           env={**self.env, **env}, input=answer, text=True, timeout=60,
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        return p.returncode, p.stdout

    def good(self, *args, **more):
        rc, out = self.release(*args, **more)
        self.assertEqual(rc, 0, out)
        return out

    def bad(self, text, *args, **more):
        rc, out = self.release(*args, **more)
        self.assertNotEqual(rc, 0, out)
        self.assertIn(text, out)
        return out

    def tags(self, where=None):
        return self.git("tag", where=where).split()

    def created(self):
        return [line for line in self.gh("asked").splitlines() if line.startswith("release create")]

    def assertUntouched(self):
        self.assertEqual((self.tags(), self.tags(self.origin), self.created()), ([], [], []))

    # -- check

    def test_ready(self):
        self.assertIn("lxa-1.2.3: ready", self.good("check"))
        self.write("CHANGELOG.md", "# Changelog\n\n## 1.2.3\n\n- news\n")       # no "Unreleased" at all
        self.commit()
        self.good("check")
        self.assertUntouched()

    def test_not_ready(self):
        def file(name, text):
            return lambda: self.write(name, text)

        def commit(name, text):
            def change():
                self.write(name, text)
                self.commit()
            return change

        def not_pushed():
            self.write("README.md", "**Version 1.2.3**: new.\n")
            self.commit(push=False)

        def no_notes():
            os.unlink(os.path.join(self.repo, "doc/releases/1.2.3.md"))
            self.commit()

        notes = "doc/releases/1.2.3.md"
        for change, text in (
                (file("README.md", "**Version 1.2.3**: changed.\n"), "not committed"),
                (file("new", "file"), "not committed"),
                (not_pushed, "is not origin's main"),
                (lambda: self.git("tag", "v1.2.3"), "exists here"),
                (lambda: self.git("push", "-q", "origin", "HEAD:refs/tags/v1.2.3"), "exists on GitHub"),
                (commit("CHANGELOG.md", "## Unreleased\n\n- more\n\n## 1.2.3\n\n- news\n"), '"Unreleased"'),
                (commit("CHANGELOG.md", "## 1.2.3\n\n## 1.2.2\n\n- old\n"), "no section"),
                (commit("CHANGELOG.md", "## 1.3.0\n\n- new\n\n## 1.2.3\n\n- news\n"), "newest version"),
                (commit("README.md", "**Version 1.2.2**: old.\n"), "Current Status"),
                (no_notes, "no release notes"),
                (commit(notes, "\n"), "is empty"),
                (commit(notes, NOTES + "TODO: more\n"), "placeholder"),
                (commit(notes, NOTES.replace("blob/v1.2.3", "blob/v1.2.2")), "of v1.2.2"),
                (commit(notes, NOTES.replace("a.png", "b.png")), "doc/b.png, which does not exist"),
                (commit("src/include/lxa_version.h", "nothing\n"), "no version")):
            with self.subTest(text):
                start = self.git("rev-parse", "HEAD")
                change()
                self.bad(text, "check")
                if "exists" not in text or "doc/b" in text:
                    self.bad(text, "publish", self.out, answer="yes\n")
                    self.assertUntouched()
                self.git("reset", "-q", "--hard", start)
                self.git("clean", "-qfd")
                self.git("push", "-q", "-f", "origin", "main")
                if self.tags():
                    self.git("tag", "-d", "v1.2.3")
                if self.tags(self.origin):
                    self.git("push", "-q", "origin", ":refs/tags/v1.2.3")
                self.good("check")

    def test_wrong_arguments(self):
        for args in ((), ("nosuch",), ("check", "x"), ("build",), ("build", "--dry-run"), ("publish",),
                     ("publish", "--dry-run"), ("publish", "x", "--dry-run"), ("publish", "--dryrun", "x")):
            with self.subTest(args):
                self.assertEqual(self.release(*args, answer="yes\n")[0], 2)
        self.assertUntouched()

    # -- build

    def test_the_archive(self):
        self.good("build", self.out)
        self.assertEqual(sorted(os.listdir(self.out)), ["lxa-1.2.3.tar.gz", "lxa-1.2.3.tar.gz.sha256"])
        path = os.path.join(self.out, "lxa-1.2.3.tar.gz")
        with open(path, "rb") as f:
            data = f.read()
        with open(path + ".sha256") as f:
            self.assertEqual(f.read().split(), [hashlib.sha256(data).hexdigest(), "lxa-1.2.3.tar.gz"])
        with tarfile.open(path) as tar:
            members = {m.name: m for m in tar.getmembers()}
        self.assertEqual({n for n, m in members.items() if m.isfile()},
                         {"lxa-1.2.3/" + n for n in self.git("ls-files").splitlines()})
        self.assertTrue(all(n == "lxa-1.2.3" or n.startswith("lxa-1.2.3/") for n in members))
        self.assertEqual(members["lxa-1.2.3/run.sh"].mode, 0o755)
        self.assertEqual(members["lxa-1.2.3/README.md"].mode, 0o644)

        # the same bytes whoever makes it, and whenever; what is not committed is not in it
        self.git("config", "tar.umask", "0077")
        self.git("config", "core.autocrlf", "true")
        self.write("attributes", "*.md export-ignore\n", where=self.dir)
        self.git("config", "core.attributesFile", os.path.join(self.dir, "attributes"))
        self.write("new", "file")
        again = os.path.join(self.dir, "again")
        self.assertIn("not in the archive", self.good("build", again, TZ="Asia/Tokyo", GZIP="-1"))
        with open(os.path.join(again, "lxa-1.2.3.tar.gz"), "rb") as f:
            self.assertEqual(f.read(), data)

    def test_no_archive_in_the_checkout(self):
        self.bad("outside", "build", os.path.join(self.repo, "out"))
        self.write(".gitignore", "build/\n")
        self.good("build", os.path.join(self.repo, "build"))

    # -- publish

    def test_a_dry_run_changes_nothing(self):
        out = self.good("publish", "--dry-run", self.out, answer="yes\n")
        order = [out.index(s) for s in ("+ git tag -a v1.2.3", "+ git push", "+ gh release create v1.2.3", "Nothing was")]
        self.assertEqual(order, sorted(order))
        self.assertUntouched()

    def test_only_yes_is_yes(self):
        for answer in ("", "\n", "y\n", "no\n", "YES\n", "yes please\n"):
            with self.subTest(answer):
                self.bad("nothing was published", "publish", self.out, answer=answer)
        self.assertUntouched()

    def test_publish(self):
        self.git("tag", "-a", "other", "-m", "not to be pushed")
        self.git("config", "push.followTags", "true")
        self.good("publish", self.out, answer="yes\n")
        self.assertEqual(self.tags(self.origin), ["v1.2.3"])
        self.assertEqual(self.git("cat-file", "-t", "v1.2.3", where=self.origin), "tag")
        self.assertEqual(self.git("rev-parse", "v1.2.3^{commit}", where=self.origin), self.git("rev-parse", "HEAD"))
        archive = os.path.join(os.path.realpath(self.out), "lxa-1.2.3.tar.gz")
        self.assertEqual(len(self.created()), 1)
        self.assertRegex(self.created()[0], r"^release create v1\.2\.3 --repo example/lxa --verify-tag --title lxa 1\.2\.3 "
                                            r"--notes-file \S+ %s %s\.sha256$" % (re.escape(archive), re.escape(archive)))
        self.assertEqual(self.gh("notes"), NOTES)
        self.bad("published already", "publish", self.out, answer="yes\n")
        self.assertEqual(len(self.created()), 1)

    def test_what_is_published_is_what_was_checked(self):
        """The notes change while the script waits for the answer."""
        p = subprocess.Popen(["bash", os.path.join(self.repo, "tools", "release.sh"), "publish", self.out], cwd=self.dir,
                             env=self.env, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        with p:
            out = b""
            while not out.endswith(b'Type "yes": '):
                more = p.stdout.read(1)
                self.assertTrue(more, out)
                out += more
            self.write("doc/releases/1.2.3.md", "Something else.\n")
            out += p.communicate(b"yes\n", timeout=60)[0]
        self.assertEqual(p.returncode, 0, out)
        self.assertEqual(self.gh("notes"), NOTES)

    def test_where_the_archive_goes(self):
        """A relative directory counts from where the user is, and none is made in the checkout."""
        self.good("build", "sub/dist")
        self.assertIn("lxa-1.2.3.tar.gz", os.listdir(os.path.join(self.dir, "sub", "dist")))
        for args in (("build",), ("publish",), ("publish", "--dry-run")):
            for place in ("repo/new/dist", os.path.join(self.repo, "new"), "nosuch/../repo/new"):
                with self.subTest((args, place)):
                    rc, out = self.release(*args, place, answer="yes\n")
                    self.assertNotEqual(rc, 0, out)
                    self.assertEqual(self.git("status", "--porcelain"), "")
                    self.assertFalse(os.path.exists(os.path.join(self.repo, "new")))
                    self.assertFalse(os.path.exists(os.path.join(self.dir, "nosuch")))
        self.assertUntouched()

    def test_new_files_count_whatever_git_is_set_to(self):
        self.git("config", "status.showUntrackedFiles", "no")
        self.write("new", "file")
        self.bad("not committed", "check")
        self.assertIn("not in the archive", self.good("build", self.out))

    def test_another_address_to_push_to(self):
        elsewhere = os.path.join(self.dir, "elsewhere")
        self.git("init", "-q", "--bare", elsewhere)
        for address in (elsewhere, "https://github.com/somebody/lxa.git"):
            with self.subTest(address):
                self.git("config", "remote.origin.pushurl", address)
                self.bad("pushes to", "publish", self.out, answer="yes\n")
        self.git("config", "remote.origin.pushurl", URL)
        self.git("config", "--add", "remote.origin.pushurl", elsewhere)     # to both
        self.bad("pushes to", "publish", self.out, answer="yes\n")
        self.assertUntouched()
        self.assertEqual(self.tags(elsewhere), [])
        self.git("config", "--unset-all", "remote.origin.pushurl")
        self.good("publish", "--dry-run", self.out)

    def test_without_an_origin(self):
        self.git("remote", "remove", "origin")
        self.bad("no remote \"origin\"", "publish", self.out, answer="yes\n")

    def test_a_tag_without_a_text(self):
        """on the right commit, made by hand"""
        self.git("tag", "v1.2.3")
        self.assertNotIn("another commit", self.bad("has no text", "publish", self.out, answer="yes\n"))
        self.git("push", "-q", "origin", "v1.2.3")
        self.git("tag", "-d", "v1.2.3")
        self.assertNotIn("another commit", self.bad("on GitHub has no text", "publish", self.out, answer="yes\n"))
        self.assertEqual(self.created(), [])

    def test_after_a_push_that_failed(self):
        self.write("hooks/pre-receive", "#!/bin/sh\nexit 1\n", 0o755, self.origin)
        self.bad("the tag was not pushed", "publish", self.out, answer="yes\n")
        self.assertEqual((self.tags(), self.tags(self.origin), self.created()), (["v1.2.3"], [], []))
        os.unlink(os.path.join(self.origin, "hooks", "pre-receive"))
        self.assertIn("exists here, will be pushed", self.good("publish", self.out, answer="yes\n"))
        self.assertEqual((self.tags(self.origin), len(self.created())), (["v1.2.3"], 1))

    def test_after_a_release_that_failed(self):
        self.gh("fails", "")
        self.bad("the release is not", "publish", self.out, answer="yes\n")
        self.assertEqual(self.tags(self.origin), ["v1.2.3"])
        first = self.git("rev-parse", "v1.2.3")
        # main goes on meanwhile; the release is still that of the tag
        self.write("README.md", "**Version 1.2.3**: later.\n")
        self.commit()
        self.bad("another commit", "publish", self.out, answer="yes\n")
        self.git("checkout", "-q", "v1.2.3")
        self.assertIn("on GitHub already", self.good("publish", self.out, answer="yes\n"))
        self.assertEqual((self.git("rev-parse", "v1.2.3", where=self.origin), len(self.created())), (first, 2))

    def test_what_it_does_not_understand(self):
        for state, text in (("draft", "gh release delete v1.2.3"), ("public", "published already"),
                            ("offline", "does not tell")):
            with self.subTest(state):
                self.gh("release", state)
                self.bad(text, "publish", self.out, answer="yes\n")
                self.assertUntouched()
        self.gh("release", "")
        self.git("config", "remote.origin.url", self.origin)
        self.bad("not on GitHub", "publish", self.out, answer="yes\n")
        self.assertUntouched()


class NamesTest(unittest.TestCase):
    @unittest.skipUnless(os.path.lexists(os.path.join(ROOT, ".git")) and shutil.which("git"), "no repository")
    def test_windows_can_check_out_every_name(self):
        names = subprocess.run(["git", "ls-files", "-z"], cwd=ROOT, check=True, stdout=subprocess.PIPE).stdout.split(b"\0")
        self.assertGreater(len(names), 1000)
        self.assertEqual([n for n in names if re.search(rb'[<>:"|?*\\]', n)], [])


if __name__ == "__main__":
    unittest.main()
