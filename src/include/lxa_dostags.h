#ifndef LXA_DOSTAGS_H
#define LXA_DOSTAGS_H

#include <utility/tagitem.h>

/* A tag of lxa's own for SystemTagList(), from Run: the console
 * (pr_ConsoleTask) of the new process when its input is NIL:. */
#define LXA_SYS_ConsoleTask (TAG_USER + 0x4c584101)

/* CreateNewProc(): cli_DefaultStack in bytes, when it is not the process's own stack */
#define LXA_NP_DefaultStack (TAG_USER + 0x4c584102)

#endif
