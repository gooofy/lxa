#include "workbench_mode.h"

#include <stdlib.h>

#include "config.h"
#include "lxa_rtg_host.h"
#include "util.h"

/* graphics/modeid.h */
#define PAL_HIRES       0x29000
#define PAL_HIRES_LACED 0x29004

static const workbench_mode_t g_default = {PAL_HIRES_LACED, 640, 512, 3};

static workbench_mode_t g_mode;
static workbench_mode_source_t g_source = WORKBENCH_MODE_NONE;

/* a decimal number at *p, at most 65535 (what is larger is no size either) */
static bool number(const char **p, long *value)
{
    const char *start = *p;

    *value = 0;
    while (**p >= '0' && **p <= '9')
    {
        *value = *value * 10 + *(*p)++ - '0';
        if (*value > 65535)
            *value = 65535;
    }
    return *p != start;
}

static bool cross(const char **p)
{
    if (**p != 'x' && **p != 'X')
        return false;
    (*p)++;
    return true;
}

workbench_mode_result_t workbench_mode_parse(const char *text, bool board, workbench_mode_t *mode)
{
    long width, height, colours = 0;
    int depth = 0;
    bool given, chipset;
    uint32_t board_id;

    if (!number(&text, &width) || !cross(&text) || !number(&text, &height))
        return WORKBENCH_MODE_FORM;
    given = *text != '\0';
    if (given && (!cross(&text) || !number(&text, &colours) || *text))
        return WORKBENCH_MODE_FORM;

    chipset = width == 640 && (height == 256 || height == 512);
    board_id = rtg_mode_id((int)width, (int)height);
    if (!chipset && !board_id)
        return WORKBENCH_MODE_SIZE;
    if (!chipset && !board)
        return WORKBENCH_MODE_NEEDS_BOARD;

    if (!given)
        colours = chipset ? 1 << g_default.depth : 256;
    while (depth < 8 && 1 << depth < colours)
        depth++;
    if (depth < 1 || 1 << depth != colours || (!chipset && depth != 8))
        return WORKBENCH_MODE_COLOURS;

    mode->display_id = board && board_id && depth == 8 ? board_id : height == 512 ? PAL_HIRES_LACED : PAL_HIRES;
    mode->width = (uint16_t)width;
    mode->height = (uint16_t)height;
    mode->depth = (uint16_t)depth;
    return WORKBENCH_MODE_OK;
}

/* the configuration's and the environment's sizes of the graphics board, passed over */
static struct { const char *where, *text; } g_unreported[2];
static int g_unreported_count;

static void report(const char *where, const char *text, workbench_mode_result_t result)
{
    static const char *const why[] = {
        [WORKBENCH_MODE_FORM] = "is not WIDTHxHEIGHT or WIDTHxHEIGHTxCOLOURS, for example 640x512x8",
        [WORKBENCH_MODE_SIZE] = "is no size of a screen; there are 640x256 and 640x512, and with --rtg those of the "
                                "graphics board, for example 800x600",
        [WORKBENCH_MODE_NEEDS_BOARD] = "is a size of the graphics board, which needs --rtg",
        [WORKBENCH_MODE_COLOURS] = "has a number of colours the screen cannot have: 640x256 and 640x512 have 2, 4, 8, "
                                   "16, 32, 64, 128 or 256, the other sizes 256",
    };

    lxa_error("%s: '%s' %s. It is ignored", where, text, why[result]);
}

static bool choose(const char *where, const char *text, bool at_once)
{
    workbench_mode_result_t result;

    if (!text || !*text)
        return false;
    result = workbench_mode_parse(text, rtg_enabled(), &g_mode);
    if (result != WORKBENCH_MODE_OK)
    {
        if (result == WORKBENCH_MODE_NEEDS_BOARD && !at_once)
        {
            g_unreported[g_unreported_count].where = where;
            g_unreported[g_unreported_count++].text = text;
        }
        else
            report(where, text, result);
        return false;
    }
    g_source = WORKBENCH_MODE_CHOSEN;
    return true;
}

void workbench_mode_report(void)
{
    for (int i = 0; i < g_unreported_count; i++)
        report(g_unreported[i].where, g_unreported[i].text, WORKBENCH_MODE_NEEDS_BOARD);
    g_unreported_count = 0;
}

void workbench_mode_setup(void)
{
    g_unreported_count = 0;
    if (choose("--workbench", config_get_workbench_option(), true) ||
        choose("config.ini [display] workbench", config_get_workbench(), false) ||
        choose("LXA_WORKBENCH", getenv("LXA_WORKBENCH"), false))
        return;
    g_mode = g_default;
    g_source = WORKBENCH_MODE_DEFAULT;
}

workbench_mode_source_t workbench_mode_get(workbench_mode_t *mode)
{
    *mode = g_mode;
    return g_source;
}
