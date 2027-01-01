/*
 * FileReq: asks for a file in C: and prints the user's choice.
 *
 * For the tests: a place of 0,0 counts, and the height is more than a PAL Workbench has.
 *
 * (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */
#include <exec/types.h>
#include <libraries/asl.h>
#include <utility/tagitem.h>

#include <clib/asl_protos.h>
#include <clib/exec_protos.h>

#include <stdio.h>

struct Library *AslBase;

int main(void)
{
    struct FileRequester *req = NULL;

    AslBase = OpenLibrary((STRPTR)"asl.library", 37);
    if (AslBase)
        req = AllocAslRequestTags(ASL_FileRequest, TAG_END);
    if (req)
    {
        if (AslRequestTags(req,
                           ASLFR_TitleText, (ULONG)"Which command?",
                           ASLFR_InitialLeftEdge, 0,
                           ASLFR_InitialTopEdge, 0,
                           ASLFR_InitialWidth, 344,
                           ASLFR_InitialHeight, 300,
                           ASLFR_InitialDrawer, (ULONG)"C:",
                           ASLFR_InitialFile, (ULONG)"Type",
                           ASLFR_PositiveText, (ULONG)"Take it",
                           ASLFR_NegativeText, (ULONG)"Leave",
                           TAG_END))
            printf("drawer [%s] file [%s] args %ld\n", req->fr_Drawer, req->fr_File, (long)req->fr_NumArgs);
        else
            printf("nothing chosen\n");
        FreeAslRequest(req);
    }
    if (AslBase)
        CloseLibrary(AslBase);
    return req ? 0 : 20;
}
