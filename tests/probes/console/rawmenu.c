/*
 * Probe (Task S12d): what console.device reports of the menus of its window
 * (raw event 10, IECLASS_MENULIST), alone and with the mouse buttons (2), and
 * when the window's own IDCMP takes the choice.
 */
#include <devices/input.h>
#include <devices/inputevent.h>
#include "conmap.h"

static struct Screen *s;
static struct IOStdReq *inp, *rd;
static char buf[200];

static struct IntuiText t1 = { 0, 1, JAM2, 2, 1, NULL, (UBYTE *)"One", NULL };
static struct IntuiText t2 = { 0, 1, JAM2, 2, 1, NULL, (UBYTE *)"Two", NULL };
static struct IntuiText t3 = { 0, 1, JAM2, 2, 1, NULL, (UBYTE *)"Off", NULL };
static struct IntuiText t4 = { 0, 1, JAM2, 2, 1, NULL, (UBYTE *)"Sub", NULL };
static struct MenuItem sub = { NULL, 60, 0, 60, 10, ITEMTEXT | ITEMENABLED | HIGHCOMP, 0, &t4 };
static struct MenuItem off = { NULL, 0, 20, 100, 10, ITEMTEXT | HIGHCOMP, 0, &t3 };
static struct MenuItem two = { &off, 0, 10, 100, 10, ITEMTEXT | ITEMENABLED | HIGHCOMP, 0, &t2, NULL, 0, &sub };
static struct MenuItem one = { &two, 0, 0, 100, 10, ITEMTEXT | ITEMENABLED | HIGHCOMP | COMMSEQ, 0, &t1, NULL, 'K' };
static struct Menu menu = { NULL, 0, 0, 60, 10, MENUENABLED, (BYTE *)"Menu", &one };

static void event(UBYTE class, UWORD code, UWORD qual, WORD x, WORD y)
{
    static struct InputEvent ev;
    static struct IEPointerPixel pp;

    ev.ie_NextEvent = NULL;
    ev.ie_Class = class;
    ev.ie_SubClass = 0;
    ev.ie_Code = code;
    ev.ie_Qualifier = qual;
    ev.ie_EventAddress = NULL;
    if (class == IECLASS_NEWPOINTERPOS) {
        pp.iepp_Screen = s;
        pp.iepp_Position.X = x;
        pp.iepp_Position.Y = y;
        ev.ie_SubClass = IESUBCLASS_PIXEL;
        ev.ie_EventAddress = (APTR)&pp;
    }
    inp->io_Command = IND_WRITEEVENT;
    inp->io_Data = (APTR)&ev;
    inp->io_Length = sizeof(ev);
    DoIO((struct IORequest *)inp);
    Delay(4);
}

static void move(WORD x, WORD y)
{
    event(IECLASS_NEWPOINTERPOS, IECODE_NOBUTTON, 0, x, y);
}

static void menus(BOOL down)
{
    event(IECLASS_RAWMOUSE, down ? IECODE_RBUTTON : IECODE_RBUTTON | IECODE_UP_PREFIX,
          IEQUALIFIER_RELATIVEMOUSE | (down ? IEQUALIFIER_RBUTTON : 0), 0, 0);
}

static void read_start(void)
{
    rd->io_Command = CMD_READ;
    rd->io_Data = (APTR)buf;
    rd->io_Length = sizeof(buf);
    SendIO((struct IORequest *)rd);
}

/* everything but the time, which is only said to be there */
static void report(void)
{
    LONG i, n, v = 0;
    ULONG f[8];

    for (i = n = 0; i < (LONG)rd->io_Actual; i++) {
        UBYTE c = buf[i];

        if (c == 0x9b) {
            n = v = 0;
            probe_s(" CSI");
        } else if (c >= '0' && c <= '9') {
            v = v * 10 + c - '0';
        } else if ((c == ';' || c == '|') && n < 8) {
            f[n++] = v;
            v = 0;
            if (c == '|' && n == 8) {
                probe_s(" class "); probe_dec(f[0]);
                probe_s(" sub "); probe_dec(f[1]);
                probe_s(" code "); probe_hex(f[2], 4);
                probe_s(" qual "); probe_hex(f[3], 4);
                if (((f[4] << 16) | f[5]) == (ULONG)w)
                    probe_s(" at the window's address");
                else {
                    probe_s(" at "); probe_dec(f[4]);
                    probe_ch(','); probe_dec(f[5]);
                }
                probe_s(f[6] ? " timed" : " no time");
            }
        } else {
            probe_ch(' ');
            probe_hex(c, 2);
        }
    }
}

static void got(const char *what)
{
    struct IntuiMessage *m;
    int i;

    probe_s(what);
    probe_ch(':');
    for (i = 0; i < 5; i++) {
        if (!CheckIO((struct IORequest *)rd))
            break;
        WaitIO((struct IORequest *)rd);
        report();
        read_start();
        Delay(2);
    }
    if (!i)
        probe_s(" nothing");
    while (w->UserPort && (m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
        probe_s(" IDCMP "); probe_hex(m->Class, 8);
        probe_s(" code "); probe_hex(m->Code, 4);
        probe_s(" qual "); probe_hex(m->Qualifier, 4);
        ReplyMsg((struct Message *)m);
    }
    probe_ch('\n');
}

static void choose(const char *what, WORD x, WORD y, WORD x2, WORD y2)
{
    move(20, 4);
    menus(TRUE);
    move(20, 14);
    move(x, y);
    if (x2)
        move(x2, y2);
    menus(FALSE);
    got(what);
}

static void all(const char *section, ULONG idcmp, const char *on)
{
    P_SECTION(section);
    ModifyIDCMP(w, idcmp);
    con(on);
    read_start();
    Delay(2);
    choose("the first item", 20, 17, 0, 0);
    choose("a sub-item", 40, 27, 90, 27);
    choose("a disabled one", 20, 37, 0, 0);
    choose("nothing", 300, 150, 0, 0);
    event(IECLASS_RAWKEY, 0x27, IEQUALIFIER_RCOMMAND, 0, 0);
    event(IECLASS_RAWKEY, 0x27 | IECODE_UP_PREFIX, IEQUALIFIER_RCOMMAND, 0, 0);
    got("right Amiga K");
    AbortIO((struct IORequest *)rd);
    WaitIO((struct IORequest *)rd);
    con("\x9b" "2;10}");
    con("\x9b" "1}");
}

int main(void)
{
    if (!cm_init())
        return 20;
    inp = (struct IOStdReq *)CreateIORequest(CreateMsgPort(), sizeof(struct IOStdReq));
    rd = (struct IOStdReq *)CreateIORequest(CreateMsgPort(), sizeof(struct IOStdReq));
    if (OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)inp, 0))
        return 20;
    s = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 256, SA_Depth, 2, SA_DisplayID, 0x8000, TAG_END);
    w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)s, WA_Left, 10, WA_Top, 60, WA_Width, 400, WA_Height, 120,
                       WA_Activate, TRUE, TAG_END);
    if (!s || !w || !con_open())
        return 20;
    rd->io_Device = io->io_Device;
    rd->io_Unit = io->io_Unit;
    SetMenuStrip(w, &menu);
    Delay(20);

    all("no raw events", 0, "");
    all("raw event 10", 0, "\x9b" "10{");
    all("raw events 2 and 10", 0, "\x9b" "2;10{");
    all("raw event 10, IDCMP_MENUPICK", IDCMP_MENUPICK, "\x9b" "10{");
    all("raw event 10, IDCMP_RAWKEY", IDCMP_RAWKEY, "\x9b" "10{");
    all("raw events 2 and 10, IDCMP_MOUSEBUTTONS", IDCMP_MOUSEBUTTONS, "\x9b" "2;10{");

    ClearMenuStrip(w);
    con_close();
    CloseWindow(w);
    CloseScreen(s);
    CloseDevice((struct IORequest *)inp);
    cm_exit();
    return 0;
}
