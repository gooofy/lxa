# Where lxa is going

**Your Amiga programs, on the computer you already have.**

lxa runs programs written for AmigaOS as WINE runs those for Windows: no ROM files, no Workbench to set up, no virtual machine. A program starts in seconds,
and its files are in normal directories. Today that computer has to run Linux.

This page says for whom lxa is, what comes next, and what we leave out. The details are in the [roadmap](../roadmap.md).

## For whom
1. **People who write Amiga software**, and we are among them: FreeAction (free GUI classes) and AQB (a BASIC compiler with an editor) are made with lxa.
   What is missing for them is missing for us.
2. **AI agents**, which work for everybody else. Somebody asks an agent to write an Amiga program, or to set up an old one, and the agent looks for a tool that
   it can install, operate and trust without help. What makes lxa good for an agent makes it good for a developer.
3. **People who miss their old programs.** They need an installer and a window to click in, most of them on Windows. Their turn comes when the first two are served.

Games that drive the hardware directly are not for lxa. Emulators such as FS-UAE, WinUAE and Amiberry run them well.

## What an agent needs
*To write a program:*
1. lxa installed with one command: no administrator, no display, no cross-compiler to build lxa itself.
2. Its program operated from the command line: start it, click, type, take a picture, list windows and gadgets as text.
3. Crashes that name the source line and the reason, not a Guru number.
4. Hidden mistakes reported: memory not freed, libraries and windows left open, invalid pointers, memory used before it is set or after it is freed.
5. A result to trust: what works on lxa works on an Amiga. That is why lxa is tested against a real AmigaOS 3.1.

*To set up a program for somebody ("I would like to play with this again"):*

6. To find lxa, and to see in the first lines what it does and that it works.
7. To ask lxa what is known about a program: does it run, how well, what does it need? "No" is a useful answer, too.
8. To get a program out of what it comes in: `.lha` archives, disk images, sets of several disks with an installer.
9. To see that it worked, and to leave something behind that the person can start with a click.
10. To limit an unknown program to the directories it needs. Today every program can reach the user's home directory.

Whether somebody may use a program is for them to check. lxa links to free programs only.

## Milestones
**1. lxa for developers and agents.** A ready-made download for Linux; points 1 to 4; one page that leads from nothing to a first window.
A strict mode finds what otherwise shows up only on a real Amiga: it fills new and freed memory with garbage, watches the edges of memory blocks and the stack, and
stops at odd addresses as a 68000 does.
*Done when* an agent that knows only our public pages writes a small program with a window, finds a mistake that we hid in another one, and proves both.

**2. FreeAction, made with it.** Then AQB. What gets in our way is repaired first. Debugging in VS Code belongs here.

**3. Old programs in a few steps.** Points 6 to 10, then a start window on top of the same commands. Linux first, then the Raspberry Pi.
*Done when* an agent sets up a program from disk images, and a person does the same with the mouse only.

**4. Windows**, then macOS.

## Rules
- **Compatible before fast, fast before new.** A JIT comes when programs need it.
- **Open source**, clean sources, MIT. Beyond AmigaOS 3.1, AROS comes first.
- **Selective.** We watch other projects and learn from them. A new idea goes to the list below unless a milestone needs it.

## Not now
A system that boots by itself, a ROM for emulators, native x86 or ARM programs, programs for AmigaOS 4 and MorphOS (they need a PowerPC), a web browser.
Good ideas, and others work on several of them.
