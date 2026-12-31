/*
 * Probe (Phase 281): two console units on one window.  Each keeps its own
 * cursor and pens, and both can be used; closing one leaves the other alone.
 * KickPascal has one for its editor and one for its messages, and shows the
 * error with the first while the second one waits for a key.
 * rdd: original look (prints numbers of text pixels)
 * rdd: the look is in row=[1-9]\d*
 */
#include "conmap.h"
#include <devices/input.h>
#include <devices/inputevent.h>

struct TwoUnit {
    struct IOStdReq *wr, *rd;
    struct ConUnit *cu;
    char buf[8];
    BOOL reading;
};

static struct TwoUnit a, b;
static struct IOStdReq *inp;

static BOOL unit_open(struct TwoUnit *u)
{
    u->wr = (struct IOStdReq *)CreateIORequest(CreateMsgPort(), sizeof(struct IOStdReq));
    u->rd = (struct IOStdReq *)CreateIORequest(CreateMsgPort(), sizeof(struct IOStdReq));
    io = u->wr;
    if (!con_open())
        return FALSE;
    u->cu = cu;
    u->rd->io_Device = u->wr->io_Device;
    u->rd->io_Unit = u->wr->io_Unit;
    return TRUE;
}

static void unit_close(struct TwoUnit *u)
{
    io = u->wr;
    if (u->reading) {
        AbortIO((struct IORequest *)u->rd);
        WaitIO((struct IORequest *)u->rd);
        u->reading = FALSE;
    }
    con_close();
}

static void put(struct TwoUnit *u, const char *s)
{
    io = u->wr;
    con(s);
}

static void state(const char *label)
{
    probe_s(label);
    if (a.wr) {
        ps_kv("a.x", a.cu->cu_XCP);
        ps_kv("a.y", a.cu->cu_YCP);
    }
    if (b.wr) {
        ps_kv("b.x", b.cu->cu_XCP);
        ps_kv("b.y", b.cu->cu_YCP);
    }
    con_map();
    probe_ch('\n');
}

static void read_start(struct TwoUnit *u)
{
    if (u->reading)
        return;
    u->rd->io_Command = CMD_READ;
    u->rd->io_Data = (APTR)u->buf;
    u->rd->io_Length = 1;
    SendIO((struct IORequest *)u->rd);
    u->reading = TRUE;
}

static void key(UWORD code)
{
    static struct InputEvent ie;
    int i;

    for (i = 0; i < 2; i++) {
        ie.ie_NextEvent = NULL;
        ie.ie_Class = IECLASS_RAWKEY;
        ie.ie_SubClass = 0;
        ie.ie_Code = i ? code | IECODE_UP_PREFIX : code;
        ie.ie_Qualifier = 0;
        ie.ie_EventAddress = NULL;
        inp->io_Command = IND_WRITEEVENT;
        inp->io_Data = (APTR)&ie;
        inp->io_Length = sizeof(ie);
        DoIO((struct IORequest *)inp);
    }
    Delay(10);
}

static void got(const char *name, struct TwoUnit *u)
{
    probe_ch(' ');
    probe_s(name);
    probe_ch('=');
    if (u->reading && CheckIO((struct IORequest *)u->rd)) {
        WaitIO((struct IORequest *)u->rd);
        u->reading = FALSE;
        if (u->rd->io_Actual == 1)
            probe_ch(u->buf[0]);
        else
            probe_s("nothing");
    } else
        probe_s(u->reading ? "waits" : "-");
}

static void result(const char *label)
{
    probe_s(label);
    got("a", &a);
    got("b", &b);
    probe_ch('\n');
}

static BOOL window_open(void)
{
    w = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 20, WA_Width, 72, WA_Height, 45,
                       WA_Title, (ULONG)"C", WA_Activate, TRUE, TAG_END);
    Delay(25);
    return w != NULL;
}

/* pixels set in the first four rows of the console */
static void rows(const char *label)
{
    WORD r, x, y, n;

    probe_s(label);
    for (r = 0; r < 4; r++) {
        for (n = 0, y = 0; y < 8; y++)
            for (x = 0; x < 64; x++)
                n += ReadPixel(w->RPort, w->BorderLeft + x, w->BorderTop + r * 8 + y) != 0;
        ps_kv("row", n);
    }
    probe_ch('\n');
}

static void uncover(const char *label)
{
    struct Window *c = OpenWindowTags(NULL, WA_Left, 10, WA_Top, 10, WA_Width, 200, WA_Height, 120,
                                      WA_Borderless, TRUE, WA_Activate, FALSE, TAG_END);

    Delay(10);
    CloseWindow(c);
    Delay(25);
    rows(label);
}

/* two CONU_CHARMAP units on a simple refresh window: who repairs what */
static void repair(BOOL first)
{
    struct TwoUnit *left = first ? &b : &a, *gone = first ? &a : &b;

    P_SECTION(first ? "repair, first unit closed" : "repair, last unit closed");
    w = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 20, WA_Width, 150, WA_Height, 80, WA_Title, (ULONG)"C",
                       WA_Activate, FALSE, WA_SimpleRefresh, TRUE, TAG_END);
    if (!w)
        return;
    cm_unit = CONU_CHARMAP;
    unit_open(&a);
    put(&a, "\2330 pHHHHHHHH");
    unit_open(&b);
    put(&b, "\2330 p\2333;1HEEEE");
    rows("drawn");
    uncover("uncovered");
    unit_close(gone);
    gone->wr = NULL;
    uncover("one closed, uncovered");
    unit_close(left);
    left->wr = NULL;
    CloseWindow(w);
}

int main(void)
{
    if (!cm_init())
        return 20;
    inp = (struct IOStdReq *)CreateIORequest(CreateMsgPort(), sizeof(struct IOStdReq));
    if (OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)inp, 0) || !window_open())
        return 20;

    P_SECTION("writing");
    if (!unit_open(&a))
        return 20;
    put(&a, "HH");
    state("a: HH");
    if (!unit_open(&b))
        return 20;
    state("b opened");
    put(&b, "\2333;1HE");
    state("b: E in row 3");
    put(&a, "H");
    state("a: H");
    put(&b, "E");
    state("b: E");
    put(&a, "\2332;2HH\2332;2H");
    state("a: on its H in row 2");
    put(&b, "\2333;4H");
    state("b: moved");
    put(&b, "\23332m");
    ps_kv("a mask", (UBYTE)a.cu->cu_Mask);
    ps_kv("b mask", (UBYTE)b.cu->cu_Mask);
    probe_ch('\n');

    P_SECTION("reading");
    read_start(&a);
    key(0x20);
    result("a reads, key a:");
    read_start(&b);
    key(0x35);
    result("b reads, key b:");
    read_start(&a);
    read_start(&b);
    Delay(5);
    result("both read:");
    key(0x33);
    result("key c:");
    read_start(&a);
    read_start(&b);
    Delay(5);
    result("both read:");
    key(0x22);
    result("key d:");

    P_SECTION("b closed");
    unit_close(&b);
    b.wr = NULL;
    state("closed");
    put(&a, "E");
    state("a: E");
    read_start(&a);
    key(0x12);
    probe_s("key e:");
    got("a", &a);
    probe_ch('\n');

    P_SECTION("a closed first");
    if (!unit_open(&b))
        return 20;
    unit_close(&a);
    a.wr = NULL;
    state("closed");
    put(&b, "E");
    state("b: E");
    read_start(&b);
    key(0x23);
    probe_s("key f:");
    got("b", &b);
    probe_ch('\n');
    unit_close(&b);
    CloseWindow(w);
    repair(FALSE);
    repair(TRUE);
    CloseDevice((struct IORequest *)inp);
    return 0;
}
