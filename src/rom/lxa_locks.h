#ifndef LXA_LOCKS_H
#define LXA_LOCKS_H

#include <exec/semaphores.h>
#include <graphics/layers.h>

/* lxa_locks.c: several semaphores in one step, for lxa_layers.c, lxa_intuition.c
 * and lxa_graphics.c.  The rules are there. */
#define LXA_LOCKS 9             /* Layer_Info and what a window has */

struct LxaAsk
{
    struct LxaAsk *next;
    struct Task *task;
    struct Layer_Info *li;      /* it and all its layers, or NULL and then: */
    struct SignalSemaphore *set[LXA_LOCKS];     /* (NULL: none, twice is allowed) */
    BYTE state;                 /* 0 waits, 1 has them, -1 one is gone and so it has none */
    BOOL some;                  /* one that goes is left out, the others are still wanted */
};

BOOL lxa_lock_all(struct LxaAsk *ask, BOOL wait);
void lxa_unlock_all(struct LxaAsk *ask);
void lxa_lock_gone(struct SignalSemaphore *lock);

/* somebody waits for it (its owner asks) */
#define LXA_LOCK_WANTED(lock) ((lock)->ss_QueueCount >= (lock)->ss_NestCount)

/* what exec.c's semaphores need: a task waits in the queue of one */
struct LxaWait
{
    struct SemaphoreRequest request;
    struct LxaWait *next;
    struct Task *task;
    struct SignalSemaphore *lock;
};

void lxa_lock_wait(struct LxaWait *wait, struct SignalSemaphore *lock);
void lxa_lock_waited(struct LxaWait *wait);
void lxa_lock_free(struct SignalSemaphore *lock);
BOOL lxa_lock_passes(const struct SignalSemaphore *lock, struct Task *task);
void lxa_lock_task_gone(struct Task *task);

/* it belongs to nobody, but is kept for one who asked for several */
#define LXA_LOCK_KEPT(lock) ((lock)->ss_NestCount == 0 && (lock)->ss_QueueCount >= 0)

#endif
