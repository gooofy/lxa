/*
 * picture_budget.c - shares the time between the pictures and the Amiga when
 * showing a picture takes long (a distant X server, see lxa_hostpace.c).
 *
 * All windows get their pictures in every frame as long as this leaves the
 * Amiga the time to keep the frame rate, whether it has much to do or not: a
 * program that polls for the next frame looks like one that computes.  What
 * tells is the time between the pictures of one frame and those of the next.
 * If there is hardly any, the pictures get half of the time.
 *
 * They all go again when they need clearly less than they did then, because a
 * window has closed or the server is faster.  That is seen without a try: one
 * that fails is a second of full speed for the pictures and none for the Amiga,
 * and tries at the edge would go on for ever.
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
}

static void change(struct picture_budget *b, uint64_t now_us)
{
    b->shared = !b->shared;
    b->doubt_us = 0;
    if (!b->shared)
        b->all_us = now_us;
    else if (b->all_us && now_us - b->all_us < BUDGET_AGAIN_US)
        b->back_us = b->need_us - b->need_us * 3 / 16;
    else
        b->back_us = b->need_us - b->need_us / 16;
}

void picture_budget_frame(struct picture_budget *b, uint64_t now_us, int windows, uint64_t gap_us)
{
    uint64_t since = now_us - b->frame_us;
    int took = since < BUDGET_COST_US ? (int)since : BUDGET_COST_US;    /* more: the first frame, or a server that stood still */

    b->frame_us = now_us;
    if (windows)
    {
        b->need_us += (windows * b->cost_us - b->need_us) / 16;
        if (b->shared ? b->need_us < b->back_us : gap_us < BUDGET_GAP_US)
            b->doubt_us += took;
        else
            b->doubt_us = b->doubt_us > took / 2 ? b->doubt_us - took / 2 : 0;
        if (b->doubt_us >= BUDGET_DOUBT_US)
            change(b, now_us);
    }
    b->credit_us += (int64_t)since / 2;
    if (b->credit_us > BUDGET_SHARE_US || !b->shared)
        b->credit_us = BUDGET_SHARE_US;
}
