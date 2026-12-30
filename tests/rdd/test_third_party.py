"""What lxa has of others is named, with its terms, in its notices
(share/lxa/THIRD-PARTY.md), and it ships no third-party library."""

import os
import re
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SHARE = os.path.join(ROOT, "share", "lxa")


def read(*path):
    with open(os.path.join(*path), encoding="utf-8") as f:
        return f.read()


class ThirdParty(unittest.TestCase):
    def test_no_library_of_others_is_shipped(self):
        """A program brings the third-party libraries that it needs, or the user
        puts them into LIBS:; lxa's own are made by the build."""
        kinds = (".library", ".gadget", ".device", ".class", ".datatype")
        found = [os.path.join(top, name) for top, _dirs, files in os.walk(os.path.join(SHARE, "System"))
                 for name in files if name.lower().endswith(kinds)]
        self.assertEqual(found, [], "a build of lxa 0.16.0 or older leaves bgui.library there: delete it")

    def test_the_licence_texts_are_installed(self):
        """The notices send the reader of an installation to no source file."""
        installed = read(ROOT, "CMakeLists.txt")
        for name in re.findall(r"`([A-Z-]+)`\s+beside\s+this\s+file", read(SHARE, "THIRD-PARTY.md")):
            self.assertRegex(installed, r"install\(FILES[^)]*/%s\b[^)]*DESTINATION share/lxa\)" % name)
        notices = read(SHARE, "THIRD-PARTY.md")
        for path, start in (("src/lxa/m68k.h", "Permission is hereby granted, free"),
                            ("src/lxa/m68kfpu.c", "Redistribution and use in source and binary forms"),
                            ("src/lxa/m68kmmu.h", "Redistribution and use in source and binary forms"),
                            ("src/lxa/softfloat3/COPYING.txt", "The Regents of the")):
            self.assertIn(start, read(ROOT, path))
            self.assertIn(start, notices)
        for part in ("Copyright (c) 2007 mocom software GmbH & Co KG", "notice is included verbatim in any distributions",
                     "provided this message remains intact", "fixed SWAP define and tested on 386"):
            self.assertIn(part, notices)        # of the cross-compiler's libraries

    def test_the_files_from_mame_name_their_license_and_holders(self):
        notices = read(SHARE, "THIRD-PARTY.md")
        for name, holders in (("m68kfpu.c", "Karl Stenerud, R. Belmont"),
                              ("m68kmmu.h", "R. Belmont, Hans Ostermeyer, Sven Schnelle")):
            head = read(ROOT, "src", "lxa", name)[:300]
            self.assertIn("license:BSD-3-Clause", head)
            self.assertIn("copyright-holders:" + holders, head)
            self.assertIn(holders, notices)

    def test_no_file_of_regina_is_under_the_gpl(self):
        """The Library GPL is what COPYING-LIB says; Bison's parser has an exception."""
        regina = os.path.join(ROOT, "src", "regina")
        gpl = []
        for name in sorted(os.listdir(regina)):
            if name.endswith((".c", ".h")):
                with open(os.path.join(regina, name), encoding="latin-1") as f:
                    text = " ".join(f.read().replace("*", " ").split())
                if re.search(r"GNU General Public License", text) and "special exception" not in text:
                    gpl.append(name)
        self.assertEqual(gpl, [])

    def test_the_readme_names_the_notices(self):
        self.assertIn("share/lxa/THIRD-PARTY.md", read(ROOT, "README.md"))


if __name__ == "__main__":
    unittest.main()
