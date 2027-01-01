/*
 * FindBoards: the expansion boards that the machine has, and one that is only a description.
 *
 * Returns 10 if FindConfigDev() does not find each board by its numbers.
 *
 * (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */
#include <exec/types.h>
#include <libraries/configregs.h>
#include <libraries/configvars.h>

#include <clib/exec_protos.h>
#include <clib/expansion_protos.h>

#include "../check.h"

/* numbers that no maker has */
#define MAKER   65000
#define PRODUCT 77

struct Library *ExpansionBase;

static int list_boards(void)
{
    struct ConfigDev *before = NULL, *board;
    int n = 0;

    while ((board = FindConfigDev(before, -1, -1)))
    {
        UWORD maker = board->cd_Rom.er_Manufacturer;
        UBYTE product = board->cd_Rom.er_Product;

        printf("maker %u, product %u: %lu bytes at %08lx, %s\n", maker, product, (unsigned long)board->cd_BoardSize,
               (unsigned long)board->cd_BoardAddr, board->cd_Flags & CDF_CONFIGME ? "no driver yet" : "in use");
        if (FindConfigDev(before, maker, product) != board)
            check_text("  found by its numbers", "no", "yes");
        before = board;
        n++;
    }
    return n;
}

int main(void)
{
    struct ConfigDev *extra;
    int boards;

    ExpansionBase = OpenLibrary((STRPTR)"expansion.library", 37);
    if (!ExpansionBase)
        return 20;
    boards = list_boards();
    extra = AllocConfigDev();
    if (extra)
    {
        extra->cd_Rom.er_Manufacturer = MAKER;
        extra->cd_Rom.er_Product = PRODUCT;
        check_true("none like the new one", !FindConfigDev(NULL, MAKER, PRODUCT));
        AddConfigDev(extra);
        check("boards with it", list_boards(), boards + 1);
        check_true("found", FindConfigDev(NULL, MAKER, PRODUCT) == extra);
        check_true("not as another product", !FindConfigDev(NULL, MAKER, PRODUCT + 1));
        RemConfigDev(extra);
        check("boards without it", list_boards(), boards);
        FreeConfigDev(extra);
    }
    else
        g_rc = 20;
    CloseLibrary(ExpansionBase);
    return g_rc;
}
