/*
 * lxa_aslfr.h - the file requester of lxa's asl.library (lxa_aslfr.c),
 * and what it shares with lxa_asl.c.
 */
#ifndef LXA_ASLFR_H
#define LXA_ASLFR_H

#include <exec/types.h>
#include <intuition/intuition.h>
#include <libraries/locale.h>
#include <utility/hooks.h>
#include <utility/tagitem.h>
#include <workbench/startup.h>

/* The function of ASLFR_HookFunc; its arguments are on the stack. */
typedef ULONG (*asl_hookfunc_t)(ULONG mask, APTR object, APTR fr);

/* Internal FileRequester structure - public prefix matches NDK FileRequester. */
struct LXAFileRequester
{
    UBYTE         fr_Reserved0[4];
    STRPTR        fr_File;          /* Contents of File gadget on exit */
    STRPTR        fr_Drawer;        /* Contents of Drawer gadget on exit */
    UBYTE         fr_Reserved1[10];
    WORD          fr_LeftEdge;      /* Coordinates of requester on exit */
    WORD          fr_TopEdge;
    WORD          fr_Width;
    WORD          fr_Height;
    UBYTE         fr_Reserved2[2];
    LONG          fr_NumArgs;       /* Number of files selected */
    struct WBArg *fr_ArgList;       /* List of files selected */
    APTR          fr_UserData;      /* You can store your own data here */
    UBYTE         fr_Reserved3[8];
    STRPTR        fr_Pattern;       /* Contents of Pattern gadget on exit */

    /* private: the tag state (ASLFR_*) */
    STRPTR        fr_Title;
    STRPTR        fr_OkText;
    STRPTR        fr_CancelText;
    struct Window *fr_Window;
    struct Screen *fr_Screen;
    STRPTR        fr_PubScreenName;
    struct TextAttr *fr_TextAttr;
    struct Locale *fr_Locale;
    struct Hook  *fr_IntuiMsgFunc;
    struct Hook  *fr_FilterFunc;
    asl_hookfunc_t fr_HookFunc;
    STRPTR        fr_RejectPattern; /* parsed by the program (NoCase) */
    STRPTR        fr_AcceptPattern;
    ULONG         fr_Flags1;        /* FRF_*, ASLFR_Flags1 and its tags */
    ULONG         fr_Flags2;
    BOOL          fr_SleepWindow;
};

/* lxa_asl.c */
STRPTR asl_strdup(CONST_STRPTR str);    /* NULL gives an empty string */
void asl_strfree(STRPTR str);

/* lxa_aslfr.c */
BOOL fr_init(struct LXAFileRequester *fr);      /* AllocAslRequest()'s defaults */
void fr_cleanup(struct LXAFileRequester *fr);
void fr_parse_tags(struct LXAFileRequester *fr, struct TagItem *tags);
BOOL fr_request(struct LXAFileRequester *fr);

#endif
