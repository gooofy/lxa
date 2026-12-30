#ifndef LXA_LAYERS_H
#define LXA_LAYERS_H

#include "lxa_locks.h"

/*
 * What lxa_layers.c and lxa_intuition.c share about damage.  The layer's
 * mark says that its damage grew and nobody has looked at it yet; it changes
 * with Layer_Info locked.
 */
#define LXA_LAYER_GREW(l) ((l)->reserved2[0])

/*
 * A clip region that a program has installed in the layer is for its own drawing:
 * Intuition draws between lxa_clip_off() and lxa_clip_on() without it, with the
 * layer locked.  Both take no memory.  The layer points to the caller's LxaUnclip
 * meanwhile; who gives back a lock in between puts the region back first.
 */
struct LxaUnclip
{
    struct Region *region;      /* NULL: there was none, nothing to do */
    struct ClipRect *inside;    /* what lies in it ends here, see JoinClipped() */
    struct ClipRect *update;    /* the ClipRects of the update that is going on */
    struct LxaUnclip *outer;
    BOOL updating;
    BOOL rebuilt;               /* the layer has other ClipRects since, or in another order */
};
#define LXA_LAYER_UNCLIP(l) ((struct LxaUnclip *)(l)->reserved1)

void lxa_clip_off(struct Layer *layer, struct LxaUnclip *u);
void lxa_clip_on(struct Layer *layer, struct LxaUnclip *u);

/* lxa_intuition.c, called with Layer_Info locked and none of its layers.  FALSE:
 * another task has one of the locks in *ask, and nothing is done */
BOOL lxa_repair_window(struct Layer *layer, struct LxaAsk *ask);
BOOL lxa_repair_screen_bar(struct Layer *layer, struct LxaAsk *ask);

/* lxa_layers.c */
void lxa_lock_layers(struct Layer_Info *li);
void lxa_retire_lock(struct SignalSemaphore *lock);

#endif
