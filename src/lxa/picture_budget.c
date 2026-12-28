/*
 * picture_budget.c - shares the time between the pictures and the Amiga when
 * showing a picture takes long (a distant X server, see lxa_hostpace.c).
 *
 * All windows get their pictures in every frame as long as this leaves the
 * Amiga the time to keep the frame rate, whether it has much to do or not: a
 * program that polls for the next frame looks like one that computes.  What
 * tells is the time between the pictures of one frame and those of the next.
 * If there is hardly any, or the pictures need more than a frame, they get half
 * of the time.
 *
 * They all go again when one of these holds for a while:
 *  - they need clearly less than they did then: a window has closed, or the
 *    server is faster;
 *  - they need no more than what went well for some seconds before, unless that
 *    was nearly as much as did not go;
 *  - they would leave the Amiga plenty of time, whatever happened before.
 * What "clearly less" is shrinks within minutes to the least that can be told
 * from the noise.
 * After a second overload within a minute it has to hold for longer, unless they
 * need far less now.
 * All that is seen without a try: one that fails is a second of full speed for
 * the pictures and none for the Amiga, and tries at the edge would go on for
 * ever.
 */

#include "picture_budget.h"

void picture_budget_start(struct picture_budget *b)
{
    *b = (struct picture_budget){.credit_us = BUDGET_SHARE_US};
}

bool picture_budget_allows(const struct picture_budget *b)
{
    return !b->shared || b->credit_us > 0;
}

void picture_budget_picture(struct picture_budget *b, uint64_t us)
{
    int cost = us < BUDGET_COST_US ? (int)us : BUDGET_COST_US;

    b->cost_us += ((cost < BUDGET_LONG_US ? cost : BUDGET_LONG_US) - b->cost_us) / 16;
    b->credit_us -= cost;
    b->spent_us += cost;
}

/* there is no time for all: when will there be again? */
static void share(struct picture_budget *b, uint64_t now_us)
{
    int clearly = b->need_us - b->need_us / 16, just = b->need_us - b->need_us / 32;

    b->shared = true;
    b->wait_us = b->all_us && now_us - b->all_us < BUDGET_AGAIN_US ? BUDGET_WAIT_US : BUDGET_DOUBT_US;
    if (b->good_us > just)              /* it was not good for long */
        b->good_us = just;
    b->back_us = b->good_us > clearly ? b->good_us : clearly;
    b->most_us = b->need_us - b->need_us / 64;
}

/* do all pictures leave the Amiga enough time?  `had_us`: what it and the
 * pictures had since the frame before the last */
static bool fits(const struct picture_budget *b, uint64_t gap_us, uint64_t had_us)
{
    if (b->need_us > BUDGET_FRAME_US)
        return false;                   /* a gap is only lxa's own work then */
    if (!b->shared)
        return gap_us >= BUDGET_GAP_US;
    if (had_us > BUDGET_FRAME_US)
        had_us = BUDGET_FRAME_US;
    return b->need_us <= b->back_us || b->need_us + 2 * BUDGET_GAP_US < (int)had_us;
}

void picture_budget_frame(struct picture_budget *b, uint64_t now_us, int windows, uint64_t gap_us)
{
    uint64_t since = now_us - b->frame_us;
    int took = since < BUDGET_COST_US ? (int)since : BUDGET_COST_US;    /* more: the first frame, or a server that stood still */

    b->frame_us = now_us;
    if (windows)
    {
        b->need_us += (windows * b->cost_us - b->need_us) / 16;
        if (b->shared && b->back_us < b->most_us && now_us / 1000000 != (now_us - since) / 1000000)
            b->back_us++;               /* each second */
        if (fits(b, gap_us, gap_us + b->last_us) == b->shared)
            b->doubt_us += took;
        else
            b->doubt_us = b->doubt_us > took / 2 ? b->doubt_us - took / 2 : 0;
        if (!b->shared && b->doubt_us < BUDGET_DOUBT_US / 2 && b->need_us > b->good_us)
            b->good_us += (b->need_us - b->good_us + 255) / 256;
        if (b->doubt_us >= (b->shared && b->need_us > b->back_us - b->back_us / 8 ? b->wait_us : BUDGET_DOUBT_US))
        {
            b->doubt_us = 0;
            if (b->shared)
            {
                b->shared = false;
                b->all_us = now_us;
            }
            else
                share(b, now_us);
        }
    }
    b->last_us = b->spent_us;
    b->spent_us = 0;
    b->credit_us += (int64_t)since / 2;
    if (b->credit_us > BUDGET_SHARE_US || !b->shared)
        b->credit_us = BUDGET_SHARE_US;
}
