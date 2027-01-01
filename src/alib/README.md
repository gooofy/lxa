# alib - functions of amiga.lib

The functions that a C program for AmigaOS expects from Commodore's link library
`amiga.lib` (`<clib/alib_protos.h>`), written for lxa and under its MIT License.
They replace the cross-compiler's `libamiga.a`, a file whose terms nobody knows
([THIRD-PARTY.md](../../share/lxa/THIRD-PARTY.md)).

They need nothing of lxa: no header, no flag, no emulator. Any program for
AmigaOS can use them.

## In another program

Take the files you need and compile them with your own, or make an archive:

```sh
m68k-amigaos-gcc -O2 -c *.c *.s && m68k-amigaos-ar rcs libalib.a *.o
m68k-amigaos-gcc -mcrt=nix20 -o program program.c -nodefaultlibs \
    -Wl,--start-group -lnix20 -lnixmain -lnix -lstubs libalib.a -lgcc -Wl,--end-group
```

`-nodefaultlibs` is what keeps `libamiga.a` out: m68k-amigaos-gcc adds
`-lamiga` to every program by itself (`m68k-amigaos-gcc -dumpspecs`, `*lib:`), so
the other libraries have to be named. Without it your own objects still come first
and `libamiga.a` supplies only what is missing.

- All functions take their arguments on the stack (the C convention of GCC) and
  keep D2-D7 and A2-A6. They compile for the 68000 and later, with any `-O`.
- They use the library bases of the program, which opens the libraries:
  `SysBase` always, `CxBase` for `HotKey()` and `InvertString()`, `IconBase` for
  the tool types, `DOSBase` for `ArgArrayInit()` and `ArgInt()`, `GfxBase` for
  `waitbeam()`. With libnix a base that the program does not define is opened at
  its start (`-lstubs`).
- Kickstart 2.0 (V37) is enough; the memory pools work without exec's (V39).

| File | Functions |
|---|---|
| `newlist.c` | `NewList` |
| `ports.c` | `CreatePort`, `DeletePort` |
| `iorequests.c`, `beginio.s` | `CreateExtIO`, `DeleteExtIO`, `CreateStdIO`, `DeleteStdIO`, `BeginIO` |
| `tasks.c` | `CreateTask`, `DeleteTask` |
| `pools.c` | `LibCreatePool`, `LibDeletePool`, `LibAllocPooled`, `LibFreePooled` |
| `hooks.s` | `CallHook`, `CallHookA`, `HookEntry` |
| `methods.s` | `DoMethod`, `DoSuperMethod`, `CoerceMethod`, each also with `A`, `SetSuperAttrs` |
| `hotkey.c`, `invertstring.c` | `HotKey`, `InvertString`, `FreeIEvents` |
| `argarray.c`, `argstring.c`, `argint.c` | `ArgArrayInit`, `ArgArrayDone`, `ArgString`, `ArgInt` |
| `timer.c` | `TimeDelay`, `DoTimer` |
| `random.c` | `FastRand`, `RangeRand`, `RangeSeed` |
| `tof.c`, `tofserver.s`, `waitbeam.c` | `AddTOF`, `RemTOF`, `waitbeam` |

`CxFilter()`, `CxSender()` and the others like them are macros in
`<libraries/commodities.h>`. Left out, because no program of lxa uses them: the
number conversions of 1.x (`afp`, `arnd`, `dbf`, `fpa`, `fpbcd`), `ACrypt()`, and
ARexx's `CheckRexxMsg()`, `GetRexxVar()` and `SetRexxVar()`. Not here either,
and not in `<clib/alib_protos.h>`: `AsmCreatePool()`, `AsmDeletePool()`,
`AsmAllocPooled()` and `AsmFreePooled()`, the pool functions with arguments in
registers, and `sprintf()`, which the C library has.

## Calls of libraries

`amiga.lib` also has a small function for each function of each library, for
programs that include only `<clib/..._protos.h>`. `calls.py` makes these, one
object each, from the compiler's own `<inline/...>` headers, and puts them into the
archive, too:

```sh
python3 calls.py /opt/amiga calls libalib.a *.o
```

A program that includes `<proto/...>` or `<inline/...>` does not need them.

## Where they come from

Written after the descriptions in the autodocs and the ROM Kernel Reference
Manuals, and after what the structures need. No code of `amiga.lib`, `libamiga.a`
or another replacement is in them. Where the documentation leaves something open,
programs that were linked with `libamiga.a` were run and their results compared;
this differs on purpose:

- `DoSuperMethod()`, `CoerceMethod()` and `SetSuperAttrs()` return 0 without a class
  or an object. Two more cases do, which were not compared: `DoMethod()` for an
  object whose class is NULL, and `DoSuperMethod()` for a class without a superclass.
- `ArgArrayInit()` finds the icon of a program started from Workbench in the
  program's drawer, whatever the current directory is.
- `LibCreatePool()` before V39 takes a threshold as large as the puddle, as exec
  does, and its pools give back all their memory.

Some functions have no such comparison and follow the documentation alone:
`InvertString()`, because the linker crashes on that part of `libamiga.a`;
`SetSuperAttrs()`, because the one of `libamiga.a` hangs AmigaOS 3.1 in a plain
call; and `DoTimer()`, `DeleteTask()` and `DeleteStdIO()`, which the compiler's
`libamiga.a` does not have.

`FastRand()` and `RangeRand()` give the same numbers for the same seed; the
formula in the autodoc is not what `FastRand()` does.

Tests: the probes in `tests/probes/alib`, which run on AmigaOS 3.1, too, and
`tests/rdd/test_alib.py`.
