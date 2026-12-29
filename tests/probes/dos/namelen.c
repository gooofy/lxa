/*
 * Probe: NameFromLock() and NameFromFH() with buffers
 * of every length: programs begin with an empty one and let it grow while
 * IoErr() is ERROR_LINE_TOO_LONG (120), as AmigaWriter's plug-in loader does.
 */
#include <exec/types.h>
#include <dos/dos.h>
#include <clib/dos_protos.h>
#include <inline/dos.h>

#include "../probe.h"

static char buf[80];
static char huge[70000];         /* 3.1's shell functions use all of the length */
static const LONG large[] = { 256, 1024, 32767, 32768, 40000, 65535, 65536, 65541, 100000, -1 };

static void show(LONG len, LONG ok)
{
    LONG err = IoErr();
    LONG i, used = 0;

    for (i = 0; i < (LONG)sizeof(buf); i++)
        if (buf[i] != '#')
            used = i + 1;
    P_LONG("length", len);
    P_LONG("  result", ok);
    if (!ok)
        P_LONG("  IoErr", err);
    /* 3.1 uses the whole buffer, lxa what the name needs */
    P_LONG("  within the buffer", used <= len);
    if (ok)
        P_STR("  name", buf);
}

static void fill(void)
{
    LONG i;

    for (i = 0; i < (LONG)sizeof(buf); i++)
        buf[i] = '#';
}

int main(void)
{
    BPTR lock, fh;
    LONG i, ok;

    lock = CreateDir((STRPTR)"T:namelen");
    if (lock)
        UnLock(lock);
    fh = Open((STRPTR)"T:namelen/file", MODE_NEWFILE);
    lock = Lock((STRPTR)"T:namelen", SHARED_LOCK);
    if (!fh || !lock)
        return 20;

    P_SECTION("no buffer");
    SetIoErr(0);
    ok = NameFromLock(lock, NULL, 0);
    i = IoErr();
    P_LONG("NameFromLock", ok);
    P_LONG("  IoErr", i);
    SetIoErr(0);
    ok = NameFromFH(fh, NULL, 0);
    i = IoErr();
    P_LONG("NameFromFH", ok);
    P_LONG("  IoErr", i);

    P_SECTION("NameFromLock");
    for (i = 0; i < 24; i++) {
        fill();
        SetIoErr(0);
        show(i, NameFromLock(lock, (STRPTR)buf, i) != 0);
    }
    P_SECTION("NameFromLock(0)");
    for (i = 0; i < 6; i += 5) {
        fill();
        SetIoErr(0);
        show(i, NameFromLock(0, (STRPTR)buf, i) != 0);
    }
    P_SECTION("NameFromFH");
    for (i = 0; i < 29; i++) {
        fill();
        SetIoErr(0);
        show(i, NameFromFH(fh, (STRPTR)buf, i) != 0);
    }
    P_SECTION("large lengths, of the shell's names");
    for (i = 0; i < 4; i++) {
        static const LONG l[] = { 80, 32768, 65535, 65536 };

        P_LONG("length", l[i]);
        P_LONG("  GetCurrentDirName", GetCurrentDirName((STRPTR)huge, l[i]) != 0);
        P_LONG("  GetProgramName", GetProgramName((STRPTR)huge, l[i]) != 0);
        P_LONG("  GetPrompt", GetPrompt((STRPTR)huge, l[i]) != 0);
    }
    P_SECTION("large lengths");
    for (i = 0; i < (LONG)(sizeof(large) / sizeof(large[0])); i++) {
        fill();
        P_HEX("NameFromLock", large[i]);
        SetIoErr(205);
        show(large[i], NameFromLock(lock, (STRPTR)buf, large[i]) != 0);
        fill();
        P_HEX("NameFromFH", large[i]);
        SetIoErr(205);
        show(large[i], NameFromFH(fh, (STRPTR)buf, large[i]) != 0);
    }
    Close(fh);
    UnLock(lock);
    DeleteFile((STRPTR)"T:namelen/file");
    DeleteFile((STRPTR)"T:namelen");
    return 0;
}
