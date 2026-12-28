#ifndef LXA_LAYERS_H
#define LXA_LAYERS_H

#include "lxa_locks.h"

/*
 * What lxa_layers.c and lxa_intuition.c share about damage.  The layer's
 * mark says that its damage grew and nobody has looked at it yet; it changes
 * with Layer_Info locked.
 */
#define LXA_LAYER_GREW(l) ((l)->reserved2[0])

/* lxa_intuition.c, called with Layer_Info locked and none of its layers.  FALSE:
 * another task has one of the locks in *ask, and nothing is done */
BOOL lxa_repair_window(struct Layer *layer, struct LxaAsk *ask);
BOOL lxa_repair_screen_bar(struct Layer *layer, struct LxaAsk *ask);

/* lxa_layers.c */
void lxa_lock_layers(struct Layer_Info *li);
void lxa_retire_lock(struct SignalSemaphore *lock);

#endif
