# Programs kept within their directories: design
Status: approved by the user, 2027-01-02. Plan: `doc/plans/2027-01-02-limits.md`.

## Why
People and AI agents start Amiga programs that nobody has checked: just written, or found on an old disk. Today such a program can read and change
everything in the user's home directory; `HOME:` is always there, and links lead out of every directory. Decided by the user, 2027-01-02: this comes first, and the
limits are on by default.

## What a program reaches
| Directory | Access |
|---|---|
| its own (`PROGDIR:`), also the parent when it lies in a `C` or `bin` drawer | read and write |
| the one it was started in (`CWD:`) | read and write |
| `SYS:` (`~/.lxa/System`), `T:`, `RAM:` | read and write |
| what the user names: drives and assigns in `config.ini`, `--assign`, `--allow` | read and write |
| `--allow-read` | read |
| all else, `HOME:`, `config.ini` and lxa's log too | nothing |

- **Never by itself**: the home directory, `/`, and directories above the home directory. Who starts lxa there gets a line that says so, and the program starts in
  its own directory. `--allow .` allows it.
- **Links**: where a link leads counts, not where it is.
- **The user's own words count.** What `config.ini` or the command line names is allowed without another question; existing setups keep working but for `HOME:`.

## What the user sees
```
lxa: Typeface wanted to read /home/anna/Fonts, which it may not.
     To allow it: lxa --allow-read /home/anna/Fonts ...   (always: [access] in ~/.lxa/config.ini)
```
Once for each directory, on stderr and in the log. The program gets the error that AmigaOS gives for a protected file. Other names:
`LXA_ALLOW`, `LXA_ALLOW_READ` (Makefiles), `[access] allow = ...`, `allow_read = ...`, and `--no-limits` / `limits = false` for everything as today.

## Approaches
- **Two walls (recommended)**: lxa checks each path itself, which gives good messages and works everywhere; and before the program starts, lxa gives up its own rights
  with Landlock, a part of the Linux kernel that needs no administrator. If a program finds a mistake in lxa, the kernel still says no.
- lxa's own check only: simpler, but one mistake in it and there is no limit.
- A container or bubblewrap around lxa: strong, but another program to install, and not allowed everywhere. Who wants it can still do that.

## How
1. One place in `vfs.c` decides for every path after links are followed. All host calls that open, create, rename, delete or list go through it; a test finds any that do not.
2. Landlock is set up before SDL starts, because SDL starts threads and a thread from before would stay free. Allowed: the table above, and to read only what
   lxa itself needs (system libraries, graphics drivers, cursors, its own files). Starting Linux programs and the network are forbidden; lxa needs neither.
3. A kernel without Landlock, or macOS: the first wall alone, and lxa says so once.
4. lxa's own files in `SYS:` (commands, libraries) are compared with the installation at each start and put back when a program has changed them, as viruses did.
   The changed file goes to `~/.lxa/replaced`.
5. The clipboard stays on; `--no-clipboard` is there.

## Tests
- A program of ours that tries to get out: absolute and relative paths, links (also made while it runs), renames, `HOME:`, assigns, device names, `config.ini`. Each try fails.
- The same with lxa's own check switched off, so that the kernel's wall is tested alone.
- Every program of the gallery runs as before. Shell, Makefile use, saving, and several lxa at once as before. Starting lxa takes at most a few milliseconds longer.
- Windows, sound and clipboard on X11 and Wayland with the limits on.

## Known limits
- A program can still change or delete everything in the directory it was started in. In a project directory that includes scripts that the user starts later, and `.git`.
- It can use up memory, disk space and processor time.
- It can add files to `SYS:`, which later programs see (this is how libraries get installed). A `SYS:` of one's own for each program belongs to milestone 3.
- It can read what is in the clipboard.

## To be measured first
- Which directories SDL and the graphics drivers read, on several systems; older kernels (Debian 12, Ubuntu 22.04, Raspberry Pi OS) and what they offer.
- Programs in the collection that need a directory beside their own.
