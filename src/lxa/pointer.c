/*
 * pointer.c - Intuition's mouse pointers (AmigaOS 3.1: probes intuition/pointer*,
 * rtg/pointer).
 *
 * A window has the pointer that SetPointer() or SetWindowPointer() gave it, or the
 * default one.  The active window's is shown, wherever its screen is, and the default
 * one if no window is active.  The table here has a record for each window that has
 * ever been given a pointer; the ROM says when a window goes, so nothing is looked up
 * for one that is closed, neither its fields nor its image.
 *
 * The chips read the image from the program's memory for every picture, so what the
 * program changes there shows without a call: the image is read when somebody wants to
 * know it, never kept.  Picasso96 copies it into the graphics board instead, when it is
 * set; there the copy counts.
 *
 * No program can read what the chips or the board show, so these rules are not in the
 * probes.  They were seen on 3.1's screen only:
 *   - the colors are those of the front screen, and a change of them shows at once;
 *   - on the board the image is the one of the moment when it was set; the colors are the
 *     screen's all the same with up to 256 colors, but belong to the copy in true color;
 *   - the board draws one of its own pixels for each of the pointer's.
 */

#include "pointer.h"

#include <stdlib.h>
#include <string.h>

#include "../include/lxa_pointer.h"
#include "display.h"
#include "lxa_internal.h"
#include "lxa_memmap.h"
#include "m68k.h"
#include "lxa_ndk_offsets.h"

#define MAX_ROWS        255     /* that the height of a sprite can say */
#define DELAY_TICKS     3       /* WA_PointerDelay: timer events of input.device */

/* graphics/view.h */
#define VP_LACE         0x0004
#define VP_SUPERHIRES   0x0020
#define VP_HIRES        0x8000

/* intuition/pointerclass.h */
enum { XRES_DEFAULT, XRES_140NS, XRES_70NS, XRES_35NS, XRES_SCREENRES, XRES_LORES, XRES_HIRES };
enum { YRES_HIGHASPECT = 3, YRES_SCREENRESASPECT = 5 };

#define NT_PROCESS      13      /* exec/nodes.h */

typedef struct
{
    uint32_t data;              /* struct LxaPointerImage.data */
    int x, y, height, words;
    int xres, yres;
    bool object;
} sprite_t;

typedef struct
{
    int kind;
    sprite_t sprite;            /* LXA_POINTER_WINDOW and _OBJECT */
    uint32_t task;              /* that has set it */
    uint32_t command;           /* that it ran for the shell, see running_command() */
    bool abandoned;             /* that program is no more */
} pointer_t;

typedef struct
{
    uint32_t window;
    pointer_t now, later;
    int ticks;                  /* until `later` is `now`; 0: there is none */
} record_t;

static record_t *g_records;
static int g_record_count, g_record_room;
static uint32_t g_base;         /* struct LxaPointerBase */
static unsigned g_set;          /* counts the calls that set a pointer */

/* on a screen of the graphics board: the copy, and what it was made for */
static struct
{
    bool valid;
    unsigned set;
    uint32_t window, screen;
    lxa_pointer_t pointer;
} g_board;

/* Memory only, whatever the address: reading a register may change it.  An odd one
 * is taken for the even one below, as the chips do. */
static uint16_t read_word(uint32_t address)
{
    address &= ~1u;
    if (lxa_ram_ptr(address, 2) || (address >= ROM_START && address < ROM_END))
        return (uint16_t)m68k_read_memory_16(address);
    return 0;
}

static int read_signed(uint32_t address)
{
    return (int16_t)read_word(address);
}

/* struct LxaPointerImage: lxa's own, or the instance data of the object that a program
 * calls one */
static sprite_t read_image(uint32_t image)
{
    sprite_t s;

    if (!lxa_ram_ptr(image, LXA_PI_SIZE))
        return (sprite_t){.words = 1, .object = true};
    s.data = m68k_read_memory_32(image + LXA_PI_DATA);
    s.x = read_signed(image + LXA_PI_X);
    s.y = read_signed(image + LXA_PI_Y);
    s.height = read_word(image + LXA_PI_HEIGHT);
    s.words = m68k_read_memory_8(image + LXA_PI_WORDS);
    s.xres = m68k_read_memory_8(image + LXA_PI_XRES);
    s.yres = m68k_read_memory_8(image + LXA_PI_YRES);
    s.object = m68k_read_memory_8(image + LXA_PI_OBJECT) != 0;
    if (s.words != 1 && s.words != 2 && s.words != 4)
        s.data = 0;             /* not what pointerclass made */
    if (!s.data)
        s.height = 0;
    if (s.height > MAX_ROWS)
        s.height = MAX_ROWS;
    return s;
}

/* the first two planes of the image's BitMap become the sprite's rows */
static void read_bitmap(uint32_t image)
{
    sprite_t s = read_image(image);
    uint32_t bitmap = s.data ? m68k_read_memory_32(image + LXA_PI_BITMAP) : 0;
    int bpr, depth;

    if (!bitmap || !s.height || !lxa_ram_ptr(bitmap, OFF_BM_PLANES + 8) ||
        !lxa_ram_ptr(s.data, (uint32_t)(s.height + 2) * (uint32_t)s.words * 4))
        return;
    bpr = read_word(bitmap + OFF_BM_BPR);
    depth = m68k_read_memory_8(bitmap + OFF_BM_DEPTH);
    for (int p = 0; p < 2; p++)
    {
        uint32_t plane = p < depth ? m68k_read_memory_32(bitmap + OFF_BM_PLANES + 4 * (uint32_t)p) : 0;

        for (int y = 0; y < s.height; y++)
            for (int w = 0; w < s.words; w++)
                m68k_write_memory_16(s.data + (uint32_t)(2 * ((2 + 2 * y + p) * s.words + w)),
                                     plane && 2 * w < bpr ? read_word(plane + (uint32_t)(y * bpr + 2 * w)) : 0);
    }
}

static record_t *find_record(uint32_t window)
{
    for (int i = 0; i < g_record_count; i++)
        if (g_records[i].window == window)
            return &g_records[i];
    return NULL;
}

static record_t *new_record(uint32_t window)
{
    if (g_record_count == g_record_room)
    {
        int room = g_record_room ? 2 * g_record_room : 16;
        record_t *more = realloc(g_records, (size_t)room * sizeof(*more));

        if (!more)
            return NULL;
        g_records = more;
        g_record_room = room;
    }
    memset(&g_records[g_record_count], 0, sizeof(*g_records));
    g_records[g_record_count].window = window;
    return &g_records[g_record_count++];
}

/* A shell runs its commands in its own process: the command is what cli_Module says, 0
 * between two of them.  0 for all other tasks.  A program that sets cli_Module to 0 itself,
 * to stay in memory, counts as ended from then on: the host's pointer is back. */
static uint32_t running_command(uint32_t task)
{
    uint32_t cli = task && m68k_read_memory_8(task + OFF_LN_TYPE) == NT_PROCESS
                 ? m68k_read_memory_32(task + OFF_PR_CLI) << 2 : 0;

    return cli ? m68k_read_memory_32(cli + OFF_CLI_MODULE) : 0;
}

/* Kept once it is so: another program can get the same place in memory. */
static bool is_abandoned(pointer_t *p)
{
    if (p->task && (!lxa_is_live_task(p->task) || (p->command && running_command(p->task) != p->command)))
        p->abandoned = true;
    return p->abandoned;
}

/* the default pointer clears what SetPointer() left in the window, the others do not */
static void take(record_t *r, const pointer_t *p)
{
    r->now = *p;
    r->ticks = 0;
    g_set++;
    if (p->kind == LXA_POINTER_DEFAULT)
    {
        m68k_write_memory_32(r->window + OFF_W_POINTER, 0);
        m68k_write_memory_8(r->window + OFF_W_PTRH, 0);
        m68k_write_memory_8(r->window + OFF_W_PTRW, 0);
        m68k_write_memory_8(r->window + OFF_W_XOFF, 0);
        m68k_write_memory_8(r->window + OFF_W_YOFF, 0);
    }
}

static void set(uint32_t window, uint32_t kind, uint32_t image, bool later)
{
    record_t *r = find_record(window);
    pointer_t p = {.kind = (int)kind, .task = m68k_read_memory_32(m68k_read_memory_32(4) + EXECBASE_THISTASK)};

    if (!r && !(r = new_record(window)))
        return;
    p.command = running_command(p.task);
    if (kind == LXA_POINTERKIND_WINDOW)
    {
        p.sprite.data = m68k_read_memory_32(window + OFF_W_POINTER);
        p.sprite.height = m68k_read_memory_8(window + OFF_W_PTRH);
        p.sprite.x = (int8_t)m68k_read_memory_8(window + OFF_W_XOFF);
        p.sprite.y = (int8_t)m68k_read_memory_8(window + OFF_W_YOFF);
        p.sprite.words = 1;
    }
    else if (kind == LXA_POINTERKIND_OBJECT)
    {
        read_bitmap(image);
        p.sprite = read_image(image);
    }
    if (!later)
        take(r, &p);
    else
    {
        r->later = p;
        r->ticks = DELAY_TICKS;
    }
}

static void gone(uint32_t window)
{
    record_t *r = find_record(window);

    if (r)
        *r = g_records[--g_record_count];
}

static void tick(void)
{
    for (int i = 0; i < g_record_count; i++)
    {
        if (g_records[i].ticks && !--g_records[i].ticks)
            take(&g_records[i], &g_records[i].later);
        is_abandoned(&g_records[i].now);
    }
}

/* how wide a pixel of the screen is, in 35 ns */
static int screen_unit(uint16_t modes, bool board)
{
    if (board)
        return 2;               /* Picasso96 places the sprite as on a hires screen */
    return modes & VP_SUPERHIRES ? 1 : modes & VP_HIRES ? 2 : 4;
}

/* how wide a pixel of the pointer is, in 35 ns */
static int pointer_unit(const sprite_t *s, uint16_t modes, bool board)
{
    int screen = screen_unit(modes, board), unit;

    if (!s->object)
        return 4;
    switch (s->xres)
    {
        case XRES_140NS:
        case XRES_LORES:
            return 4;
        case XRES_70NS:
            return 2;
        case XRES_35NS:
            return 1;
        case XRES_HIRES:
            unit = 2;
            break;
        case XRES_SCREENRES:
            unit = screen;
            break;
        case XRES_DEFAULT:
            return board || screen == 1 ? 2 : 4;
        default:
            return screen;
    }
    /* the ones that are not absolute: twice as wide when a pixel would be too high */
    if (unit < 4 && (s->yres == YRES_HIGHASPECT || (s->yres == YRES_SCREENRESASPECT && (modes & VP_LACE))))
        unit *= 2;
    return unit;
}

/* what is shown now, and where on the front screen */
typedef struct
{
    uint32_t screen, window;
    bool abandoned;             /* its program is no more */
    display_t *display;
    uint16_t modes;
    bool board;
    int kind;
    sprite_t sprite;
    int left, top;              /* from the mouse, in pixels of the screen; on the board as it
                                 * says in the sprite, which is not where it is seen */
} shown_t;

static bool look_up(shown_t *now)
{
    uint32_t base = display_intuition_base();
    record_t *r;
    int unit, screen;

    memset(now, 0, sizeof(*now));
    if (!base || !g_base)
        return false;
    now->display = display_front_screen(&now->screen, &now->board);
    if (now->display)
        now->modes = read_word(now->screen + OFF_SCR_VP + OFF_VP_MODES);
    now->window = m68k_read_memory_32(base + OFF_IB_ACTWIN);
    r = now->window ? find_record(now->window) : NULL;
    if (r)
    {
        now->kind = r->now.kind;
        now->abandoned = is_abandoned(&r->now);
        now->sprite = r->now.sprite;
    }
    if (now->kind == LXA_POINTER_DEFAULT || now->kind == LXA_POINTER_BUSY)
        now->sprite = read_image(g_base + (now->kind == LXA_POINTER_BUSY ? LXA_PB_BUSY : 0));

    unit = pointer_unit(&now->sprite, now->modes, now->board);
    screen = screen_unit(now->modes, now->board);
    now->left = (now->sprite.object ? now->sprite.x : now->sprite.x + 1) * unit / screen;
    now->top = now->sprite.y * (now->modes & VP_LACE && !now->board ? 2 : 1);
    return true;
}

static void read_pixels(lxa_pointer_t *out, const sprite_t *s)
{
    for (int y = 0; y < s->height; y++)
        for (int w = 0; w < s->words; w++)
        {
            uint32_t at = s->data + (uint32_t)(4 * s->words + 4 * s->words * y + 2 * w);
            uint16_t a = read_word(at), b = read_word(at + 2 * (uint32_t)s->words);

            for (int x = 0; x < 16; x++)
                out->pixels[y * s->words * 16 + w * 16 + x] =
                    (uint8_t)((a >> (15 - x) & 1) | (b >> (15 - x) & 1) << 1);
        }
}

static void describe(const shown_t *now, lxa_pointer_t *out)
{
    const sprite_t *s = &now->sprite;
    uint32_t map = m68k_read_memory_32(now->screen + OFF_SCR_VP + OFF_VP_CM);
    int first = map ? read_word(map + OFF_CM_SPEVEN) : 16;

    memset(out, 0, sizeof(*out));
    out->kind = now->kind;
    out->window = now->window;
    out->width = s->words * 16;
    out->height = s->height;
    if (now->board)
    {
        /* one pixel of the board for each of the pointer's, whatever its resolution */
        out->left = s->object ? s->x : s->x + 1;
        out->top = s->y;
        out->pixel_width = out->pixel_height = 1;
    }
    else
    {
        out->left = now->left;
        out->top = now->top;
        out->pixel_width = (double)pointer_unit(s, now->modes, false) / screen_unit(now->modes, false);
        out->pixel_height = now->modes & VP_LACE ? 2 : 1;
    }
    for (int i = 1; i < 4; i++)
        out->colors[i] = display_get_color(now->display, (first + i) & 255);
    read_pixels(out, s);
}

/* The board keeps its copy until a pointer is set again or another one is to be seen;
 * on screens of up to 256 colors the colors are the screen's all the same. */
static void describe_board(const shown_t *now, lxa_pointer_t *out)
{
    if (!g_board.valid || g_board.set != g_set || g_board.window != now->window || g_board.screen != now->screen)
    {
        describe(now, &g_board.pointer);
        g_board.valid = true;
        g_board.set = g_set;
        g_board.window = now->window;
        g_board.screen = now->screen;
    }
    else if (!display_is_truecolor(now->display))
    {
        lxa_pointer_t live;

        describe(now, &live);
        memcpy(g_board.pointer.colors, live.colors, sizeof(live.colors));
    }
    *out = g_board.pointer;
}

bool pointer_shown(lxa_pointer_t *out)
{
    shown_t now;

    memset(out, 0, sizeof(*out));
    if (!look_up(&now) || !now.display)
        return false;
    if (now.board)
        describe_board(&now, out);
    else
        describe(&now, out);
    return true;
}

/* Nobody will show the pointer again: the program that has hidden it was stopped by an error
 * or has ended. */
bool pointer_abandoned(const lxa_pointer_t *pointer)
{
    shown_t now;

    for (int i = 0; i < pointer->width * pointer->height; i++)
        if (pointer->pixels[i])
            return false;
    return look_up(&now) && now.abandoned;
}

void pointer_frame(void)
{
    uint32_t sprite = g_base + LXA_PB_SPRITE, base;
    shown_t now;

    if (!look_up(&now))
        return;
    base = display_intuition_base();
    if (now.screen)
    {
        now.left += read_signed(base + OFF_IB_MOUSEX) - read_signed(now.screen + OFF_SCR_LEFT);
        now.top += read_signed(base + OFF_IB_MOUSEY) - read_signed(now.screen + OFF_SCR_TOP);
    }
    m68k_write_memory_32(sprite + OFF_SPR_DATA, now.sprite.data);
    m68k_write_memory_16(sprite + OFF_SPR_HEIGHT, (uint16_t)now.sprite.height);
    m68k_write_memory_16(sprite + OFF_SPR_X, (uint16_t)now.left);
    m68k_write_memory_16(sprite + OFF_SPR_Y, (uint16_t)now.top);
    m68k_write_memory_16(sprite + OFF_SPR_WORDS, (uint16_t)now.sprite.words);
    if (now.board && now.display)
    {
        lxa_pointer_t copy;

        describe_board(&now, &copy);    /* now, not when somebody asks for it */
    }
}

void pointer_reset(void)
{
    free(g_records);
    g_records = NULL;
    g_record_count = g_record_room = 0;
    g_base = 0;
    g_set = 0;
    memset(&g_board, 0, sizeof(g_board));
}

void pointer_emucall(uint32_t op, uint32_t d2, uint32_t d3, uint32_t d4, uint32_t d5)
{
    switch (op)
    {
        case LXA_POINTER_INIT:
            pointer_reset();
            g_base = d2;
            break;
        case LXA_POINTER_SET:
            set(d2, d3, d4, d5 != 0);
            break;
        case LXA_POINTER_GONE:
            gone(d2);
            break;
        case LXA_POINTER_TICK:
            tick();
            break;
        case LXA_POINTER_READ:
            read_bitmap(d2);
            g_set++;
            break;
    }
    pointer_frame();
}
