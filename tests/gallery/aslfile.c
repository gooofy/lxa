/*
 * GalleryAslFile - asl.library's file requester (Phase 258).
 *
 *   GalleryAslFile [option ...]
 *
 * Makes a drawer RAM:AslTest with files of fixed names, sizes, dates and
 * comments (the same on both systems), opens the requester as the options
 * say and prints what the FileRequester holds after AllocAslRequest() and
 * after each AslRequest(); a scenario drives it and waits for "DONE".
 *
 * Options, each one argument (a value follows the letter directly):
 *   d<s> f<s> p<s>     ASLFR_InitialDrawer, InitialFile, InitialPattern
 *   x<n> y<n> w<n> h<n>  position and size
 *   t<s> o<s> c<s>     title, positive text, negative text
 *   P S M D            ASLFR_DoPatterns, DoSaveMode, DoMultiSelect, DrawersOnly
 *   I F                ASLFR_RejectIcons, FilterDrawers
 *   r<s> a<s>          ASLFR_RejectPattern, AcceptPattern (parsed here)
 *   1<hex> 2<hex>      ASLFR_Flags1, ASLFR_Flags2
 *   H                  ASLFR_HookFunc (used with 1<hex>)
 *   k                  ASLFR_FilterFunc: rejects names that begin with "r"
 *   W                  a window of its own as ASLFR_Window
 *   Q Z K              ASLFR_PrivateIDCMP, SleepWindow, IntuiMsgFunc
 *   C                  a screen of its own as ASLFR_Screen; Cp: with a pen of
 *                      its own for each use
 *   B                  the same as a public screen, ASLFR_PubScreenName
 *   T<font>/<n>        ASLFR_TextAttr
 *   n<n>               that many requests with the same structure
 *   O                  AllocFileRequest() and RequestFile() (no tags)
 *   m<n>               also a drawer "many" with n files
 *   b<n>               also a file "big" of n bytes
 */

#include "gallery.h"
#include <dos/dosasl.h>
#include <libraries/asl.h>
#include <utility/hooks.h>
#include <workbench/startup.h>
#include <graphics/modeid.h>
#include <clib/asl_protos.h>

#define TEST_DRAWER "RAM:AslTest"

struct Library *AslBase;

static struct Hook filter_hook, msg_hook;
static struct Screen *own_screen;
static struct Window *own_window;
static LONG filter_calls, filter_drawers, msg_calls;
static BOOL hook_func_used;

static void make_file(const char *name, LONG size, LONG day, LONG minute, const char *comment)
{
    static char block[512];
    char path[128];
    struct DateStamp ds;
    BPTR fh;

    sprintf(path, "%s/%s", TEST_DRAWER, name);
    fh = Open((STRPTR)path, MODE_NEWFILE);
    if (!fh)
        return;
    memset(block, 'x', sizeof(block));
    while (size > 0)
    {
        LONG n = size > (LONG)sizeof(block) ? (LONG)sizeof(block) : size;
        Write(fh, block, n);
        size -= n;
    }
    Close(fh);
    if (comment)
        SetComment((STRPTR)path, (STRPTR)comment);
    ds.ds_Days = day;
    ds.ds_Minute = minute;
    ds.ds_Tick = 0;
    SetFileDate((STRPTR)path, &ds);
}

static void make_drawer(const char *name, LONG day)
{
    char path[128];
    struct DateStamp ds;
    BPTR lock;

    sprintf(path, "%s%s%s", TEST_DRAWER, *name ? "/" : "", name);
    lock = CreateDir((STRPTR)path);
    if (lock)
        UnLock(lock);
    ds.ds_Days = day;
    ds.ds_Minute = 600;
    ds.ds_Tick = 0;
    SetFileDate((STRPTR)path, &ds);
}

static void make_files(LONG many, LONG big)
{
    LONG i;
    char name[64];

    make_drawer("", 6000);
    make_file("readme", 5, 5844, 61, NULL);
    make_file("Readme.info", 1234, 5844, 62, NULL);
    make_file("picture.iff", 40000, 4000, 1439, "A picture");
    make_file("Zebra", 0, 7000, 0, NULL);
    make_file("alpha.c", 999, 8000, 725, NULL);
    make_file("Alpha.o", 1000, 8001, 60, NULL);
    make_file("a name with spaces", 12, 8002, 60, NULL);
    make_file("a_very_long_file_name_30_chars", 100000, 8003, 60, NULL);
    make_file("file10", 10, 5000, 60, NULL);
    make_file("file9", 9, 5000, 60, NULL);
    make_drawer("Drawer", 5000);
    make_drawer("another drawer", 5001);
    make_drawer("Zoo", 5002);
    make_file("Drawer/inside", 77, 5003, 90, NULL);
    make_file("Drawer/inside.info", 78, 5003, 90, NULL);
    make_drawer("Drawer/deeper", 5004);
    make_file("Drawer.info", 300, 5005, 90, NULL);
    if (big)
        make_file("big", big, 5007, 60, NULL);
    if (many)
    {
        make_drawer("many", 5006);
        for (i = 0; i < many; i++)
        {
            sprintf(name, "many/entry%03ld", (long)((i * 7) % many));
            make_file(name, i, 5100 + i, i, NULL);
        }
        make_drawer("many", 5006);
    }
    /* the drawers' dates again: making files in them changed them */
    make_drawer("Drawer", 5000);
}

/* Programs with a small data model reach their globals through A4.  3.1 calls
 * ASLFR_HookFunc with the A4 of AslRequest()'s caller (the two Hook functions
 * not): the request is made with a mark in A4, hook_a4 looks for it. */
LONG a4_lost;

__asm__(
    "    .text\n"
    "_hook_a4:\n"
    "    cmp.l #0x4d41524b,a4\n"
    "    beq 1f\n"
    "    addq.l #1,_a4_lost\n"
    "1:  jmp _hook_func\n"
    /* LONG asl_request_a4(struct Library *base, APTR requester): AslRequest(requester, NULL) */
    "_asl_request_a4:\n"
    "    movem.l d2-d7/a2-a6,-(sp)\n"
    "    move.l 48(sp),a6\n"
    "    move.l 52(sp),a0\n"
    "    sub.l a1,a1\n"
    "    move.l #0x4d41524b,a4\n"
    "    jsr -60(a6)\n"
    "    movem.l (sp)+,d2-d7/a2-a6\n"
    "    rts\n");
extern ULONG hook_a4(void);
extern LONG asl_request_a4(struct Library *base, APTR requester);

static BOOL wants(const struct AnchorPath *ap)
{
    char c = ap->ap_Info.fib_FileName[0];

    filter_calls++;
    if (ap->ap_Info.fib_DirEntryType > 0)
        filter_drawers++;
    return c != 'r' && c != 'R';
}

static ULONG filter_entry(register struct Hook *h __asm("a0"), register struct FileRequester *fr __asm("a2"),
                          register struct AnchorPath *ap __asm("a1"))
{
    return wants(ap);
}

static ULONG msg_entry(register struct Hook *h __asm("a0"), register struct FileRequester *fr __asm("a2"),
                       register struct IntuiMessage *im __asm("a1"))
{
    if (im->Class == IDCMP_RAWKEY || im->Class == IDCMP_CLOSEWINDOW)
    {
        msg_calls++;
        printf("message class=%08lx of %s\n", (unsigned long)im->Class,
               im->IDCMPWindow == own_window ? "the parent window" : "the requester");
    }
    return 0;
}

/* ASLFR_HookFunc: called with its arguments on the stack */
ULONG hook_func(ULONG mask, APTR object, struct FileRequester *fr)
{
    if (mask == FRF_FILTERFUNC)
        return !wants((struct AnchorPath *)object);
    msg_entry(NULL, fr, (struct IntuiMessage *)object);
    return (ULONG)object;
}

static const char *str(const void *s)
{
    return s ? (const char *)s : "(null)";
}

static void print_result(struct FileRequester *fr)
{
    LONG i;

    printf("fr_File=[%s] fr_Drawer=[%s] fr_Pattern=[%s]\n", str(fr->fr_File), str(fr->fr_Drawer), str(fr->fr_Pattern));
    printf("fr_Left/Top/Width/Height=%d,%d,%d,%d fr_UserData=%08lx\n", fr->fr_LeftEdge, fr->fr_TopEdge,
           fr->fr_Width, fr->fr_Height, (unsigned long)fr->fr_UserData);
    printf("fr_NumArgs=%ld fr_ArgList=%s\n", (long)fr->fr_NumArgs, fr->fr_ArgList ? "set" : "NULL");
    for (i = 0; fr->fr_ArgList && i < fr->fr_NumArgs; i++)
    {
        static char path[256];

        path[0] = 0;
        if (fr->fr_ArgList[i].wa_Lock)
            NameFromLock(fr->fr_ArgList[i].wa_Lock, (STRPTR)path, sizeof(path));
        printf("  arg %ld: lock=[%s] name=[%s]\n", (long)i, path, str(fr->fr_ArgList[i].wa_Name));
    }
    if (filter_calls)
        printf("filter calls=%ld drawers=%ld\n", (long)filter_calls, (long)filter_drawers);
    if (hook_func_used)
        printf("A4 %s in ASLFR_HookFunc\n", a4_lost ? "changed" : "kept");
    filter_calls = filter_drawers = 0;
}

static UBYTE *parsed(const char *pattern)
{
    LONG size = strlen(pattern) * 2 + 2;
    UBYTE *buf = AllocVec(size, MEMF_CLEAR);        /* kept until the end */

    if (buf)
        ParsePatternNoCase((STRPTR)pattern, (STRPTR)buf, size);
    return buf;
}

int main(int argc, char **argv)
{
    static struct TagItem tags[40];
    static struct TextAttr ta;
    static UWORD pens[] = { (UWORD)~0 };
    static UWORD all_pens[] = { 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, (UWORD)~0 };
    struct FileRequester *fr;
    LONG many = 0, big = 0, requests = 1;
    BOOL old = FALSE, need_window = FALSE;
    int n = 0, i;

#define TAG(t, d) do { tags[n].ti_Tag = (t); tags[n++].ti_Data = (ULONG)(d); } while (0)

    if (!gallery_open_libs())
        return 20;
    AslBase = OpenLibrary((STRPTR)"asl.library", 38);
    if (!AslBase)
        return 20;
    filter_hook.h_Entry = (ULONG (*)())filter_entry;
    msg_hook.h_Entry = (ULONG (*)())msg_entry;

    for (i = 1; i < argc && n < 38; i++)
    {
        char *v = argv[i] + 1;

        switch (argv[i][0])
        {
            case 'd': TAG(ASLFR_InitialDrawer, v); break;
            case 'f': TAG(ASLFR_InitialFile, v); break;
            case 'p': TAG(ASLFR_InitialPattern, v); break;
            case 'x': TAG(ASLFR_InitialLeftEdge, atol(v)); break;
            case 'y': TAG(ASLFR_InitialTopEdge, atol(v)); break;
            case 'w': TAG(ASLFR_InitialWidth, atol(v)); break;
            case 'h': TAG(ASLFR_InitialHeight, atol(v)); break;
            case 't': TAG(ASLFR_TitleText, v); break;
            case 'o': TAG(ASLFR_PositiveText, v); break;
            case 'c': TAG(ASLFR_NegativeText, v); break;
            case 'P': TAG(ASLFR_DoPatterns, TRUE); break;
            case 'S': TAG(ASLFR_DoSaveMode, TRUE); break;
            case 'M': TAG(ASLFR_DoMultiSelect, TRUE); break;
            case 'D': TAG(ASLFR_DrawersOnly, TRUE); break;
            case 'I': TAG(ASLFR_RejectIcons, TRUE); break;
            case 'F': TAG(ASLFR_FilterDrawers, TRUE); break;
            case 'r': TAG(ASLFR_RejectPattern, parsed(v)); break;
            case 'a': TAG(ASLFR_AcceptPattern, parsed(v)); break;
            case '1': TAG(ASLFR_Flags1, strtoul(v, NULL, 16)); break;
            case '2': TAG(ASLFR_Flags2, strtoul(v, NULL, 16)); break;
            case 'H': TAG(ASLFR_HookFunc, hook_a4); hook_func_used = TRUE; break;
            case 'k': TAG(ASLFR_FilterFunc, &filter_hook); break;
            case 'K': TAG(ASLFR_IntuiMsgFunc, &msg_hook); break;
            case 'Q': TAG(ASLFR_PrivateIDCMP, TRUE); break;
            case 'Z': TAG(ASLFR_SleepWindow, TRUE); break;
            case 'W': need_window = TRUE; break;
            case 'C':
            case 'B':
                own_screen = OpenScreenTags(NULL,
                    SA_Width, 640, SA_Height, 256, SA_Depth, *v ? 4 : 2, SA_DisplayID, PAL_MONITOR_ID | HIRES_KEY,
                    SA_Title, (ULONG)"Gallery Screen", SA_Pens, (ULONG)(*v ? all_pens : pens),
                    argv[i][0] == 'B' ? SA_PubName : TAG_IGNORE, (ULONG)"ASLTEST",
                    TAG_END);
                if (!own_screen)
                    return 20;
                if (argv[i][0] == 'B')
                {
                    PubScreenStatus(own_screen, 0);
                    TAG(ASLFR_PubScreenName, "ASLTEST");
                }
                else
                    TAG(ASLFR_Screen, own_screen);
                break;
            case 'T':
            {
                char *size = strchr(v, '/');

                ta.ta_YSize = size ? atoi(size + 1) : 8;
                if (size)
                    *size = 0;
                ta.ta_Name = (STRPTR)v;
                if (DiskfontBase)
                    OpenDiskFont(&ta);      /* stays open: asl only looks in memory */
                TAG(ASLFR_TextAttr, &ta);
                break;
            }
            case 'n': requests = atol(v); break;
            case 'm': many = atol(v); break;
            case 'b': big = atol(v); break;
            case 'O': old = TRUE; break;
        }
    }
    if (need_window)
    {
        own_window = OpenWindowTags(NULL,
            WA_Left, 400, WA_Top, 30, WA_Width, 200, WA_Height, 60, WA_Title, (ULONG)"Parent",
            WA_IDCMP, IDCMP_RAWKEY | IDCMP_CLOSEWINDOW, WA_CloseGadget, TRUE, WA_DragBar, TRUE,
            own_screen ? WA_CustomScreen : TAG_IGNORE, (ULONG)own_screen, TAG_END);
        if (!own_window)
            return 20;
        TAG(ASLFR_Window, own_window);
    }
    TAG(ASLFR_UserData, 0x12345678);
    TAG(TAG_END, 0);

    make_files(many, big);

    if (old)
        fr = AllocFileRequest();
    else
        fr = AllocAslRequest(ASL_FileRequest, tags);
    if (!fr)
        return 20;
    printf("allocated\n");
    print_result(fr);
    for (i = 0; i < requests; i++)
    {
        LONG ok, err;

        fflush(stdout);
        SetIoErr(-1);
        ok = old ? RequestFile(fr) : asl_request_a4(AslBase, fr);
        err = IoErr();
        printf("request %d: result=%ld IoErr=%ld\n", i + 1, (ok & 0xffff) ? 1L : 0L, ok ? 0L : (long)err);
        print_result(fr);
    }
    printf("DONE\n");
    fflush(stdout);
    if (old)
        FreeFileRequest(fr);
    else
        FreeAslRequest(fr);
    if (own_window)
        CloseWindow(own_window);
    if (own_screen)
        CloseScreen(own_screen);
    CloseLibrary(AslBase);
    gallery_close_libs();
    return 0;
}
