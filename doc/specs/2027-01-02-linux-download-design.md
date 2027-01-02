# A Linux download in one file (Phase 293): design
Status: parked by the user, 2027-01-02: first the question for whom lxa is, and what those people need.

## Why
Who wants to try lxa today needs an Amiga cross-compiler and an hour. With one file to download and start, people can try it, and only then does it
make sense to tell many of them about it.

## Goals
- One file, `lxa-<version>-x86_64.AppImage`, on the release page beside the source archive, with its checksum. No installation, no other packages.
- It runs on the desktops of Debian 12 and 13, Ubuntu 22.04 and 24.04 and Fedora as they are freshly installed.
- A double click opens an Amiga Shell in a window. In a terminal the file is the same as `lxa`: `./lxa-<version>-x86_64.AppImage MyProgram`.

## Approaches
- **AppImage (chosen by the user, 2027-01-02)**: one file, nothing to install, old versions can stay beside new ones. It does not update itself.
- Flatpak: updates and a menu entry, but the sandbox stands between lxa and the user's files, and lxa is about those.
- Packages for each distribution: the best fit for each, several times the work, and each new version of a distribution needs a new one.

## How
1. **Where it is built.** ROM and `SYS:` are made here, as always. The Linux part is compiled in a container with AlmaLinux 9 (glibc 2.34, maintained until
   2032), because a program built on Fedora 44 needs glibc 2.43 and starts nowhere else. One command, `tools/appimage.sh`, makes the file from a source
   archive; `tools/release.sh` publishes it with the archive.
2. **What is in it.** lxa, its ROM, `SYS:`, the license texts, and SDL2, libpng and zlib. SDL2 is compiled there from a fixed release and loads X11, Wayland
   and the sound system of the computer when it starts. glibc and the graphics drivers are the computer's. Every downloaded part has a fixed version and checksum.
3. **The double click.** Without a program and without a terminal, the file starts `NewShell`. `echo dir | lxa...` goes on working as now. If lxa cannot start,
   a window says why, because nobody sees a message on a terminal then.
4. **Old and new lxa in turn.** All lxa of a user share `~/.lxa/System`, and today a start replaces only files that are older or of another size, so that two
   versions leave a mixture. New: `~/.lxa` notes which version its system files are from. A start of another version puts all of its own there, older ones, too,
   and says so in one line. Files that the user added stay; changed ones go to `~/.lxa/replaced`, as now. If a lxa of another version is running at that
   moment, the second one does not start and says why.
5. **Page for users.** README and a page "Install": download, allow it to run, double click, first program; what to do on a system without FUSE.

## Known limits
- A browser saves the file without the right to run. The user has to allow that once (file manager: Properties, "Executable as program"). AppImage cannot avoid it.
- Only PCs with a 64-bit x86 processor at first. A file for the Raspberry Pi is the same work on another machine, later.

## Tests
- Automatic, for each release: in containers of all the systems named above, on an X server without a screen: start a program, open the Shell window, compare
  a picture, read and write a file, start in a directory with spaces. No library but the computer's own may be missing.
- Once by hand before the first release, in virtual machines with the standard desktops of Debian, Ubuntu and Fedora: download, allow, double click, sound,
  clipboard. Their disk images are about 15 GB to download.
- The change of versions (4): tests with two versions in turn and at the same time.

## Before the first release
- Phase 290: the first copper list, 192 bytes that are 3.1's. Replace it by an own one if programs allow that, or decide that it may stay.

## Not part of it
The start window with a list of programs; macOS and Windows; builds on GitHub; updates by itself; a menu entry. They follow in this order after it.

## To be measured first
- Whether a double click works in the file managers of GNOME, KDE and Xfce, and what each asks.
- Whether the three systems have what AppImage needs to mount itself (`fusermount3`); otherwise the file has to unpack itself and start from there.
