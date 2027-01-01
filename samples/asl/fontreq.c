/*
 * FontReq: asks for a font and prints both descriptions of it that the requester has.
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
    struct FontRequester *req;
    int rc = 20;

    AslBase = OpenLibrary((STRPTR)"asl.library", 38);       /* fo_TAttr */
    if (!AslBase)
        return rc;
    req = AllocAslRequestTags(ASL_FontRequest,
                              ASLFO_TitleText, (ULONG)"Font for the List",
                              ASLFO_InitialName, (ULONG)"topaz.font",
                              ASLFO_InitialSize, 9,
                              TAG_END);
    if (req)
    {
        printf("requester allocated\n");
        if (AslRequest(req, NULL))
        {
            printf("fo_Attr: [%s] size %d style %d flags $%02x\n", req->fo_Attr.ta_Name, req->fo_Attr.ta_YSize,
                   req->fo_Attr.ta_Style, req->fo_Attr.ta_Flags);
            printf("fo_TAttr: [%s] size %d style %d flags $%02x\n", req->fo_TAttr.tta_Name, req->fo_TAttr.tta_YSize,
                   req->fo_TAttr.tta_Style, req->fo_TAttr.tta_Flags);
        }
        else
            printf("no font\n");
        FreeAslRequest(req);
        rc = 0;
    }
    CloseLibrary(AslBase);
    return rc;
}
