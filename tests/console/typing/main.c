/*
 * Test: console/typing
 *
 * How fast the scenario step `type` types: the time from one key going down to
 * the next and how long each is held, by the time stamps of the key messages,
 * in frames (with an argument: in milliseconds).  Ends with the second Return.
 */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <inline/intuition.h>
#include <stdio.h>

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;
struct IntuitionBase *IntuitionBase;

#define MAX_KEYS 64

static struct { UWORD code; ULONG ms; } keys[MAX_KEYS];

int main(int argc, char **argv)
{
    struct NewWindow nw = { 20, 20, 300, 60, 0, 1, IDCMP_RAWKEY,
        WFLG_ACTIVATE | WFLG_DRAGBAR | WFLG_DEPTHGADGET, NULL, NULL,
        (UBYTE *)"Typing", NULL, NULL, 0, 0, 0, 0, WBENCHSCREEN };
    struct Window *w;
    struct IntuiMessage *m;
    ULONG secs0 = 0;
    int n = 0, i, k, returns = 0, done = 0;
    int raw = argc > 1;                 /* any argument: milliseconds */

    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 37);
    if (!IntuitionBase || !(w = OpenWindow(&nw)))
        return 20;
    printf("Waiting for keys\n");
    fflush(stdout);
    while (!done) {
        WaitPort(w->UserPort);
        while ((m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
            if (m->Class == IDCMP_RAWKEY && n < MAX_KEYS) {
                if (!n)
                    secs0 = m->Seconds;
                keys[n].code = m->Code;
                keys[n++].ms = (m->Seconds - secs0) * 1000 + m->Micros / 1000;
                returns += m->Code == (0x44 | IECODE_UP_PREFIX);
                done = returns == 2 || n == MAX_KEYS;
            }
            ReplyMsg((struct Message *)m);
        }
    }
    /* key: from the last one's press to this one's, held for */
    for (i = 0, k = -1; i < n; i++) {
        ULONG next = 0;
        int j;
        if (keys[i].code & IECODE_UP_PREFIX)
            continue;
        for (j = i + 1; j < n; j++)
            if (keys[j].code == (keys[i].code | IECODE_UP_PREFIX)) {
                next = keys[j].ms - keys[i].ms;
                break;
            }
        if (raw)
            printf("key %02x: after %ld ms, held %ld ms\n", keys[i].code,
                   k < 0 ? 0L : (long)(keys[i].ms - keys[k].ms), (long)next);
        else
            printf("key %02x: after %ld, held %ld\n", keys[i].code,
                   k < 0 ? 0L : (long)(keys[i].ms - keys[k].ms + 10) / 20, (long)(next + 10) / 20);
        k = i;
    }
    CloseWindow(w);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
