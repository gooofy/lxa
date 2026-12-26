/*
 * Probe (Phase 258): the public fields of a FileRequester right after
 * AllocAslRequest() and AllocFileRequest(), and after an AslRequest() that
 * cannot open its font.
 */
#include <exec/types.h>
#include <dos/dos.h>
#include <graphics/text.h>
#include <libraries/asl.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/asl_protos.h>
#include "probe.h"

struct Library *AslBase;

static void string(const char *name, const UBYTE *s)
{
    probe_s(name);
    probe_s(" = ");
    if (s) {
        probe_ch('[');
        probe_s((const char *)s);
        probe_ch(']');
    } else
        probe_s("NULL");
    probe_ch('\n');
}

static void dump(const char *name, struct FileRequester *fr)
{
    P_SECTION(name);
    if (!fr) {
        probe_s("(NULL)\n");
        return;
    }
    string("fr_File", (UBYTE *)fr->fr_File);
    string("fr_Drawer", (UBYTE *)fr->fr_Drawer);
    string("fr_Pattern", (UBYTE *)fr->fr_Pattern);
    P_LONG("fr_LeftEdge", fr->fr_LeftEdge);
    P_LONG("fr_TopEdge", fr->fr_TopEdge);
    P_LONG("fr_Width", fr->fr_Width);
    P_LONG("fr_Height", fr->fr_Height);
    P_LONG("fr_NumArgs", fr->fr_NumArgs);
    P_HEX("fr_ArgList", (ULONG)fr->fr_ArgList);
    P_HEX("fr_UserData", (ULONG)fr->fr_UserData);
}

int main(void)
{
    static struct TextAttr ta = { (STRPTR)"nosuch.font", 8, 0, 0 };
    static char file[] = "a file", drawer[] = "a drawer";
    struct FileRequester *fr;
    LONG ok, err;

    AslBase = OpenLibrary((STRPTR)"asl.library", 38);
    if (!AslBase)
        return 20;

    fr = AllocAslRequestTags(ASL_FileRequest, TAG_END);
    dump("defaults", fr);
    FreeAslRequest(fr);

    fr = AllocAslRequest(ASL_FileRequest, NULL);
    dump("no tag list", fr);
    FreeAslRequest(fr);

    fr = AllocFileRequest();
    dump("AllocFileRequest", fr);
    FreeFileRequest(fr);

    fr = AllocAslRequestTags(ASL_FileRequest,
        ASLFR_InitialFile, (ULONG)file, ASLFR_InitialDrawer, (ULONG)drawer, ASLFR_InitialPattern, (ULONG)"#?.c",
        ASLFR_InitialLeftEdge, -5, ASLFR_InitialTopEdge, 6, ASLFR_InitialWidth, 7, ASLFR_InitialHeight, 8,
        ASLFR_UserData, 0x1234, ASLFR_DoMultiSelect, TRUE, TAG_END);
    file[0] = drawer[0] = 'A';      /* the requester has copies */
    dump("tags", fr);

    SetIoErr(-1);
    ok = AslRequestTags(fr, ASLFR_TextAttr, (ULONG)&ta, ASLFR_InitialFile, (ULONG)"other",
                        ASLFR_InitialWidth, 400, ASLFR_UserData, 0x5678, TAG_END);
    err = IoErr();
    dump("a font that is not there", fr);
    P_LONG("AslRequest", ok);
    P_LONG("IoErr", err);
    FreeAslRequest(fr);

    fr = AllocAslRequestTags(ASL_FileRequest, ASLFR_InitialFile, 0, ASLFR_InitialDrawer, 0,
                             ASLFR_InitialPattern, 0, TAG_END);
    dump("NULL strings", fr);
    FreeAslRequest(fr);

    P_SECTION("other calls");
    P_HEX("AllocAslRequest of an unknown type", (ULONG)AllocAslRequest(17, NULL));
    FreeAslRequest(NULL);
    FreeFileRequest(NULL);
    probe_s("freed NULL\n");
    CloseLibrary(AslBase);
    return 0;
}
