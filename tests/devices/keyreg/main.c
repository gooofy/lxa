/*
 * KeyReg - the keyboard as programs read it from the hardware: CIA-A's
 * serial data register at 0xBFEC01 (Phase 281).  KickPascal's 3D demo ends
 * when it reads the code of Escape there.
 *
 * The scenario interactive/keyreg.yaml presses keys on the machine's own
 * keyboard (`hold`), the register's values are printed in the order they
 * appeared.
 */
#include <exec/types.h>
#include <exec/io.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <clib/exec_protos.h>
#include <clib/alib_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <stdio.h>
#include <string.h>

#define ESC_UP 0x74

struct IntuitionBase *IntuitionBase = NULL;

static volatile UBYTE *volatile sdr;    /* of CIA-A */
static volatile UBYTE *volatile cra;
static UBYTE seen[64];

/* what the register shows until Escape is released */
static void watch(const char *label)
{
    struct DateStamp start, now;
    UBYTE last = *sdr;
    WORD n = 0, i;

    printf("%s\n", label);
    fflush(stdout);
    DateStamp(&start);
    do {
        UBYTE v = *sdr;

        if (v != last && n < (WORD)sizeof(seen))
            seen[n++] = last = v;
        DateStamp(&now);
    } while (last != ESC_UP && now.ds_Minute - start.ds_Minute < 3);
    Delay(25);
    printf("seen:");
    for (i = 0; i < n; i++)
        printf(" %02x", seen[i]);
    printf("\nlater: %02x\n", *sdr);
}

int main(void)
{
    struct IOStdReq *io = (struct IOStdReq *)CreateIORequest(CreateMsgPort(), sizeof(struct IOStdReq));
    struct InputEvent ie;

    /* on lxa the keys come from the window that shows a screen */
    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 0);
    OpenWorkBench();

    sdr = (volatile UBYTE *)0xbfec01;
    cra = (volatile UBYTE *)0xbfee01;
    printf("no key pressed yet: %02x\n", *sdr);

    if (OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)io, 0))
        return 20;
    memset(&ie, 0, sizeof(ie));
    ie.ie_Class = IECLASS_RAWKEY;
    ie.ie_Code = 0x33;
    io->io_Command = IND_WRITEEVENT;
    io->io_Data = (APTR)&ie;
    io->io_Length = sizeof(ie);
    DoIO((struct IORequest *)io);
    ie.ie_Code |= IECODE_UP_PREFIX;
    DoIO((struct IORequest *)io);
    printf("after a key written to input.device: %02x\n", *sdr);
    CloseDevice((struct IORequest *)io);

    watch("READY 1");

    /* the handshake a program does itself changes nothing */
    *cra |= 0x40;
    printf("serial port on output: %02x\n", *sdr);
    *cra &= ~0x40;
    printf("back on input: %02x\n", *sdr);
    *sdr = 0x5a;
    printf("after writing 5a: %02x\n", *sdr);

    watch("READY 2");
    printf("DONE\n");
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
