"""The third-party files lxa ships are those its notices name
(share/lxa/THIRD-PARTY.md): their terms ask for unmodified files."""

import hashlib
import os
import re
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SHARE = os.path.join(ROOT, "share", "lxa")
LIBS = os.path.join(SHARE, "System", "Libs")
BUILT = {"bgui.library"}        # by the build, from src/bgui; not in the repository


def read(*path):
    with open(os.path.join(*path), encoding="utf-8") as f:
        return f.read()


class ThirdParty(unittest.TestCase):
    def test_every_shipped_library_is_listed_and_unmodified(self):
        listed = dict(re.findall(r"^\| `([^`]+)` \|[^|]*\| `([0-9a-f]{64})` \|$", read(SHARE, "THIRD-PARTY.md"), re.M))
        shipped = {}
        for top, _dirs, files in os.walk(LIBS):
            for name in files:
                path = os.path.join(top, name)
                with open(path, "rb") as f:
                    shipped[os.path.relpath(path, LIBS)] = hashlib.sha256(f.read()).hexdigest()
        self.assertEqual({n: s for n, s in shipped.items() if n not in BUILT}, listed)

    def test_the_licence_texts_are_installed(self):
        """The notices send the reader of an installation to no source file."""
        installed = read(ROOT, "CMakeLists.txt")
        for name in re.findall(r"`([A-Z-]+)`\s+beside\s+this\s+file", read(SHARE, "THIRD-PARTY.md")):
            self.assertRegex(installed, r"install\(FILES[^)]*/%s\b[^)]*DESTINATION share/lxa\)" % name)
        notices = read(SHARE, "THIRD-PARTY.md")
        for path, start in (("src/lxa/m68k.h", "Permission is hereby granted, free"),
                            ("src/lxa/m68kfpu.c", "Redistribution and use in source and binary forms"),
                            ("src/lxa/m68kmmu.h", "Redistribution and use in source and binary forms"),
                            ("src/lxa/softfloat3/COPYING.txt", "The Regents of the"),
                            ("src/bgui/LICENSE", "Permission to use and copy")):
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

    def test_arp_library_is_not_shipped(self):
        """lxa had a version made without the authors' permission."""
        self.assertFalse([n for n in os.listdir(LIBS) if n.lower() == "arp.library"])

    def test_the_readme_names_the_notices_and_copyrights(self):
        text = read(ROOT, "README.md")
        for part in ("share/lxa/THIRD-PARTY.md", "powerpacker.library is Copyright (c) Nico François",
                     "ReqTools is Copyright (c) Nico François and Magnus Holmgren",
                     "Req.library is Copyright (c) 1989, 1990 by C.W. Fox and Bruce Dawson"):
            self.assertIn(part, text)


if __name__ == "__main__":
    unittest.main()
