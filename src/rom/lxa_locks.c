/*
 * lxa_locks.c - several semaphores at once, and what exec's own do for that
 *
 * Copyright (C) 2026 by G. Bartsch. Licensed under the MIT License.
 *
 * Whoever changes the layers of a screen, shows menus, draws a window's frame or
 * copies between two layers needs several locks at the same time.  AmigaOS 3.1
 * takes them one after the other and waits for each with those before it locked:
 * nobody can begin to draw then, so its turn comes soon, but a program that has
 * one of the layers and draws in another one waits for ever.
 *
 * Here a task asks for its set (lxa_lock_all()) and gets all of it in one step.
 * While it waits it has none of them, but they are kept for it:
 *
 * - A lock that somebody asked for is marked (LOCK_KEPT) and counted once more in
 *   ss_QueueCount, so that exec's short paths leave it alone.  When its owner gives
 *   it back it belongs to nobody, and whoever wants it now queues as usual.
 * - An ask is granted when all of its set is free, or the asker's own, and no older
 *   ask wants a lock of it.
 * - A task that somebody who asked waits for, because it owns one of the locks or
 *   because the owner waits for a semaphore of its, and so on (is_waited_for()),
 *   gets a kept lock at once, and its own ask does not mind the older ones.
 * - After an ask was granted the first in a lock's ordinary queue has it once
 *   before the next ask can get it (LOCK_TURN).
 *
 * No deadlock comes from this: he who asked has nothing of what he waits for, and
 * a task that waits for a kept lock is one that nobody who asked is waiting for;
 * it is looked at again whenever a task begins to wait.  Nobody starves: once a
 * task has asked, only those it waits for anyway can still get one of its locks,
 * but for one turn each, so it waits until these have given back what they have,
 * and until the older asks are through.  Who draws waits for one ask for each task
 * before it in the queue.  (Tests intuition/starve, lockstress; one exception: a
 * semaphore that several have shared goes on to more of them, as an ordinary one
 * does.  Nobody shares a layer's.)
 *
 * What still hangs, does so on 3.1: two tasks that have a layer each and want the
 * other's, and an owner who waits for a task that draws by something that is no
 * semaphore, a message for example.
 *
 * All of this is done in Forbid().
 */

#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/semaphores.h>
#include <graphics/clip.h>
#include <graphics/layers.h>

#include <clib/exec_protos.h>
#include <inline/exec.h>

#include "util.h"
#include "lxa_locks.h"

extern struct ExecBase *SysBase;

#define NOINLINE __attribute__((noinline))      /* the ROM is nearly full */

/* in ss_Link.ln_Type, which is NT_SIGNALSEM */
#define LOCK_KEPT 0x80
#define LOCK_TURN 0x40
#define TYPE(lock) ((lock)->ss_Link.ln_Type)

static struct LxaAsk *g_asks;           /* the oldest first */
static struct LxaWait *g_waits;

struct Step
{
    WORD i;
    struct Layer *layer;
};

/* the locks of a set, one after the other (the layers may change while it waits) */
static NOINLINE struct SignalSemaphore *next_lock(const struct LxaAsk *ask, struct Step *step)
{
    struct Layer *layer;

    if (ask->li)
    {
        if (!step->i++)
        {
            step->layer = ask->li->top_layer;
            return &ask->li->Lock;
        }
        layer = step->layer;
        if (!layer)
            return NULL;
        step->layer = layer->back;
        return &layer->Lock;
    }
    while (step->i < LXA_LOCKS)
        if (ask->set[step->i++])
            return ask->set[step->i - 1];
    return NULL;
}

#define EACH_LOCK(ask, step, lock) (step).i = 0; ((lock) = next_lock((ask), &(step))) != NULL;

/* one of the asks before `end' (NULL: any) wants it */
static NOINLINE BOOL is_wanted(const struct SignalSemaphore *lock, const struct LxaAsk *end)
{
    const struct LxaAsk *ask;
    const struct SignalSemaphore *s;
    struct Step step;

    for (ask = g_asks; ask != end; ask = ask->next)
        for (EACH_LOCK(ask, step, s))
            if (s == lock)
                return TRUE;
    return FALSE;
}

static NOINLINE struct Task *owner_of(const struct SignalSemaphore *lock)
{
    return lock->ss_NestCount > 0 ? lock->ss_Owner : NULL;
}

/* somebody who asked waits for this task, or for one that waits for it, ... */
static NOINLINE BOOL is_waited_for(const struct Task *task)
{
    const struct LxaAsk *ask;
    const struct LxaWait *wait;
    const struct SignalSemaphore *lock;
    const struct Task *t;
    struct Step step;
    WORD n;

    for (ask = g_asks; ask; ask = ask->next)
        for (EACH_LOCK(ask, step, lock))
        {
            t = owner_of(lock);
            for (n = 0; t && t != ask->task && n < 100; n++)    /* (a circle: they hang) */
            {
                if (t == task)
                    return TRUE;
                for (wait = g_waits; wait && wait->task != t; wait = wait->next)
                    ;
                t = wait ? owner_of(wait->lock) : NULL;
            }
        }
    return FALSE;
}

BOOL lxa_lock_passes(const struct SignalSemaphore *lock, struct Task *task)
{
    return LXA_LOCK_KEPT(lock) && is_waited_for(task);
}

/*
 * The first in the queue gets it (exec.doc ObtainSemaphore()/ObtainSemaphoreShared()/
 * Procure(), RKRM "Exec: Semaphores").  Each queued SemaphoreRequest names its
 * waiting task in sr_Waiter, with bit 0 (SM_SHARED) set for a shared request.  A
 * request without a task is a Procure() SemaphoreMessage, whose ssm_Semaphore
 * field holds the bidding task until it is granted.
 */
static NOINLINE void grant(struct SignalSemaphore *lock, struct SemaphoreRequest *request, BOOL exclusive)
{
    struct Task *task = (struct Task *)((ULONG)request->sr_Waiter & ~SM_SHARED);

    Remove((struct Node *)request);
    request->sr_Link.mln_Succ = NULL;           /* it waits no more */
    request->sr_Waiter = task;
    lock->ss_NestCount++;

    if (task)
    {
        if (exclusive)
            lock->ss_Owner = task;
        Signal(task, SIGF_SINGLE);
    }
    else
    {
        struct SemaphoreMessage *bid = (struct SemaphoreMessage *)request;

        if (exclusive)
            lock->ss_Owner = (struct Task *)bid->ssm_Semaphore;
        bid->ssm_Semaphore = lock;
        ReplyMsg(&bid->ssm_Message);
    }
}

/* If the first one wants it shared, every shared request in the queue gets it at
 * once (no single owner); exclusive requests keep their place. */
static void grant_first(struct SignalSemaphore *lock)
{
    struct MinNode *node = lock->ss_WaitQueue.mlh_Head, *following;

    if (!((ULONG)((struct SemaphoreRequest *)node)->sr_Waiter & SM_SHARED))
    {
        grant(lock, (struct SemaphoreRequest *)node, TRUE);
        return;
    }
    for (; (following = node->mln_Succ); node = following)
        if ((ULONG)((struct SemaphoreRequest *)node)->sr_Waiter & SM_SHARED)
            grant(lock, (struct SemaphoreRequest *)node, FALSE);
}

/* nobody has it any more */
static NOINLINE void pass_on(struct SignalSemaphore *lock)
{
    BOOL waits = lock->ss_WaitQueue.mlh_Head->mln_Succ != NULL;
    BOOL kept = TYPE(lock) == (NT_SIGNALSEM | LOCK_KEPT);

    if (TYPE(lock) == (NT_SIGNALSEM | LOCK_KEPT | LOCK_TURN))
    {
        TYPE(lock) &= ~LOCK_TURN;
        kept = !waits;
    }
    lock->ss_Owner = NULL;
    if (waits && !kept)
        grant_first(lock);
    else if (!waits && !kept)
        lock->ss_QueueCount = -1;
}

/* The lock is kept as long as somebody asks for it.  (Also the first time its
 * queue has a turn: who asked before may be at work with it.) */
static NOINLINE void keep(struct SignalSemaphore *lock, BOOL on)
{
    if (((TYPE(lock) & LOCK_KEPT) != 0) == (on != 0))
        return;
    TYPE(lock) = on ? NT_SIGNALSEM | LOCK_KEPT | LOCK_TURN : NT_SIGNALSEM;
    lock->ss_QueueCount += on ? 1 : -1;
    if (!on && lock->ss_NestCount == 0)
        pass_on(lock);
}

/* it is no longer one of the asks */
static NOINLINE void ask_ends(struct LxaAsk *ask, WORD state)
{
    struct LxaAsk **link = &g_asks;
    struct SignalSemaphore *lock;
    struct Step step;

    while (*link != ask)
        link = &(*link)->next;
    *link = ask->next;
    ask->state = state;
    if (state > 0)
        for (EACH_LOCK(ask, step, lock))
        {
            lock->ss_Owner = ask->task;
            lock->ss_NestCount++;
            lock->ss_QueueCount++;
            if (TYPE(lock) & LOCK_KEPT)
                TYPE(lock) |= LOCK_TURN;
        }
    for (EACH_LOCK(ask, step, lock))
        if (!is_wanted(lock, NULL))
            keep(lock, FALSE);
    if (ask->task != SysBase->ThisTask)
        Signal(ask->task, SIGF_SINGLE);
}

static BOOL can_have(const struct LxaAsk *ask)
{
    const struct SignalSemaphore *lock;
    struct Step step;

    for (EACH_LOCK(ask, step, lock))
        if (lock->ss_NestCount && lock->ss_Owner != ask->task)
            return FALSE;
    for (EACH_LOCK(ask, step, lock))
        if (!lock->ss_NestCount && is_wanted(lock, ask))
            return is_waited_for(ask->task);
    return TRUE;
}

/* a kept lock that is free goes to one in its queue whom somebody waits for */
static BOOL let_pass(struct SignalSemaphore *lock)
{
    struct MinNode *node;
    struct Task *task;

    if (lock->ss_NestCount == 0)
        for (node = lock->ss_WaitQueue.mlh_Head; node->mln_Succ; node = node->mln_Succ)
        {
            ULONG waiter = (ULONG)((struct SemaphoreRequest *)node)->sr_Waiter;

            task = (struct Task *)(waiter & ~SM_SHARED);
            if (task && is_waited_for(task))
            {
                grant(lock, (struct SemaphoreRequest *)node, !(waiter & SM_SHARED));
                return TRUE;
            }
        }
    return FALSE;
}

/* something has changed: who can go on? */
static NOINLINE void look(void)
{
    struct SignalSemaphore *lock;
    struct LxaAsk *ask;
    struct Step step;

again:
    for (ask = g_asks; ask; ask = ask->next)
    {
        if (can_have(ask))
        {
            ask_ends(ask, 1);
            goto again;
        }
        for (EACH_LOCK(ask, step, lock))
        {
            keep(lock, TRUE);
            if (let_pass(lock))
                goto again;
        }
    }
}

/* All of them, once.  FALSE: one is gone, or it would have to wait and may not;
 * then it has none. */
BOOL lxa_lock_all(struct LxaAsk *ask, BOOL wait)
{
    struct LxaAsk **link;

    Forbid();
    ask->next = NULL;
    ask->task = SysBase->ThisTask;
    ask->state = 0;
    for (link = &g_asks; *link; link = &(*link)->next)
        ;
    *link = ask;
    look();
    if (!ask->state && !wait)
    {
        ask_ends(ask, -1);
        look();
    }
    while (!ask->state)
        Wait(SIGF_SINGLE);
    Permit();
    return ask->state > 0;
}

/* Layer_Info is the first of a set: last, so that who waits for a layer has it
 * before the next one can ask */
void lxa_unlock_all(struct LxaAsk *ask)
{
    WORD i;

    for (i = LXA_LOCKS; --i >= 0; )
        if (ask->set[i])
            ReleaseSemaphore(ask->set[i]);
}

/* its memory is about to be freed; the caller owns it */
void lxa_lock_gone(struct SignalSemaphore *lock)
{
    struct LxaAsk *ask;
    BOOL had;
    WORD i;

    Forbid();
again:
    for (ask = g_asks; ask; ask = ask->next)
    {
        for (had = FALSE, i = 0; i < LXA_LOCKS; i++)
            if (!ask->li && ask->set[i] == lock)
            {
                ask->set[i] = NULL;
                had = TRUE;
            }
        if (had && !ask->some)
        {
            ask_ends(ask, -1);
            goto again;
        }
    }
    keep(lock, FALSE);
    look();
    Permit();
}

/*
 * For exec.c, in Forbid(): the task waits in the lock's queue (request is there,
 * or in it already), and it has done so.
 */
void lxa_lock_wait(struct LxaWait *wait, struct SignalSemaphore *lock)
{
    wait->lock = lock;
    wait->task = SysBase->ThisTask;
    wait->next = g_waits;
    g_waits = wait;
    if (g_asks)
        look();
}

void lxa_lock_waited(struct LxaWait *wait)
{
    struct LxaWait **link = &g_waits;

    while (*link && *link != wait)
        link = &(*link)->next;
    if (*link)
        *link = wait->next;
}

/* ss_NestCount is 0 now */
void lxa_lock_free(struct SignalSemaphore *lock)
{
    pass_on(lock);
    if (g_asks)
        look();
}

/* it was removed (RemTask()), and its stack goes */
void lxa_lock_task_gone(struct Task *task)
{
    struct LxaWait **link = &g_waits, *wait;
    struct LxaAsk *ask;

    while ((wait = *link))
        if (wait->task == task)
            *link = wait->next;
        else
            link = &wait->next;
again:
    for (ask = g_asks; ask; ask = ask->next)
        if (ask->task == task)
        {
            ask_ends(ask, -1);
            goto again;
        }
    look();
}
