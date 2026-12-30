/*
 * Probe (Task S23): the option WINDOW in the name of a CON: window, with the
 * address of a window of the program.  How is the address written, what of the
 * window changes, and what becomes of it at Close()?
 */
#include "conopen.h"

static struct Window *mine;

static char *put(char *to, const char *from)
{
    while (*from)
        *to++ = *from++;
    return to;
}

static BOOL is_mine(struct Window *w)
{
    return w == mine;
}

/* `before' address `after', the digits from `digits', in hexadecimal */
static void show(const char *before, const char *after, const char *digits, const char *how, BOOL gadgets)
{
    char name[100], *p = put(name, before);
    struct InfoData *info = (struct InfoData *)AllocVec(sizeof(*info), MEMF_PUBLIC | MEMF_CLEAR);
    BPTR con;
    int i;

    mine = OpenWindowTags(NULL, WA_Left, 50, WA_Top, 60, WA_Width, 320, WA_Height, 90, WA_Title, (ULONG)"mine",
                          WA_CloseGadget, gadgets, WA_DragBar, TRUE, WA_SizeGadget, gadgets, WA_DepthGadget, gadgets,
                          WA_IDCMP, gadgets ? IDCMP_CLOSEWINDOW : 0, TAG_DONE);
    if (!mine || !info)
        return;
    for (i = 28; i >= 0; i -= 4)
        *p++ = digits[((ULONG)mine >> i) & 15];
    *put(p, after) = 0;
    note_windows();
    con = Open((STRPTR)name, MODE_NEWFILE);
    probe_s(before);
    probe_s(how);
    probe_s(after);
    probe_ch('\n');
    if (!con) {
        probe_s("  Open() fails\n");
        CloseWindow(mine);
        return;
    }
    P_LONG("  Write()", Write(con, (APTR)"hello", 5));
    if (new_window()) {
        probe_s("  another one: ");
        put_window(new_window());
    } else {
        DoPkt(((struct FileHandle *)BADDR(con))->fh_Type, ACTION_DISK_INFO, MKBADDR(info), 0, 0, 0, 0);
        probe_s((struct Window *)info->id_VolumeNode == mine ? "  in it: " : "  in none: ");
        put_window(mine);
        P_BOOL("  its IDCMP flags are as before", mine->IDCMPFlags == (gadgets ? IDCMP_CLOSEWINDOW : 0));
    }
    Close(con);
    Delay(3);
    if (each_window(is_mine)) {
        probe_s("  open after Close()\n");
        CloseWindow(mine);
    } else
        probe_s("  closed after Close()\n");
    FreeVec(info);
}

int main(void)
{
    static const char small[] = "0123456789abcdef", large[] = "0123456789ABCDEF";

    if (!open_intuition())
        return 20;
    show("CON:////T/WINDOW0x", "", small, "<address>", FALSE);
    show("CON:////T/WINDOW 0x", "", small, "<address>", TRUE);
    show("CON:////T/WINDOW0X", "", large, "<ADDRESS>", FALSE);
    show("CON:////T/WINDOW", "", small, "<address>", FALSE);
    show("CON:////T/WINDOW $", "", small, "<address>", FALSE);
    show("CON:////T/WINDOW 0x", "/CLOSE", small, "<address>", FALSE);
    show("RAW:////T/WINDOW 0x", "", small, "<address>", FALSE);
    show_name("CON:10/20/300/100/T/WINDOW", FALSE);
    show_name("CON:10/20/300/100/T/WINDOW0", FALSE);
    show_name("CON:10/20/300/100/T/WINDOW 0x0", FALSE);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
