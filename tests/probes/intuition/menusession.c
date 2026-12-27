/*
 * Probe: what can happen while menus are shown.  Which of it ends them, what
 * does the program hear, and are the screen's layers free afterwards?
 */
#include "menusess.h"

static volatile BOOL g_swallow;     /* the handler takes the menu button's release */
static struct Interrupt g_handler;
static struct Menu g_other = { NULL, 0, 0, 90, 10, MENUENABLED, (BYTE *)"Other", &g_item };

static struct InputEvent *handler(struct InputEvent *list __asm("a0"), APTR data __asm("a1"))
{
    struct InputEvent *ie;

    for (ie = list; ie; ie = ie->ie_NextEvent)
        if (g_swallow && ie->ie_Class == IECLASS_RAWMOUSE && ie->ie_Code == (IECODE_RBUTTON | IECODE_UP_PREFIX))
            ie->ie_Class = IECLASS_NULL;
    return list;
}

static void add_handler(BOOL add)
{
    struct MsgPort *port = CreateMsgPort();
    struct IOStdReq *io = (struct IOStdReq *)CreateIORequest(port, sizeof(struct IOStdReq));

    g_handler.is_Code = (void (*)())handler;
    g_handler.is_Node.ln_Pri = 60;
    g_handler.is_Node.ln_Name = "menusession";
    OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)io, 0);
    io->io_Command = add ? IND_ADDHANDLER : IND_REMHANDLER;
    io->io_Data = (APTR)&g_handler;
    DoIO((struct IORequest *)io);
    CloseDevice((struct IORequest *)io);
    DeleteIORequest((struct IORequest *)io);
    DeleteMsgPort(port);
}

static void say(const char *what)
{
    printf("  %s: %s, layers %s\n", what, menus() ? "menus" : "no menus", layers_free() ? "free" : "held");
}

static void end(void)
{
    up();
    say("released");
    if (!finish_events())
        printf("  input.device hangs\n");
    messages();
}

/* pressed, and the release is lost */
static void lost(const char *title)
{
    P_SECTION(title);
    down();
    say("pressed");
    g_swallow = TRUE;
    up();
    g_swallow = FALSE;
    say("release lost");
}

static void clear(void) { ClearMenuStrip(g_a); }
static void set(void) { SetMenuStrip(g_a, &g_other); }
static void reset(void) { ResetMenuStrip(g_a, &g_menu); }
static void set_other(void) { SetMenuStrip(g_b, &g_other); }
static void clear_other(void) { ClearMenuStrip(g_b); }
static void no_idcmp(void) { ModifyIDCMP(g_a, 0); }
static void activate(void) { ActivateWindow(g_b); }
static void to_back(void) { ScreenToBack(g_s); }
static void to_front(void) { ScreenToFront(g_s); }
static void screen_moves(void) { MoveScreen(g_s, 0, 20); }
static void off_menu(void) { OffMenu(g_a, FULLMENUNUM(0, 0, NOSUB)); }
static void on_menu(void) { OnMenu(g_a, FULLMENUNUM(0, 0, NOSUB)); }

static void during(const char *title, void (*job)(void))
{
    BOOL at_once;

    P_SECTION(title);
    down();
    start(job);
    at_once = job_ends(6);
    printf("  %s\n", at_once ? "at once" : "waits");
    say("meanwhile");
    end();
    if (!at_once)
        printf("  then %s\n", job_ends(20) ? "done" : "still waiting");
}

int main(void)
{
    if (!setup())
        return 20;
    add_handler(TRUE);

    P_SECTION("pressed twice");
    down();
    say("pressed");
    down();
    say("pressed again");
    end();
    down();
    say("pressed");
    end();

    P_SECTION("pressed twice, over the item");
    down();
    move(20, 4, IEQUALIFIER_RBUTTON);
    move(20, 16, IEQUALIFIER_RBUTTON);
    down();
    say("pressed again");
    messages();
    end();

    P_SECTION("select button meanwhile");
    down();
    button(IECODE_LBUTTON);
    say("select");
    button(IECODE_LBUTTON | IECODE_UP_PREFIX);
    say("select up");
    end();

    lost("lost, then a move without the button's qualifier");
    move(70, 100, 0);
    say("moved");
    end();
    lost("lost, then a key");
    event(IECLASS_RAWKEY, 0x20, 0, 0, 0);
    Delay(3);
    say("key");
    end();
    lost("lost, then select");
    button(IECODE_LBUTTON);
    say("select");
    button(IECODE_LBUTTON | IECODE_UP_PREFIX);
    say("select up");
    end();
    lost("lost, then pressed and released");
    down();
    say("pressed");
    end();

    during("ClearMenuStrip()", clear);
    SetMenuStrip(g_a, &g_menu);
    during("SetMenuStrip()", set);
    during("ResetMenuStrip()", reset);
    during("ClearMenuStrip() of another window", clear_other);
    during("SetMenuStrip() of another window", set_other);
    during("OffMenu()", off_menu);
    during("OnMenu()", on_menu);
    during("ActivateWindow()", activate);
    printf("  %s is active\n", IntuitionBase->ActiveWindow == g_b ? "the other window" : "the window");
    ActivateWindow(g_a);
    Delay(3);
    during("ScreenToBack()", to_back);
    during("ScreenToFront()", to_front);
    during("MoveScreen()", screen_moves);
    ScreenPosition(g_s, SPOS_ABSOLUTE, 0, 0, 0, 0);
    Delay(3);

    P_SECTION("WFLG_RMBTRAP");
    down();
    g_a->Flags |= WFLG_RMBTRAP;
    say("set");
    end();
    g_a->Flags &= ~WFLG_RMBTRAP;
    during("ModifyIDCMP(0)", no_idcmp);
    ModifyIDCMP(g_a, IDCMP_MENUPICK);
    P_SECTION("afterwards");
    down();
    say("pressed");
    end();

    add_handler(FALSE);
    cleanup();
    return 0;
}
