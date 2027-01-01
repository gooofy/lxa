/*
 * Probe: amiga.lib HotKey(), InvertString() and FreeIEvents(): a hot key that
 * sends a message and swallows the event, good and bad descriptions, the events
 * of strings with escapes, quotes and descriptions in angle brackets.
 */
#include <exec/io.h>
#include <devices/input.h>
#include "alibprobe.h"
#include "../commodities/cxprobe.h"

/* CreateCxObj(), which is also CxFilter(), CxSender() and CxTranslate(), fails at
 * the call for which `calls_left` is 0; for the probe only, under Forbid() */
extern APTR real_create;
extern LONG calls_left;
extern APTR failing_create();
__asm__("       .text\n"
        "       .even\n"
        "       .globl  _failing_create\n"
        "_failing_create:\n"
        "       subq.l  #1,_calls_left\n"
        "       bcs.s   1f\n"
        "       move.l  _real_create,-(sp)\n"
        "       rts\n"
        "1:     moveq   #0,d0\n"
        "       rts\n"
        "       .globl  _real_create\n"
        "_real_create: .long 0\n"
        "       .globl  _calls_left\n"
        "_calls_left: .long 0\n");

static void invert(const char *str)
{
    static char copy[80];
    struct InputEvent *events, *ie;
    const char *s;
    int i;

    for (i = 0; (copy[i] = str[i]); i++)
        ;
    events = InvertString((STRPTR)copy, NULL);
    probe_ch('{');
    for (s = str; *s; s++)
        if ((UBYTE)*s < 32 || (UBYTE)*s > 126)
            probe_hex((UBYTE)*s, 2);
        else
            probe_ch(*s);
    probe_s(events ? "}" : "} NULL");
    for (ie = events; ie; ie = ie->ie_NextEvent) {
        probe_ch(' ');
        probe_dec(ie->ie_Class);
        probe_ch('/');
        probe_hex(ie->ie_Code, 4);
        probe_ch('/');
        probe_hex(ie->ie_Qualifier, 4);
        if (ie->ie_Prev1DownCode) {             /* the dead key before it */
            probe_ch('/');
            probe_hex(ie->ie_Prev1DownCode, 2);
        }
    }
    for (i = 0; copy[i] == str[i] && str[i]; i++)
        ;
    probe_s(copy[i] == str[i] ? "\n" : " STRING CHANGED\n");
    FreeIEvents(events);
}

static void key(struct IOStdReq *io, UWORD code, UWORD qualifier)
{
    static struct InputEvent ie;

    ie.ie_Class = IECLASS_RAWKEY;
    ie.ie_Code = code;
    ie.ie_Qualifier = qualifier;
    io->io_Command = IND_WRITEEVENT;
    io->io_Data = &ie;
    io->io_Length = sizeof(ie);
    DoIO((struct IORequest *)io);
    Delay(5);
}

int main(void)
{
    static const char *const good[] = {"ctrl alt f1", "rawkey lshift a", "a", NULL};
    static const char *const bad[] = {"bogus", "ctrl bogus", "", NULL};
    static const char *const strings[] = {
        "", "a", "A", "abc", "a\\nb", "\\r", "\\t", "\\\\", "x\\0", "\n\t", "\"quoted\"", "it's", "\\\"", "\\'",
        "\\x", "a\\", "<alt f1>", "abc<alt f1>\\nhi there.", "<ctrl lshift x>y", "<bogus>", "<alt f1", "a>b", "<>",
        "\\<", "<a><b>", "\xe4", "\x80", NULL};
    struct MsgPort *port = CreatePort(NULL, 0);
    struct IOStdReq *io = CreateStdIO(port);
    struct NewBroker nb = {NB_VERSION, (STRPTR)"alib probe", (STRPTR)"", (STRPTR)"", 0, 0, 0, NULL, 0};
    CxObj *broker, *filter;
    ULONG i, lost;

    if (!cx_open())
        return 0;

    P_SECTION("HotKey");
    for (i = 0; good[i]; i++) {
        filter = HotKey((STRPTR)good[i], port, 5);
        P_STR("description", good[i]);
        P_LONG("  type", CxObjType(filter));
        P_LONG("  error", CxObjError(filter));
        DeleteCxObjAll(filter);
    }
    for (i = 0; bad[i]; i++) {
        filter = HotKey((STRPTR)bad[i], port, 5);
        P_STR("bad description", bad[i]);
        P_NULL("  object", filter);
        if (filter)
            P_LONG("  error", CxObjError(filter));
        DeleteCxObjAll(filter);
    }
    filter = HotKey(NULL, port, 5);
    P_NULL("no description", filter);
    if (filter)
        P_LONG("  error", CxObjError(filter));
    DeleteCxObjAll(filter);
    all_from_here();
    for (i = 0; i < 3; i++) {
        real_create = SetFunction(CxBase, -30, (APTR)failing_create);
        calls_left = i;
        filter = HotKey((STRPTR)"f1", port, 5);
        SetFunction(CxBase, -30, real_create);
        probe_s("object ");
        probe_dec(i + 1);
        P_NULL(" cannot be made", filter);
    }
    all_back("HotKey that fails");
    all_from_here();
    DeleteCxObjAll(HotKey((STRPTR)"f1", port, 5));
    all_back("HotKey and DeleteCxObjAll");

    P_SECTION("a hot key is pressed");
    nb.nb_Port = CreateMsgPort();
    broker = CxBroker(&nb, NULL);
    P_LONG("OpenDevice", OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)io, 0));
    AttachCxObj(broker, HotKey((STRPTR)"ctrl lalt f1", nb.nb_Port, 42));
    AttachCxObj(broker, HotKey((STRPTR)"ctrl lalt", nb.nb_Port, 43));     /* gets what the first lets pass */
    ActivateCxObj(broker, 1);
    key(io, 0x50, IEQUALIFIER_CONTROL | IEQUALIFIER_LALT);
    drain("f1", nb.nb_Port);
    key(io, 0x51, IEQUALIFIER_CONTROL | IEQUALIFIER_LALT);
    drain("f2", nb.nb_Port);
    DeleteCxObjAll(broker);
    CloseDevice((struct IORequest *)io);
    DeleteMsgPort(nb.nb_Port);

    P_SECTION("InvertString: class, code and qualifier, the last one first");
    for (i = 0; strings[i]; i++)
        invert(strings[i]);
    FreeIEvents(NULL);

    all_from_here();
    for (i = 0; strings[i]; i++)
        FreeIEvents(InvertString((STRPTR)strings[i], NULL));
    all_back("InvertString");
    all_from_here();
    memory_gone();
    lost = (ULONG)InvertString((STRPTR)"abc", NULL);
    memory_here();
    P_NULL("without memory", (APTR)lost);
    all_back("InvertString");

    CloseLibrary(CxBase);
    DeleteStdIO(io);
    DeletePort(port);
    return 0;
}
