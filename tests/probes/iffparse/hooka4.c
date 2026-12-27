/*
 * Probe (Phase 258): what a hook of iffparse.library finds in A4.  Programs
 * compiled with a small data model reach their globals through A4, and hooks
 * that do not load it themselves (Deluxe Paint V's stream hook) rely on the
 * library to leave it alone.  Every call is made with a marker in A4.
 */
#include "iffprobe.h"

#define MARK 0x4d41524bUL

ULONG a4seen;

/* hook entry that notes A4 first */
__asm__(
    "    .text\n"
    "    .globl _a4_hookentry\n"
    "_a4_hookentry:\n"
    "    move.l a4,_a4seen\n"
    "    jmp _iffprobe_hookentry\n"
/* LONG a4_call(APTR base, LONG lvo, APTR a0, ULONG d0, ULONG d1, ULONG d2, APTR a1) */
    "    .globl _a4_call\n"
    "_a4_call:\n"
    "    movem.l d2-d7/a2-a6,-(sp)\n"
    "    move.l 48(sp),a6\n"
    "    move.l 52(sp),d7\n"
    "    move.l 56(sp),a0\n"
    "    movem.l 60(sp),d0-d2\n"
    "    move.l 72(sp),a1\n"
    "    move.l #0x4d41524b,a4\n"
    "    jsr 0(a6,d7.l)\n"
    "    movem.l (sp)+,d2-d7/a2-a6\n"
    "    rts\n");
extern ULONG a4_hookentry(void);
extern LONG a4_call(APTR base, LONG lvo, APTR a0, ULONG d0, ULONG d1, ULONG d2, APTR a1);

static const char *phase;
static UBYTE file[256];
static LONG pos, len;

static void note(const char *what, LONG n)
{
    probe_s(phase);
    probe_s(": ");
    probe_s(what);
    probe_s(" ");
    probe_dec(n);
    probe_s(a4seen == MARK ? " a4 kept\n" : " a4 CHANGED\n");
}

static ULONG stream(struct Hook *h, APTR obj, APTR msg)
{
    struct IFFStreamCmd *c = msg;
    LONG i;

    note("stream command", c->sc_Command);
    switch (c->sc_Command) {
        case IFFCMD_READ:
            if (pos + c->sc_NBytes > len)
                return 1;
            for (i = 0; i < c->sc_NBytes; i++)
                ((UBYTE *)c->sc_Buf)[i] = file[pos++];
            break;
        case IFFCMD_WRITE:
            for (i = 0; i < c->sc_NBytes; i++)
                file[pos++] = ((UBYTE *)c->sc_Buf)[i];
            if (pos > len)
                len = pos;
            break;
        case IFFCMD_SEEK:
            pos += c->sc_NBytes;
            break;
    }
    return 0;
}

static ULONG handler(struct Hook *h, APTR obj, APTR msg)
{
    note((const char *)h->h_Data, *(LONG *)msg);
    return 0;
}

static ULONG purge(struct Hook *h, APTR obj, APTR msg)
{
    note("purge", *(LONG *)msg);
    FreeLocalItem(obj);
    return 0;
}

static void hook(struct Hook *h, ULONG (*fn)(struct Hook *, APTR, APTR), APTR data)
{
    ip_inithook(h, fn, data);
    h->h_Entry = (ULONG (*)())a4_hookentry;
}

#define CALL(name, lvo, d0, d1, d2, a1) \
    (phase = name, P_LONG(name, a4_call(IFFParseBase, lvo, iff, (ULONG)(d0), (ULONG)(d1), (ULONG)(d2), a1)))

int main(void)
{
    static struct Hook hs, hin, hout, hp;
    struct IFFHandle *iff;
    struct LocalContextItem *item;
    UBYTE buf[16];

    if (!ip_open())
        return 20;
    hook(&hs, stream, NULL);
    hook(&hin, handler, "entry handler");
    hook(&hout, handler, "exit handler");
    hook(&hp, purge, NULL);

    P_SECTION("write");
    iff = AllocIFF();
    InitIFF(iff, IFFF_RSEEK, &hs);
    CALL("OpenIFF", -36, IFFF_WRITE, 0, 0, NULL);
    CALL("PushChunk FORM", -84, ID_ILBM, ID_FORM, IFFSIZE_UNKNOWN, NULL);
    CALL("PushChunk BODY", -84, 0, ID_BODY, IFFSIZE_UNKNOWN, NULL);
    CALL("WriteChunkBytes", -66, 5, 0, 0, "hello");
    CALL("WriteChunkRecords", -78, 2, 2, 0, "abcd");
    CALL("PopChunk BODY", -90, 0, 0, 0, NULL);
    CALL("PopChunk FORM", -90, 0, 0, 0, NULL);
    phase = "CloseIFF";
    a4_call(IFFParseBase, -48, iff, 0, 0, 0, NULL);
    FreeIFF(iff);

    P_SECTION("read");
    pos = 0;
    iff = AllocIFF();
    InitIFF(iff, IFFF_RSEEK, &hs);
    CALL("OpenIFF", -36, IFFF_READ, 0, 0, NULL);
    P_LONG("EntryHandler", EntryHandler(iff, ID_ILBM, ID_BODY, IFFSLI_ROOT, &hin, NULL));
    P_LONG("ExitHandler", ExitHandler(iff, ID_ILBM, ID_BODY, IFFSLI_ROOT, &hout, NULL));
    P_LONG("StopOnExit", StopOnExit(iff, ID_ILBM, ID_FORM));
    item = AllocLocalItem(ID_ILBM, ID_BODY, MAKE_ID('t','e','s','t'), 4);
    SetLocalItemPurge(item, &hp);
    P_LONG("StoreLocalItem", StoreLocalItem(iff, item, IFFSLI_ROOT));
    CALL("ParseIFF step", -42, IFFPARSE_RAWSTEP, 0, 0, NULL);
    CALL("ParseIFF step", -42, IFFPARSE_RAWSTEP, 0, 0, NULL);
    CALL("ReadChunkBytes", -60, 3, 0, 0, buf);
    CALL("ReadChunkRecords", -72, 2, 2, 0, buf);
    CALL("ParseIFF scan", -42, IFFPARSE_SCAN, 0, 0, NULL);
    phase = "CloseIFF";
    a4_call(IFFParseBase, -48, iff, 0, 0, 0, NULL);
    phase = "FreeIFF";
    a4_call(IFFParseBase, -54, iff, 0, 0, 0, NULL);
    CloseLibrary(IFFParseBase);
    return 0;
}
