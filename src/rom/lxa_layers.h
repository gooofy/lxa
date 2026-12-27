#ifndef LXA_LAYERS_H
#define LXA_LAYERS_H

/*
 * What lxa_layers.c and lxa_intuition.c share about damage.  The layer's
 * mark says that its damage grew and nobody has looked at it yet; it changes
 * with Layer_Info locked.
 */
#define LXA_LAYER_GREW(l) ((l)->reserved2[0])

/* lxa_intuition.c, called with Layer_Info locked and none of its layers; the lock
 * that another task has, and then nothing is done, or NULL */
struct SignalSemaphore *lxa_repair_window(struct Layer *layer);
struct SignalSemaphore *lxa_repair_screen_bar(struct Layer *layer);

/* lxa_layers.c */
void lxa_lock_layers(struct Layer_Info *li);
struct SignalSemaphore *lxa_try_layer_set(struct Layer_Info *li, struct Layer **set, WORD n);
void lxa_wait_for_lock(struct SignalSemaphore *busy, struct SignalSemaphore **waited);
void lxa_retire_lock(struct SignalSemaphore *lock);
void lxa_lock_set(struct SignalSemaphore **set, WORD n, BOOL (*exists)(const struct SignalSemaphore *));

#endif
