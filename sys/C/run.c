/*
 * RUN command - Run a program in the background
 * Phase 7.2 implementation for lxa
 * 
 * Template: COMMAND/F
 * 
 * Usage:
 *   RUN command args   - Run command in background, its output in the console
 *   RUN >NIL: command  - Run silently, without a console
 *
 * The RUN command starts a new CLI process to execute the specified
 * command. Unlike direct execution, the parent does not wait for the
 * child to finish.
 */

#include <exec/types.h>
#include <exec/memory.h>
#include <exec/execbase.h>
#include <dos/dos.h>
#include <dos/dostags.h>
#include <dos/dosextens.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>

#include <string.h>

#define VERSION "1.0"

/* External reference to library bases */
extern struct DosLibrary *DOSBase;
extern struct ExecBase *SysBase;

#include "run_background.h"

/* Command template - AmigaOS compatible */
#define TEMPLATE "COMMAND/F"

/* Argument array indices */
#define ARG_COMMAND 0
#define ARG_COUNT   1

/* Helper: output a string */
static void out_str(const char *str)
{
    FWrite(Output(), (STRPTR)str, 1, strlen(str));
}

/* Helper: output a number */
static void out_num(LONG num)
{
    char buf[16];
    char *p = buf + sizeof(buf) - 1;
    *p = '\0';
    int neg = (num < 0);
    unsigned long n = neg ? (unsigned long)(-num) : (unsigned long)num;
    
    do {
        *--p = '0' + (n % 10);
        n /= 10;
    } while (n);
    
    if (neg) *--p = '-';
    out_str(p);
}

static LONG run(const char *command)
{
    while (*command == ' ')
        command++;
    if (run_background(command) == -1) {
        out_str("RUN: Failed to create process\n");
        return RETURN_ERROR;
    }
    /* Report the CLI number of the new process */
    out_str("[CLI ");
    out_num(MaxCli());
    out_str("]\n");
    return RETURN_OK;
}

int main(int argc, char **argv)
{
    struct RDArgs *rdargs;
    LONG args[ARG_COUNT] = {0};
    int rc = RETURN_OK;
    
    /* Parse arguments using AmigaDOS template */
    rdargs = ReadArgs((STRPTR)TEMPLATE, args, NULL);
    if (!rdargs) {
        PrintFault(IoErr(), (STRPTR)"RUN");
        return RETURN_ERROR;
    }
    
    if (!args[ARG_COMMAND]) {
        out_str("RUN: No command specified\n");
        out_str("Usage: RUN <command> [arguments]\n");
        rc = RETURN_ERROR;
    } else {
        rc = run((const char *)args[ARG_COMMAND]);
    }
    
    FreeArgs(rdargs);
    return rc;
}
