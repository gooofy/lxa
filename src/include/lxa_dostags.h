#ifndef LXA_DOSTAGS_H
#define LXA_DOSTAGS_H

#include <utility/tagitem.h>

/* A tag of lxa's own for SystemTagList(), from Run: the console
 * (pr_ConsoleTask) of the new process when its input is NIL:. */
#define LXA_SYS_ConsoleTask (TAG_USER + 0x4c584101)

/* CreateNewProc(): cli_DefaultStack in bytes, when it is not the process's own stack */
#define LXA_NP_DefaultStack (TAG_USER + 0x4c584102)
/* what becomes of NP_Arguments in the buffer of the child's Input() */
#define LXA_NP_ArgsRead     (TAG_USER + 0x4c584103)
#define LXA_ARGS_INPUT      0       /* the child reads them there (default) */
#define LXA_ARGS_READ       1       /* they have been read (System()'s shell) */
#define LXA_ARGS_NOT_INPUT  2       /* the buffer is left alone */
/* cli_Background, else DOSTRUE */
#define LXA_NP_Background   (TAG_USER + 0x4c584104)

/* before the lines that SYS:System/Shell gets as its arguments: it goes on with its
 * input when they have been run (Execute()) */
#define LXA_SHELL_THEN_INPUT    "\001"

/* Lines without a command, which System() does not run.  A carriage return is a character
 * like any other (probe dos/sysempty). */
static inline BOOL lxa_nothing_to_run(const char *lines)
{
    while (*lines == ' ' || *lines == '\t' || *lines == '\n')
        lines++;
    return !*lines;
}

#endif
