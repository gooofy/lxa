/*
 * picture_budget.h - how much of the time may the pictures take?
 * See picture_budget.c.
 */

#ifndef PICTURE_BUDGET_H
#define PICTURE_BUDGET_H

#include <stdbool.h>
#include <stdint.h>

#define BUDGET_FRAME_US     20000
#define BUDGET_SHARE_US     (BUDGET_FRAME_US / 2)   /* what pictures get when they share the time, at most at once */
#define BUDGET_GAP_US       1500        /* the Amiga needs more than this between the pictures of two frames */
#define BUDGET_DOUBT_US     1500000     /* so long the other state must look better; a busy moment of the machine is shorter */
#define BUDGET_AGAIN_US     60000000    /* an overload so soon after all pictures came back is a repeated one... */
#define BUDGET_WAIT_US      20000000    /* ...after which it must look better for so long */
#define BUDGET_COST_US      200000      /* a picture that took longer counts as this */
#define BUDGET_LONG_US      40000       /* and in the average as this, so a single one changes little */

struct picture_budget
{
    bool shared;            /* there is no time for all pictures: they get half of it */
    int cost_us;            /* of a picture, on average */
    int need_us;            /* of all pictures of a frame, on average */
    int spent_us;           /* on the pictures of this frame */
    int last_us;            /* and of the last one */
    int good_us;            /* the most that all pictures needed for some seconds while there was time for them */
    int back_us;            /* shared: all pictures go again when they need less */
    int most_us;            /* back_us rises to this, slowly */
    int wait_us;            /* and that for so long */
    int doubt_us;           /* what speaks for the other state */
    int64_t credit_us;      /* shared: time for pictures; below 0 they took too much */
    uint64_t frame_us;      /* when the last frame ended */
    uint64_t all_us;        /* when all pictures began to go again, 0: never */
};

void picture_budget_start(struct picture_budget *b);

/* may the next picture go? */
bool picture_budget_allows(const struct picture_budget *b);

/* it took this long */
void picture_budget_picture(struct picture_budget *b, uint64_t us);

/* the end of a frame
 * @param windows  that wanted a picture, whether they got one or not
 * @param gap_us   from the end of the last frame to the first of them */
void picture_budget_frame(struct picture_budget *b, uint64_t now_us, int windows, uint64_t gap_us);

#endif /* PICTURE_BUDGET_H */
