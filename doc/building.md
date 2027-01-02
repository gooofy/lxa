# Building lxa

lxa has two parts: the program for the host (C, linked with SDL2), and the Amiga side, that is the ROM, the libraries, the commands and the test programs, which a cross-compiler for the 68000 family makes. Both are built together.

Tried with Fedora 44 on x86-64. The names of the Debian and Ubuntu packages were looked up in Debian 13; nobody has reported a build there yet. macOS: see the end.

## 1. What you need

| | Debian, Ubuntu | Fedora |
|---|---|---|
| C and C++ compiler, make, CMake 3.16 or later | `gcc g++ make cmake` | `gcc gcc-c++ make cmake` |
| pkg-config, Python 3 (its standard library is enough) | `pkg-config python3` | `pkgconf-pkg-config python3` |
| SDL2, libpng | `libsdl2-dev libpng-dev` | `SDL2-devel libpng-devel` |
| recommended, not required: header files of X11, XCB and Wayland | `libx11-dev libxcb1-dev libxcb-xfixes0-dev libwayland-dev` | `libX11-devel libxcb-devel wayland-devel` |
| for the tests: Google Test, PyYAML | `libgtest-dev python3-yaml` | `gtest-devel python3-pyyaml` |
| the Amiga cross-compiler | see below | see below |

In one line:

```bash
# Debian, Ubuntu
sudo apt install gcc g++ make cmake pkg-config python3 libsdl2-dev libpng-dev \
    libx11-dev libxcb1-dev libxcb-xfixes0-dev libwayland-dev libgtest-dev python3-yaml

# Fedora
sudo dnf install gcc gcc-c++ make cmake pkgconf-pkg-config python3 SDL2-devel libpng-devel \
    libX11-devel libxcb-devel wayland-devel gtest-devel python3-pyyaml
```

lxa builds without the headers of X11, XCB and Wayland, too, but then Amiga programs do not see what Linux programs have put into the clipboard, and they stand still while the desktop is too busy to take a picture. Without Wayland's, SDL puts the text of Amiga programs into the clipboard there, and because of a fault in SDL 3 the next paste can then give a few bytes of lxa's memory when a Linux program has copied just before. `cmake` says so (`HAVE_XCB: no`). The libraries themselves are loaded when lxa runs. Without Google Test only the small unit tests are built.

### The Amiga cross-compiler

m68k-amigaos-gcc comes from <https://codeberg.org/bebbo/amiga-gcc>. Its README lists the packages that it needs itself. It installs into `/opt/amiga` while it builds, so that directory has to be yours:

```bash
sudo mkdir -p /opt/amiga && sudo chown "$USER" /opt/amiga
git clone https://codeberg.org/bebbo/amiga-gcc
cd amiga-gcc
make update
make all NDK=3.2 -j"$(nproc)"
```

lxa is developed with gcc 6.5.0b of this package and the header files of NDK 3.2. This takes a while. To see whether all is there:

```bash
/opt/amiga/bin/m68k-amigaos-gcc --version
ls /opt/amiga/m68k-amigaos/ndk-include        # clib devices dos exec ...
```

If it is in another directory, set `M68K_PREFIX` to that directory (`M68K_PREFIX=/other/amiga ./build.sh`), or have its `bin` in your `PATH`.

## 2. Build and install

From a release (`lxa-<version>.tar.gz`) or a git checkout; git is not needed for the build.

```bash
tar xzf lxa-0.17.0.tar.gz && cd lxa-0.17.0
INSTALL_PREFIX="$HOME/.local" ./build.sh install
```

`build.sh` deletes the directory `build` and builds everything anew there, on all processors. Without `install` it only builds, and `make -C build install` installs later. Without `INSTALL_PREFIX` the place is `usr` in the source directory.

Then, if `~/.local/bin` is in your `PATH`:

```bash
lxa --version
lxa                                     # the Amiga shell; "endcli" ends it
lxa Dir SYS:                            # a command
lxa NewShell                            # the Amiga shell in a window
```

The first start makes `~/.lxa` with the system files; later versions bring them up to date there. What is installed below the prefix:

| | |
|---|---|
| `bin/lxa` | the program |
| `share/lxa/lxa.rom`, `lxa.rom.map` | the ROM and the names of its functions; lxa needs both |
| `share/lxa/System/` | `C`, `Libs`, `Devs` and the other drawers of `SYS:` |
| `share/lxa/config.ini` | the settings of a new `~/.lxa` |
| `share/lxa/THIRD-PARTY.md`, `LICENSE`, `COPYING-LIB` | licenses |
| `lib/liblxa.a`, `include/lxa_api.h` | for programs that drive lxa, such as the tests |

The directory of the sources is not needed after that, and the whole installation can be moved to another place: lxa looks for its files from where the program is. None of the files contains a path of the computer on which it was built.

Several lxa can be installed side by side; each uses its own files. The files that `~/.lxa` gets come from the first of these places that has them (`System` in it):

1. the directory that `LXA_DATA_DIR` names
2. `../share/lxa` beside the program, whatever link it was started through
3. `target/sys` and `target/rom` of the build directory, for a program that is not installed
4. `/usr/local/share/lxa`
5. `/usr/share/lxa`

The ROM comes from the first of the places 1 to 3 that has one, also when `System` is missing there. Without one there, it comes from the place that the other files come from, then from 4 and 5, then from `$LXA_PREFIX` and `~/.lxa`, never from the current directory. A `lxa.rom` without `lxa.rom.map` beside it does not count; if `lxa.rom` is a link, the map can also be beside the file that it leads to, as `<file>.map`. `-r` and `rom_path` in `config.ini` go before all of them.

A program that is linked with liblxa names its ROM itself, and "beside the program" means beside that program (for Python, beside `python3`): set `LXA_DATA_DIR` to the `share/lxa` of the lxa that it belongs to, or an older one in `/usr` may fill its `~/.lxa`.

All lxa of a user share one `~/.lxa`, where each start replaces the files that are older or of another size; for two versions side by side, `LXA_PREFIX` gives each a directory of its own.

### Over an older version

`make install` replaces files and removes none, and neither does the first start of a new version in `~/.lxa`. Version 0.16.0 and older installed files that lxa has no longer. They stay in `share/lxa/System` below the prefix and in `~/.lxa/System`, and go on working:

- `Libs/req.library`, `Libs/reqtools.library`, `Libs/powerpacker.library` and `Libs/bgui.library`
- `Libs/gadgets/bgui_bar.gadget`, `bgui_layoutgroup.gadget`, `bgui_palette.gadget`, `bgui_popbutton.gadget` and `bgui_treeview.gadget`
- the drawer `Samples`

Delete them in both places if you want what a new installation has, first below the prefix (`<prefix>/share/lxa/System`), then in `~/.lxa/System`: each start of lxa copies what `~/.lxa` lacks from there, so in the other order they come back. A program that needs one of the libraries then has to get it, see [Libraries that AmigaOS does not have](configuration.md#libraries-that-amigaos-does-not-have). In a source tree in which 0.16.0 or older was built, `share/lxa/System/Libs/bgui.library` is left over; it is not installed any more, but a test fails until it is deleted.

## 3. CMake by hand

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr/local
make -C build -j"$(nproc)"
sudo make -C build install
```

| Option | |
|---|---|
| `-DCMAKE_INSTALL_PREFIX=<dir>` | where to install (default `/usr/local`) |
| `-DM68K_PREFIX=<dir>` | the cross-compiler, if it is not found |
| `-DBUILD_TEST_DRIVERS=OFF`, `-DBUILD_UNIT_TESTS=OFF` | without the tests |
| `-DLXA_COVERAGE=ON` | count which lines the tests reach, see [testing.md](testing.md) |
| `-DLXA_ROM_OS_SOURCES="a.c;b.c"` | ROM sources to compile for size, if another version of the cross-compiler makes the ROM larger than 512 KB |

Targets: `lxa` (the program), `lxa.rom` (the ROM), `all`. `make -C build VERBOSE=1` shows the commands. The compilers' flags are in `src/lxa/CMakeLists.txt`, `src/rom/CMakeLists.txt` and `sys/CMakeLists.txt`.

After a change `make -C build -j"$(nproc)"` builds what depends on it. What comes out:

```
build/host/bin/lxa          the program; it finds the two below without installing
build/target/rom/lxa.rom    the ROM
build/target/sys/           C, Libs, Devs, System, ...
build/target/samples/       the test programs for the Amiga; they are not installed
```

**With a debugger**: the program knows its source files by names like `src/lxa/vfs.c`, without the directory in front. gdb finds them when it is started in the source directory; from elsewhere tell it with `directory <source directory>` (in an IDE: map `src` to that directory). With `-DLXA_COVERAGE=ON` the names are complete.

## 4. Tests

```bash
ctest --test-dir build --output-on-failure --timeout 180 -j16
```

Tests of applications that are not installed are skipped, and so are those that need AmigaOS 3.1 itself or captures that are not in the repository. See [testing.md](testing.md).

## Problems

- **"m68k-amigaos-gcc not found. ROM and system commands will not be built."**: only a warning, but without them lxa does not start. See `M68K_PREFIX` above.
- **"SDL2 or pkg-config not found"**: the packages above are missing.
- **"cannot find -lnix20", or Amiga header files are missing**: the cross-compiler is not complete; run its `make all` again and look for its first error.
- **"no system files found"** when lxa starts: it was not installed, or only the program was copied. Set `LXA_DATA_DIR` to the directory `share/lxa`.

## macOS

The host side was ported to macOS (arm64, Clang). `build.sh` finds Homebrew's `sdl2` and `libpng`. That build has not been tried with the changes made since the port was merged on 2026-11-30.
