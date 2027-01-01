/*
 * Probe (Task S1): SysBase->ResourceList - which resources there are, in which
 * order, and the fields that programs such as SysInfo list: type, priority,
 * lib_Flags, the size of the jump table, version, revision, IdString.
 *
 * Left out by name: uae.resource (the emulator's), and FileSystem.resource and
 * battmem.resource, which lxa does not have yet (roadmap Phase 284), as it
 * does not have the second keymap, usa1.
 * keymap.resource is a Node and a List without the fields of a library.
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/libraries.h>
#include <devices/keymap.h>
#include <clib/exec_protos.h>
#include <inline/exec.h>
#include "probe.h"

extern struct ExecBase *SysBase;

static BOOL same(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}

static void text(const char *s)
{
    if (!s) {
        probe_s("NULL");
        return;
    }
    probe_ch('"');
    for (; *s; s++) {
        if (*s == '\r')
            probe_s("\\r");
        else if (*s == '\n')
            probe_s("\\n");
        else
            probe_ch(*s);
    }
    probe_ch('"');
}

int main(void)
{
    static const char *const absent[] = { "uae.resource", "FileSystem.resource", "battmem.resource" };
    struct Node *n, *m;
    int i;

    P_SECTION("SysBase->ResourceList");
    P_LONG("lh_Type", SysBase->ResourceList.lh_Type);
    for (n = SysBase->ResourceList.lh_Head; n->ln_Succ; n = n->ln_Succ) {
        struct Library *l = (struct Library *)n;

        for (i = 0; i < 3 && !same(n->ln_Name, absent[i]); i++)
            ;
        if (i < 3)
            continue;
        probe_s(n->ln_Name);
        probe_s(": type ");
        probe_dec(n->ln_Type);
        probe_s(", pri ");
        probe_dec(n->ln_Pri);
        if (same(n->ln_Name, "keymap.resource")) {
            probe_ch('\n');
            for (m = ((struct KeyMapResource *)n)->kr_List.lh_Head; m->ln_Succ; m = m->ln_Succ)
                if (!same(m->ln_Name, "usa1"))
                    P_STR("  keymap", m->ln_Name);
            continue;
        }
        probe_s(", flags ");
        probe_hex(l->lib_Flags, 2);
        probe_s(", NegSize ");
        probe_dec(l->lib_NegSize);
        probe_s(", version ");
        probe_dec(l->lib_Version);
        probe_ch('.');
        probe_dec(l->lib_Revision);
        probe_s(", IdString ");
        text((char *)l->lib_IdString);
        probe_ch('\n');
    }
    return 0;
}
