/*
 * Test: icon/iconv44
 * Tests the icon.library V44 (OS 3.5) API: IconControlA, LayoutIconA,
 * GetIconRectangleA, DrawIconStateA, ChangeToSelectedIconColor.
 * lxa-only: the AmigaOS 3.1 reference ships icon.library V40, which has no
 * such vectors (tests/ref_suite.yaml).
 */

#include <exec/types.h>
#include <exec/memory.h>
#include <graphics/gfx.h>
#include <graphics/rastport.h>
#include <intuition/intuition.h>
#include <intuition/imageclass.h>
#include <intuition/screens.h>
#include <utility/tagitem.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <workbench/workbench.h>
#include <workbench/icon.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/graphics_protos.h>
#include <clib/icon_protos.h>
#include <clib/intuition_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <inline/graphics.h>
#include <inline/icon.h>
#include <inline/intuition.h>

extern struct DosLibrary *DOSBase;
extern struct ExecBase *SysBase;
extern struct GfxBase *GfxBase;
extern struct IntuitionBase *IntuitionBase;
struct Library *IconBase;

#ifndef ICONA_ErrorCode
#define ICONA_ErrorCode              (TAG_USER + 0x9001)
#define ICONCTRLA_SetFrameless       (TAG_USER + 0x9020)
#define ICONCTRLA_GetFrameless       (TAG_USER + 0x9021)
#define ICONCTRLA_GetWidth           (TAG_USER + 0x9027)
#define ICONCTRLA_HasRealImage2      (TAG_USER + 0x902c)
#define ICONA_ErrorTagItem           (TAG_USER + 0x904b)
#endif

#define STR(s) ((CONST_STRPTR)(s))

static void print(const char *s)
{
    BPTR out = Output();
    LONG len = 0;
    const char *p = s;
    while (*p++) len++;
    Write(out, (CONST APTR)s, len);
}

static BOOL str_equal(const char *s1, const char *s2)
{
    while (*s1 && *s2)
    {
        if (*s1++ != *s2++)
            return FALSE;
    }

    return *s1 == *s2;
}

static BOOL write_file(CONST_STRPTR name)
{
    BPTR fh = Open(name, MODE_NEWFILE);
    if (!fh)
        return FALSE;

    Close(fh);
    return TRUE;
}

static STRPTR dup_string(const char *src)
{
    LONG len = 0;
    STRPTR copy;

    while (src[len] != '\0')
        len++;

    copy = (STRPTR)AllocMem(len + 1, MEMF_CLEAR);
    if (!copy)
        return NULL;

    CopyMem((APTR)src, copy, len);
    copy[len] = '\0';
    return copy;
}

static struct Image *alloc_icon_image(UWORD width, UWORD height, UWORD depth, UWORD pattern)
{
    struct Image *image;
    LONG words;
    LONG bytes;
    UWORD *data;
    LONG i;

    image = (struct Image *)AllocMem(sizeof(struct Image), MEMF_CLEAR);
    if (!image)
        return NULL;

    words = ((width + 15) / 16) * height * depth;
    bytes = words * 2;
    data = (UWORD *)AllocMem(bytes, MEMF_CHIP | MEMF_CLEAR);
    if (!data)
    {
        FreeMem(image, sizeof(struct Image));
        return NULL;
    }

    for (i = 0; i < words; i++)
        data[i] = pattern;

    image->Width = width;
    image->Height = height;
    image->Depth = depth;
    image->ImageData = data;
    image->PlanePick = 1;
    image->PlaneOnOff = 0;
    return image;
}

static int check(BOOL ok, const char *what)
{
    print(ok ? "OK: " : "FAIL: ");
    print(what);
    print("\n");
    return ok ? 0 : 1;
}

static BOOL has_type(struct DiskObject *icon, UBYTE type)
{
    return icon && icon->do_Type == type && icon->do_Gadget.GadgetRender;
}

/* the tags of GetIconTagList(), as the autodoc of icon.library V44 has them
 * (Directory Opus 5 takes its default disk icon that way) */
static int test_geticontags(void)
{
    struct TagItem tags[5];
    struct DiskObject *icon;
    LONG error = -1, fake = -1;
    int errors = 0;

    print("Test 4: GetIconTagList...\n");
    tags[0].ti_Tag = ICONA_ErrorCode;
    tags[0].ti_Data = (ULONG)&error;
    tags[1].ti_Tag = ICONGETA_IsDefaultIcon;
    tags[1].ti_Data = (ULONG)&fake;
    tags[2].ti_Tag = ICONGETA_GetDefaultType;
    tags[2].ti_Data = WBDISK;
    tags[3].ti_Tag = TAG_DONE;
    icon = GetIconTagList(NULL, tags);
    errors += check(has_type(icon, WBDISK) && error == 0 && fake, "the default icon of a type");
    if (icon)
        FreeDiskObject(icon);
    icon = GetIconTagList(STR("SYS:C/List"), tags);
    errors += check(has_type(icon, WBDISK), "the name does not count then");
    if (icon)
        FreeDiskObject(icon);

    tags[3].ti_Tag = ICONGETA_GetDefaultName;
    tags[3].ti_Data = (ULONG)"no_such_type";
    tags[4].ti_Tag = TAG_DONE;
    icon = GetIconTagList(NULL, tags);
    errors += check(has_type(icon, WBDISK) && error == 0, "a name without an icon falls back to the type");
    if (icon)
        FreeDiskObject(icon);
    tags[2].ti_Tag = TAG_IGNORE;
    icon = GetIconTagList(NULL, tags);
    errors += check(!icon && error == ERROR_OBJECT_NOT_FOUND && IoErr() == error, "without a type it is an error");
    if (icon)
        FreeDiskObject(icon);

    tags[3].ti_Tag = TAG_DONE;
    icon = GetIconTagList(STR("SYS:C/List"), tags);
    errors += check(!icon && error == ERROR_OBJECT_NOT_FOUND, "a file without an icon has none");
    if (icon)
        FreeDiskObject(icon);
    tags[3].ti_Tag = ICONGETA_FailIfUnavailable;
    tags[3].ti_Data = FALSE;
    error = fake = -1;
    icon = GetIconTagList(STR("SYS:"), tags);
    errors += check(has_type(icon, WBDISK) && error == 0 && fake, "or a default one, if asked for");
    if (icon)
    {
        PutDiskObject(STR("RAM:iconv44"), icon);
        FreeDiskObject(icon);
    }
    error = fake = -1;
    icon = GetIconTagList(STR("RAM:iconv44"), tags);
    errors += check(has_type(icon, WBDISK) && error == 0 && !fake, "an icon on the disk is no default one");
    if (icon)
        FreeDiskObject(icon);
    DeleteDiskObject(STR("RAM:iconv44"));
    return errors;
}

int main(void)
{
    int errors = 0;
    struct DiskObject *dobj;
    struct DiskObject *loaded;
    struct DiskObject *selected_icon;
    BPTR lock;
    STRPTR *tool_types;
    struct ColorRegister color;
    struct TagItem iconcontrol_tags[5];
    struct TagItem *bad_tag = NULL;
    LONG icon_error = 0;
    LONG width_value = 0;
    ULONG frameless_value = 0;
    LONG has_real_image2 = 0;
    struct Rectangle rect;
    struct BitMap bitmap;
    struct RastPort rp;
    PLANEPTR plane = NULL;
    struct Screen *screen = NULL;
    struct Window *window = NULL;
    struct DrawInfo *draw_info = NULL;
    struct NewScreen ns = {
        0, 0, 320, 200, 2,
        0, 1,
        0,
        CUSTOMSCREEN,
        NULL,
        (UBYTE *)"Icon Test Screen",
        NULL,
        NULL
    };
    struct NewWindow nw = {
        10, 10, 180, 90,
        0, 1,
        IDCMP_CLOSEWINDOW,
        WFLG_CLOSEGADGET | WFLG_DRAGBAR | WFLG_ACTIVATE,
        NULL,
        NULL,
        (UBYTE *)"Icon Test Window",
        NULL,
        NULL,
        50, 40, 280, 180,
        CUSTOMSCREEN
    };

    print("Testing icon.library DiskObject functions...\n");

    IconBase = (struct Library *)OpenLibrary(STR("icon.library"), 44);
    if (!IconBase)
    {
        print("FAIL: Could not open icon.library\n");
        return 20;
    }

    errors += test_geticontags();

    print("Test 5: IconControlA / LayoutIconA / GetIconRectangleA / DrawIconStateA...\n");
    selected_icon = GetDefDiskObject(WBTOOL);
    if (!selected_icon)
    {
        print("FAIL: could not allocate icon for control/layout tests\n");
        errors++;
    }
    else
    {
        selected_icon->do_Gadget.Width = 8;
        selected_icon->do_Gadget.Height = 8;
        selected_icon->do_Gadget.GadgetRender = (APTR)alloc_icon_image(8, 8, 1, 0xF0F0);
        selected_icon->do_Gadget.SelectRender = (APTR)alloc_icon_image(8, 8, 1, 0xFFFF);
        if (!selected_icon->do_Gadget.GadgetRender || !selected_icon->do_Gadget.SelectRender)
        {
            print("FAIL: could not allocate icon images\n");
            errors++;
        }
        else
        {
            iconcontrol_tags[0].ti_Tag = ICONCTRLA_SetFrameless;
            iconcontrol_tags[0].ti_Data = TRUE;
            iconcontrol_tags[1].ti_Tag = ICONCTRLA_GetFrameless;
            iconcontrol_tags[1].ti_Data = (ULONG)&frameless_value;
            iconcontrol_tags[2].ti_Tag = ICONCTRLA_GetWidth;
            iconcontrol_tags[2].ti_Data = (ULONG)&width_value;
            iconcontrol_tags[3].ti_Tag = ICONCTRLA_HasRealImage2;
            iconcontrol_tags[3].ti_Data = (ULONG)&has_real_image2;
            iconcontrol_tags[4].ti_Tag = TAG_DONE;
            iconcontrol_tags[4].ti_Data = 0;

            if (IconControlA(selected_icon, iconcontrol_tags) != 4 || !frameless_value || width_value != 8 || !has_real_image2)
            {
                print("FAIL: IconControlA did not report expected values\n");
                errors++;
            }
            else
            {
                print("OK: IconControlA applies and reports supported tags\n");
            }

            iconcontrol_tags[0].ti_Tag = ICONA_ErrorCode;
            iconcontrol_tags[0].ti_Data = (ULONG)&icon_error;
            iconcontrol_tags[1].ti_Tag = ICONA_ErrorTagItem;
            iconcontrol_tags[1].ti_Data = (ULONG)&bad_tag;
            iconcontrol_tags[2].ti_Tag = TAG_USER + 0x1234;
            iconcontrol_tags[2].ti_Data = 1;
            iconcontrol_tags[3].ti_Tag = TAG_DONE;
            iconcontrol_tags[3].ti_Data = 0;
            if (IconControlA(selected_icon, iconcontrol_tags) != 0 || icon_error == 0 || bad_tag != &iconcontrol_tags[2])
            {
                print("FAIL: IconControlA did not surface unsupported tag errors\n");
                errors++;
            }
            else
            {
                print("OK: IconControlA reports unsupported tags\n");
            }

            screen = OpenScreen(&ns);
            if (!screen)
            {
                print("FAIL: OpenScreen failed for icon layout test\n");
                errors++;
            }
            else
            {
                nw.Screen = screen;
                window = OpenWindow(&nw);
                draw_info = GetScreenDrawInfo(screen);
                if (!window || !draw_info)
                {
                    print("FAIL: OpenWindow/GetScreenDrawInfo failed for icon layout test\n");
                    errors++;
                }
                else
                {
                    if (!LayoutIconA(selected_icon, screen, NULL))
                    {
                        print("FAIL: LayoutIconA failed\n");
                        errors++;
                    }
                    else if (!GetIconRectangleA(window->RPort, selected_icon, STR("ICON"), &rect, NULL))
                    {
                        print("FAIL: GetIconRectangleA failed\n");
                        errors++;
                    }
                    else if ((rect.MaxX - rect.MinX + 1) < 32 || (rect.MaxY - rect.MinY + 1) < 18)
                    {
                        print("FAIL: GetIconRectangleA returned an unexpectedly small box\n");
                        errors++;
                    }
                    else
                    {
                        print("OK: LayoutIconA/GetIconRectangleA produce usable geometry\n");
                    }

                    DrawIconStateA(window->RPort, selected_icon, NULL, 20, 20, IDS_SELECTED, NULL);
                    if (ReadPixel(window->RPort, 22, 22) == 0)
                    {
                        print("FAIL: DrawIconStateA did not draw selected icon pixels\n");
                        errors++;
                    }
                    else
                    {
                        print("OK: DrawIconStateA renders selected icon state\n");
                    }
                }
            }

            if (draw_info)
                FreeScreenDrawInfo(screen, draw_info);
            if (window)
                CloseWindow(window);
            if (screen)
                CloseScreen(screen);
        }
        FreeDiskObject(selected_icon);
    }

    print("Test 6: ChangeToSelectedIconColor...\n");
    color.red = 10;
    color.green = 20;
    color.blue = 30;
    ChangeToSelectedIconColor(&color);
    if (color.red <= 10 || color.green <= 20 || color.blue <= 30)
    {
        print("FAIL: ChangeToSelectedIconColor did not brighten the color\n");
        errors++;
    }
    else
    {
        print("OK: ChangeToSelectedIconColor brightens the color\n");
    }

    print("Test 7: GetIconRectangleA with off-screen RastPort...\n");
    plane = AllocRaster(64, 32);
    if (!plane)
    {
        print("FAIL: AllocRaster failed for icon rectangle test\n");
        errors++;
    }
    else
    {
        InitBitMap(&bitmap, 1, 64, 32);
        bitmap.Planes[0] = plane;
        InitRastPort(&rp);
        rp.BitMap = &bitmap;

        loaded = GetDefDiskObject(WBPROJECT);
        if (!loaded)
        {
            print("FAIL: GetDefDiskObject(WBPROJECT) failed for rectangle probe\n");
            errors++;
        }
        else if (!GetIconRectangleA(&rp, loaded, STR("AB"), &rect, NULL))
        {
            print("FAIL: GetIconRectangleA failed on off-screen RastPort\n");
            errors++;
        }
        else if (rect.MaxX <= rect.MinX || rect.MaxY <= rect.MinY)
        {
            print("FAIL: GetIconRectangleA returned degenerate geometry\n");
            errors++;
        }
        else
        {
            print("OK: GetIconRectangleA works with off-screen RastPorts\n");
        }
        FreeDiskObject(loaded);
        FreeRaster(plane, 64, 32);
    }

    DeleteFile(STR("T:phase78t_tool"));
    DeleteFile(STR("T:phase78t_project"));
    lock = Lock(STR("T:phase78t_drawer"), ACCESS_READ);
    if (lock)
    {
        UnLock(lock);
        DeleteFile(STR("T:phase78t_drawer"));
    }

    CloseLibrary(IconBase);

    if (errors == 0)
    {
        print("PASS: icon/iconv44 all tests passed\n");
        return 0;
    }

    print("FAIL: icon/iconv44 had errors\n");
    return 20;
}
