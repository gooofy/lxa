"""What a window of NewShell or NewCLI shows first.  The texts are AmigaOS 3.1's
(Task S12d; seen on the reference), but for the process numbers."""
import json
import os
import sys
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))

from rdd.pylxa import Lxa  # noqa: E402


def shown(command, args):
    """The text that the new window shows, without line ends."""
    with tempfile.TemporaryDirectory() as d, Lxa() as lxa:
        lxa.text_start()
        lxa.run(command, args)
        lxa.frames(100)
        lxa.text_stop()
        path = os.path.join(d, "text.jsonl")
        lxa.text_dump(path)
        with open(path) as f:
            return "".join(json.loads(line)["text"] for line in f)


class NewShell(unittest.TestCase):
    def test_banner_and_prompt(self):
        for command in ("C:NewShell", "C:NewCLI"):
            with self.subTest(command):
                self.assertRegex(shown(command, "CON:0/20/600/100/Here"),
                                 r"New Shell process (\d+)\1\.\S.*> ")

    def test_a_file_of_commands(self):
        """It runs instead of S:Shell-Startup, so the prompt has no directory."""
        self.assertRegex(shown("C:NewShell", "CON:0/20/600/100/Here FROM S:Startup-Sequence"),
                         r"New Shell process (\d+)Welcome to lxa.*Linux\1> ")

    def test_no_such_file(self):
        self.assertRegex(shown("C:NewShell", "CON:0/20/600/100/Here FROM T:none"),
                         r"Cannot open FROM file T:noneNew Shell process (\d+)\1> ")

    def test_the_longest_name(self):
        """3.1 takes 255 characters; with more there is no window and no shell."""
        name = "T:" + "n" * 254
        self.assertRegex(shown("C:NewShell", "CON:0/20/600/100/Here FROM " + name[:-1]),
                         r"Cannot open FROM file T:n+New Shell process (\d+)\1> ")
        for command in ("C:NewShell", "C:NewCLI"):
            with self.subTest(command), Lxa() as lxa:
                lxa.run(command, "CON:0/20/600/100/Here FROM " + name)
                lxa.frames(100)
                self.assertEqual((lxa.running(), lxa.exit_code()), (0, 10))
                self.assertEqual(lxa.output(), name + ": argument line invalid or too long\nNewShell failed\n")


if __name__ == "__main__":
    unittest.main()
