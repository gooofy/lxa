/*
 * Test (Task S25): ACTION_DISK_INFO without a structure must not keep the window.
 * With WAIT the window stays after the last Close(), and the user closes it.  3.1 writes
 * the structure to address 0 then, so this is no probe.
 */
#include <exec/types.h>
#include <exec/io.h>
#include <dos/dosextens.h>
#include <clib/exec_protos.h>
#include <inline/exec.h>
#include "../../probes/dos/conopen.h"

int main(void)
{
    BPTR con;
    struct MsgPort *port;
    struct Window *w;

    if (!open_intuition())
        return 20;
    note_windows();
    con = Open((STRPTR)"CON:10/20/300/100/T/WAIT/CLOSE", MODE_NEWFILE);
    if (!con)
        return 20;
    Write(con, (APTR)"x\n", 2);
    port = ((struct FileHandle *)BADDR(con))->fh_Type;
    DoPkt(port, ACTION_DISK_INFO, 0, 0, 0, 0, 0);
    Close(con);
    Delay(3);
    w = new_window();
    if (!w) {
        probe_s("FAIL: the window did not wait for the user\n");
        return 20;
    }
    click_close(w);
    Delay(10);
    if (new_window()) {
        probe_s("FAIL: the user cannot close the window\n");
        return 20;
    }
    probe_s("PASS\n");
    return 0;
}
