/*
 * Probe: subclasses of propgclass and strgclass see the OM_NOTIFY that their superclass
 * sends: while the knob is dragged, at its release, and with Return.
 */
#include "reqgad.h"
#include <intuition/classes.h>
#include <intuition/classusr.h>
#include <intuition/gadgetclass.h>
#include <utility/tagitem.h>

static volatile WORD g_told, g_last;    /* notifications, and those that are final */
static volatile ULONG g_tags[2];
static volatile WORD g_id;

static ULONG dispatch(register struct IClass *cl __asm("a0"), register Object *o __asm("a2"), register Msg msg __asm("a1"))
{
    if (msg->MethodID == OM_NOTIFY) {
        struct opUpdate *u = (struct opUpdate *)msg;
        struct TagItem *t;

        g_told++;
        g_last += !(u->opu_Flags & OPUF_INTERIM);
        for (t = u->opu_AttrList; t && t->ti_Tag != TAG_END; t++)
            if (t->ti_Tag == GA_ID)
                g_id = t->ti_Data;
            else if (t->ti_Tag == PGA_Top || t->ti_Tag == STRINGA_TextVal)
                g_tags[t->ti_Tag == STRINGA_TextVal]++;
    }
    return CallHookPkt(&cl->cl_Super->cl_Dispatcher, o, msg);
}

static void say(const char *what)
{
    printf("  %s: notified %d, final %d, PGA_Top %d, STRINGA_TextVal %d, GA_ID %d\n", what, g_told > 0, g_last, g_tags[0] > 0,
           (int)g_tags[1], g_id);
    g_told = g_last = g_id = 0;
    g_tags[0] = g_tags[1] = 0;
}

int main(void)
{
    static const char *const super[] = { "propgclass", "strgclass" };
    WORD i;

    if (!setup())
        return 20;
    for (i = 0; i < 2; i++) {
        struct IClass *cl = MakeClass(NULL, (STRPTR)super[i], NULL, 0, 0);
        struct Gadget *g;

        cl->cl_Dispatcher.h_Entry = (ULONG (*)())dispatch;
        g = (struct Gadget *)NewObject(cl, NULL, GA_ID, 7 + i, GA_Left, 100, GA_Top, 40, GA_Width, 60, GA_Height, 14,
                                       i ? STRINGA_TextVal : PGA_Total, i ? (ULONG)"text" : 20, i ? TAG_IGNORE : PGA_Visible, 5,
                                       i ? TAG_IGNORE : PGA_Freedom, FREEHORIZ, i ? TAG_IGNORE : PGA_NewLook, TRUE,
                                       GA_RelVerify, TRUE, TAG_END);
        printf("%s\n", super[i]);
        ActivateWindow(g_a);
        Delay(5);
        AddGList(g_a, g, -1, 1, NULL);
        RefreshGList(g, g_a, NULL, 1);
        move(g_a->LeftEdge + 105, g_a->TopEdge + 46, 0);
        button(IECODE_LBUTTON);
        say("pressed");
        move(g_a->LeftEdge + 125, g_a->TopEdge + 46, IEQUALIFIER_LEFTBUTTON);
        say("moved");
        button(LUP);
        say("released");
        event(IECLASS_RAWKEY, 0x44, 0, 0, 0);
        finish_events();
        say("Return");
        RemoveGList(g_a, g, 1);
        DisposeObject(g);
        printf("  class freed %d\n", FreeClass(cl) != 0);
    }
    cleanup();
    printf("end\n");
    return 0;
}
