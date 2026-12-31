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
#define LXA_EXIT_FAILED     125     /* options, configuration, ROM, lost output */
#define LXA_EXIT_NO_PROGRAM 126     /* the file is no Amiga program */
#define LXA_EXIT_NOT_FOUND  127
#define LXA_EXIT_CRASHED    139     /* as after SIGSEGV */

/* The Amiga name of a Linux file. */
bool lxa_cli_amiga_name(const char *path, char *name, size_t size);
/* The Amiga name of the program the user means: 0, or the exit code (and a
 * message) when there is none. */
int lxa_cli_find_program(const char *arg, char *name, size_t size);

/* Ctrl-C is a break for the Amiga program; a second one ends lxa when the
 * first has had no effect.  SIGTERM and SIGHUP end it. */
void lxa_cli_catch_signals(void);
bool lxa_cli_take_break(void);      /* one to deliver? */
bool lxa_cli_must_end(void);

/* The debugger waits for a line, or no longer: the program cannot take a break
 * then, so another Ctrl-C ends lxa only when it comes soon. */
void lxa_cli_at_prompt(bool waits);
bool lxa_cli_prompt_again(void);    /* a Ctrl-C has come since the last call */
bool lxa_cli_signaled(void);        /* a signal ends lxa */
bool lxa_cli_break_waits(void);     /* for the program to go on */

/* Amiga programs make the names of temporary files from the address of their
 * task or stack, which no two processes of one Amiga share.  Those of several
 * lxa (make -j) differ by this, except on the virtual clock, where all runs
 * are alike. */
uint32_t lxa_cli_address_offset(void);

/* the program has been loaded, runs as `task`; a task has crashed */
void lxa_cli_loaded(uint32_t task);
void lxa_cli_crashed(uint32_t task, bool everything);

/* the running task has added an interrupt server; has added the interrupt of a
 * CIA timer or an input handler, or it is gone */
void lxa_cli_server(uint32_t server);
void lxa_cli_waker(uint32_t interrupt, bool added);
const char *lxa_cli_task_name(uint32_t task);

/* Called while no task is ready.  A crashed task never ends, and what waits
 * for it (the Shell for its command) waits for ever: when nothing else can
 * happen and nobody can act, lxa ends as after a crash of the program. */
void lxa_cli_idle(void);

/* The current directory cannot be used: no program may run in another one. */
void lxa_cli_no_directory(const char *why);

/* What Amiga programs do not hear of or do not pass on: output that could
 * not be written (errno says why), alerts, libraries that are missing. */
void lxa_cli_write_failed(int fd);
void lxa_cli_alert(uint32_t number);
void lxa_cli_library(const char *name, bool opened);    /* or a device that did not open */
void lxa_cli_frame(void);           /* 50 times a second */
void lxa_cli_device_file(const char *name, uint32_t seglist);

int lxa_cli_exit_code(int program_rc);

#endif /* LXA_CLI_H */
