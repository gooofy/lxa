/*
 * arrangequeue.c - a task has a layer locked, another one wants to change the
 * layers and waits: who draws or locks something now waits behind it, also in a
 * layer that nobody has.  After that each of them gets what it waits for, also
 * when somebody draws all the time.
 *
 * Not in here: on 3.1 the task that has the layer waits, too, when it draws in
 * another one, and then everything hangs for good; on lxa it does not.  And
 * MoveWindow() does not wait for its own end on 3.1.
 */
#include "menusess.h"

static struct Window *g_other;
static volatile BOOL g_ready, g_stop;
static volatile int g_ends;

static void j_move(void) { MoveWindow(g_a, 1, 0); }
static void j_open(void)
{
    CloseWindow(OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_s, WA_Left, 400, WA_Top, 150, WA_Width, 100,
                               WA_Height, 50, WA_Activate, FALSE, TAG_END));
}
static void j_menus(void) { event(IECLASS_RAWMOUSE, IECODE_RBUTTON, IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_RBUTTON, 0, 0); }
static struct { const char *name; void (*job)(void); } g_changes[] = {
    { "MoveWindow", j_move }, { "OpenWindow", j_open }, { "the menu button", j_menus },
};

static void u_fill(void) { RectFill(g_other->RPort, 20, 20, 40, 40); }
static void u_pixel(void) { WritePixel(g_other->RPort, 20, 20); }
static void u_layer(void) { LockLayer(0, g_other->WLayer); UnlockLayer(g_other->WLayer); }
static void u_info(void) { LockLayerInfo(&g_s->LayerInfo); UnlockLayerInfo(&g_s->LayerInfo); }

static struct { const char *name; void (*job)(void); } g_users[] = {
    { "RectFill", u_fill }, { "WritePixel", u_pixel }, { "LockLayer", u_layer }, { "LockLayerInfo", u_info },
};

static void (*g_changes_job)(void);
static volatile BOOL g_changed;

static void change_task(void)
{
    g_changes_job();
    g_changed = TRUE;
}

/* draws in g_b as fast as it can */
static void busy_task(void)
{
    g_ready = TRUE;
    while (!g_stop)
        RectFill(g_b->RPort, 5, 15, 190, 75);
    g_ends++;
}

int main(void)
{
    unsigned c, u, front;

    if (!setup())
        return 20;
    for (front = 0; front < 2; front++)
        for (c = 0; c < sizeof(g_changes) / sizeof(g_changes[0]); c++)
            for (u = 0; u < sizeof(g_users) / sizeof(g_users[0]); u++) {
                BOOL waits;

                g_other = front ? g_b : g_a;
                hold(front ? g_a->WLayer : g_b->WLayer);
                g_changes_job = g_changes[c].job;
                g_changed = FALSE;
                CreateNewProcTags(NP_Entry, (ULONG)change_task, NP_StackSize, 16384, TAG_END);
                Delay(5);
                start(g_users[u].job);
                waits = !job_ends(10);
                printf("%s held, %s, %s in the other window %s\n", front ? "front" : "back", g_changes[c].name,
                       g_users[u].name, waits ? "waits" : "at once");
                unhold();
                Delay(5);
                if (g_changes[c].job == j_menus)
                    up();
                if (!job_ends(100) || !finish_events())
                    printf("  does not come back\n");
                while (!g_changed)
                    Delay(1);
            }
    for (u = 0; u < 2; u++) {
        g_ready = FALSE;
        CreateNewProcTags(NP_Entry, (ULONG)busy_task, NP_StackSize, 8192, TAG_END);
        while (!g_ready)
            Delay(1);
    }
    for (c = 0; c < sizeof(g_changes) / sizeof(g_changes[0]); c++) {
        start(g_changes[c].job);
        printf("two tasks draw all the time, %s: %s\n", g_changes[c].name, job_ends(50) ? "done" : "not within a second");
        if (g_changes[c].job == j_menus) {
            Delay(5);
            printf("  menus %s\n", menus() ? "shown" : "not shown");
            up();
        }
    }
    g_stop = TRUE;
    while (g_ends < 2)
        Delay(1);
    printf("input.device %s, layers %s\n", finish_events() ? "goes on" : "hangs", layers_free() ? "free" : "held");
    cleanup();
    return 0;
}
