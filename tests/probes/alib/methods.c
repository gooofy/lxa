/*
 * Probe: amiga.lib DoMethod(), DoSuperMethod(), CoerceMethod(), the same with A,
 * and SetSuperAttrs(): which class gets what, messages of 0 to 5 longs behind
 * the method, NULL for the object, its class, the class or the superclass, registers.
 */
#include <intuition/classes.h>
#include <intuition/classusr.h>
#include <intuition/intuition.h>
#include <utility/tagitem.h>
#include <clib/intuition_protos.h>
#include <inline/intuition.h>
#include "alibprobe.h"

struct IntuitionBase *IntuitionBase = NULL;

#define METHOD 0x80001234

static ULONG calls, words[6], tags[4], third;
static APTR message, object;
static struct IClass *which;

static ULONG dispatch(struct IClass *cl, Object *obj, ULONG *msg)
{
    int i;

    if (msg[0] != METHOD && msg[0] != OM_SET)
        return DoSuperMethodA(cl, obj, (Msg)msg);
    calls++;
    which = cl;
    object = obj;
    message = msg;
    for (i = 0; i < 6; i++)
        words[i] = msg[0] == OM_SET && i > 2 ? 0 : msg[i];
    if (msg[0] == OM_SET) {
        for (i = 0; i < 4; i++)
            tags[i] = ((ULONG *)msg[1])[i];
        third = ((ULONG *)msg[1])[4];
    }
    return 0x600d600d;
}

static struct IClass *base, *derived;
static struct IClass top;               /* has no superclass */
static ULONG classless[2];              /* the class of an object, NULL, and the object behind it */

static void show(const char *label, ULONG result, int n)
{
    int i;

    probe_s(label);
    probe_s(" = ");
    probe_hex(result, 8);
    if (calls != 1) {
        probe_s(", calls ");
        probe_dec(calls);
    } else {
        probe_s(which == derived ? ", class" : which == base ? ", superclass" : ", ANOTHER CLASS");
        for (i = 0; i <= n; i++) {
            probe_s(i ? ", " : ": ");
            probe_hex(words[i], 8);
        }
    }
    probe_ch('\n');
    calls = 0;
}

int main(void)
{
    static ULONG msg[3] = {METHOD, 7, 8};
    Object *obj;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 37);
    base = MakeClass(NULL, (STRPTR)"rootclass", NULL, 0, 0);
    derived = MakeClass(NULL, NULL, base, 4, 0);
    P_BOOL("classes", base && derived);
    base->cl_Dispatcher.h_Entry = derived->cl_Dispatcher.h_Entry = (ULONG (*)())HookEntry;
    base->cl_Dispatcher.h_SubEntry = derived->cl_Dispatcher.h_SubEntry = (ULONG (*)())dispatch;
    obj = NewObject(derived, NULL, TAG_DONE);
    P_NULL("object", obj);

    P_SECTION("DoMethod");
    show("0 arguments", DoMethod(obj, METHOD), 0);
    show("1", DoMethod(obj, METHOD, 1), 1);
    show("2", DoMethod(obj, METHOD, 1, 2), 2);
    show("3", DoMethod(obj, METHOD, 1, 2, 3), 3);
    show("5", DoMethod(obj, METHOD, 1, 2, 3, 4, 5), 5);
    show("registers", kept_call((APTR)DoMethod, (ULONG)obj, METHOD, 1, 2), 2);
    kept("DoMethod");
    show("no object", DoMethod(NULL, METHOD, 1), 0);
    show("object without a class", kept_call((APTR)DoMethod, (ULONG)&classless[1], METHOD, 1, 0), 0);
    kept("DoMethod");

    P_SECTION("DoMethodA");
    show("message", kept_call((APTR)DoMethodA, (ULONG)obj, (ULONG)msg, 0, 0), 2);
    kept("DoMethodA");
    P_BOOL("is the message itself", message == msg && object == obj);
    show("no object", DoMethodA(NULL, (Msg)msg), 0);
    show("object without a class", DoMethodA((Object *)&classless[1], (Msg)msg), 0);

    P_SECTION("DoSuperMethod");
    show("0 arguments", DoSuperMethod(derived, obj, METHOD), 0);
    show("3", DoSuperMethod(derived, obj, METHOD, 1, 2, 3), 3);
    show("registers", kept_call((APTR)DoSuperMethod, (ULONG)derived, (ULONG)obj, METHOD, 1), 1);
    kept("DoSuperMethod");
    show("no object", DoSuperMethod(derived, NULL, METHOD), 0);
    show("no class", DoSuperMethod(NULL, obj, METHOD), 0);
    show("class without a superclass", DoSuperMethod(&top, obj, METHOD), 0);

    P_SECTION("DoSuperMethodA");
    show("message", kept_call((APTR)DoSuperMethodA, (ULONG)derived, (ULONG)obj, (ULONG)msg, 0), 2);
    kept("DoSuperMethodA");
    P_BOOL("is the message itself", message == msg && object == obj);
    show("no object", DoSuperMethodA(derived, NULL, (Msg)msg), 0);
    show("no class", DoSuperMethodA(NULL, obj, (Msg)msg), 0);
    show("class without a superclass", DoSuperMethodA(&top, obj, (Msg)msg), 0);

    P_SECTION("CoerceMethod");
    show("0 arguments", CoerceMethod(derived, obj, METHOD), 0);
    show("3, as the superclass", CoerceMethod(base, obj, METHOD, 1, 2, 3), 3);
    show("registers", kept_call((APTR)CoerceMethod, (ULONG)base, (ULONG)obj, METHOD, 1), 1);
    kept("CoerceMethod");
    show("no object", CoerceMethod(derived, NULL, METHOD), 0);
    show("no class", CoerceMethod(NULL, obj, METHOD), 0);

    P_SECTION("CoerceMethodA");
    show("message", kept_call((APTR)CoerceMethodA, (ULONG)base, (ULONG)obj, (ULONG)msg, 0), 2);
    kept("CoerceMethodA");
    P_BOOL("is the message itself", message == msg && object == obj);
    show("no object", CoerceMethodA(derived, NULL, (Msg)msg), 0);
    show("no class", CoerceMethodA(NULL, obj, (Msg)msg), 0);

    P_SECTION("SetSuperAttrs");
    show("two tags", SetSuperAttrs(derived, obj, TAG_USER + 1, 10, TAG_USER + 2, 20, TAG_DONE), 0);
    P_HEX("tag", tags[0]);
    P_LONG("value", tags[1]);
    P_HEX("tag", tags[2]);
    P_LONG("value", tags[3]);
    P_LONG("end", third);
    P_HEX("ops_GInfo", words[2]);
    show("registers", kept_call((APTR)SetSuperAttrs, (ULONG)derived, (ULONG)obj, TAG_DONE, 0), 0);
    kept("SetSuperAttrs");
    show("no object", SetSuperAttrs(derived, NULL, TAG_DONE), 0);
    show("no class", SetSuperAttrs(NULL, obj, TAG_DONE), 0);

    DisposeObject(obj);
    P_BOOL("FreeClass", FreeClass(derived) && FreeClass(base));
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
