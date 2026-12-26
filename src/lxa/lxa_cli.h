#ifndef LXA_CLI_H
#define LXA_CLI_H

/*
 * The lxa program on the command line (Phase 276): which program is meant,
 * Ctrl-C and SIGTERM, the exit code.  liblxa uses none of it: there are no
 * signals of its own and no exit code.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* lxa's own exit codes, those of a Unix shell; 125 is also
 * LXA_EXIT_UNIMPLEMENTED.  A signal is 128 + its number, as there. */
#define LXA_EXIT_FAILED     125     /* options, configuration, ROM */
#define LXA_EXIT_NO_PROGRAM 126     /* the file is no Amiga program */
#define LXA_EXIT_NOT_FOUND  127
#define LXA_EXIT_CRASHED    139     /* as after SIGSEGV */

/* The Amiga name of the program the user means; false (and a message) when
 * there is none. */
bool lxa_cli_find_program(const char *arg, char *name, size_t size);

/* Ctrl-C is a break for the Amiga program; a second one ends lxa when the
 * first has had no effect.  SIGTERM and SIGHUP end it. */
void lxa_cli_catch_signals(void);
bool lxa_cli_take_break(void);      /* one to deliver? */
bool lxa_cli_must_end(void);

/* the program has been loaded, runs as `task`; a task has crashed */
void lxa_cli_loaded(uint32_t task);
void lxa_cli_crashed(uint32_t task, bool everything);
const char *lxa_cli_task_name(uint32_t task, const char *name);

int lxa_cli_exit_code(int program_rc);

#endif /* LXA_CLI_H */
