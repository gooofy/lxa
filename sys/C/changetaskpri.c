/*
 * CHANGETASKPRI command - Change task priority
 * Phase 7.2 implementation for lxa
 * 
 * Template: PRI=PRIORITY/A/N,PROCESS/K/N
 * 
 * Usage:
 *   CHANGETASKPRI 5          - Set current process priority to 5
 *   CHANGETASKPRI -2 PROCESS 3 - Set CLI 3's priority to -2
 *
 * Priority range is -128 to 127. Higher values = higher priority.
 * Default system priority is 0.
 */

#include <exec/types.h>
#include <exec/tasks.h>
#include <exec/execbase.h>
#include <dos/dos.h>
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

/* Command template - AmigaOS compatible */
#define TEMPLATE "PRI=PRIORITY/A/N,PROCESS/K/N"

/* Argument array indices */
#define ARG_PRI     0
#define ARG_PROCESS 1
#define ARG_COUNT   2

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

/* Find task by CLI number */
static struct Task *find_cli_task(LONG cliNum)
{
    struct RootNode *root = DOSBase->dl_Root;
    if (!root) return NULL;
    
    /* TaskArray is a BPTR to array of pointers:
     * [0] = max slots
     * [1..n] = pointer to MsgPort of CLI process (or 0 if slot free)
     */
    ULONG *taskArray = (ULONG *)BADDR(root->rn_TaskArray);
    if (!taskArray) return NULL;
    
    ULONG maxCli = taskArray[0];
    
    if (cliNum < 1 || (ULONG)cliNum > maxCli) {
        return NULL;
    }
    
    /* TaskArray stores pointers to MsgPort (pr_MsgPort) */
    struct MsgPort *port = (struct MsgPort *)taskArray[cliNum];
    if (!port) return NULL;
    
    /* mp_SigTask points to the Task */
    return (struct Task *)port->mp_SigTask;
}

int main(int argc, char **argv)
{
    struct RDArgs *rdargs;
    LONG args[ARG_COUNT] = {0, 0};
    int rc = RETURN_OK;
    
    /* Parse arguments using AmigaDOS template */
    rdargs = ReadArgs((STRPTR)TEMPLATE, args, NULL);
    if (!rdargs) {
        PrintFault(IoErr(), NULL);
        return RETURN_FAIL;
    }
    
    LONG newPri = *(LONG *)args[ARG_PRI];
    
    /* Validate priority range */
    if (newPri < -128 || newPri > 127) {
        out_str("Priority out of range (-128 to +127)\n");
        FreeArgs(rdargs);
        SetIoErr(0);
        return RETURN_FAIL;
    }
    
    struct Task *task;
    
    if (args[ARG_PROCESS]) {
        LONG cliNum = *(LONG *)args[ARG_PROCESS];
        
        Forbid();
        task = find_cli_task(cliNum);
        
        if (!task) {
            Permit();
            out_str("Process ");
            out_num(cliNum);
            out_str(" does not exist\n");
            FreeArgs(rdargs);
            SetIoErr(0);
            return RETURN_FAIL;
        }
    } else {
        /* Use current task */
        task = FindTask(NULL);
        Forbid();
    }
    
    /* Change the priority */
    SetTaskPri(task, newPri);
    
    Permit();
    
    FreeArgs(rdargs);
    return rc;
}
