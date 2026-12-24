/*
 * bigcount.h - control sequences with counts up to 32767 in a full-size window
 * (probes bigcount and bigcols).
 */
#ifndef LXA_BIGCOUNT_H
#define LXA_BIGCOUNT_H

#include <dos/dos.h>
#include <clib/dos_protos.h>
#include "conmap.h"
#include <inline/dos.h>

extern struct DosLibrary *DOSBase;

/* many times what 3.1 needs (0-6 ticks), a fraction of 999 single scrolls */
#define MAX_TICKS 25

static LONG cols, rows;
static char text[2048];

static LONG now(void)
{
    struct DateStamp d;

    DateStamp(&d);
    return d.ds_Minute * 50 * 60 + d.ds_Tick;
}

static LONG lit(LONG c, LONG r)
{
    LONG x = cm_x0() + c * 8, y = cm_y0() + r * 8;
    LONG stem = ReadPixel(w->RPort, x + 1, y + 3);

    /* a point of E's stem, which the cursor turns into the other pen */
    return stem && stem == (ReadPixel(w->RPort, x, y + 7) ? 2 : 1);
}

/* row r shows its number in binary: the first five and the last column */
static void screen(void)
{
    LONG r, k, v;

    probe_s(" rows");
    for (r = 0; r < rows; r++) {
        for (v = 0, k = 0; k < 5; k++)
            v = v * 2 + lit(k, r);
        probe_ch(' ');
        probe_dec(v);
        if (lit(cols - 1, r))
            probe_ch('+');
    }
}

static void fill(void)
{
    LONG r, k;
    char *p = text;

    *p++ = '\f';
    for (r = 0; r < rows; r++) {
        for (k = 4; k >= 0; k--)
            *p++ = ((r + 1) >> k) & 1 ? 'E' : ' ';
        *p++ = r < rows - 1 ? '\n' : 0;
    }
    con(text);
}

static char *number(char *p, LONG v)
{
    char d[8];
    int n = 0;

    do {
        d[n++] = '0' + v % 10;
        v /= 10;
    } while (v);
    while (n)
        *p++ = d[--n];
    return p;
}

static void at(LONG row, LONG col)
{
    char s[24], *p = s;

    *p++ = (char)0x9b;
    p = number(p, row + 1);
    *p++ = ';';
    p = number(p, col + 1);
    *p++ = 'H';
    *p = 0;
    con(s);
}

static void counts(const char *name, char final, LONG row, LONG col, const LONG *n)
{
    char s[24], *p;
    LONG t;

    P_SECTION(name);
    for (; *n >= 0; n++) {
        fill();
        at(row, col);
        p = s;
        *p++ = (char)0x9b;
        p = number(p, *n);
        *p++ = final;
        *p = 0;
        t = now();
        con(s);
        t = now() - t;
        ps_kv("n", *n);
        ps_kv("XCP", cu->cu_XCP);
        ps_kv("YCP", cu->cu_YCP);
        ps_kv("XCCP", cu->cu_XCCP);
        ps_kv("YCCP", cu->cu_YCCP);
        screen();
        /* 3.1 takes about as long itself for 32767 columns */
        if (t > MAX_TICKS && !(*n > 9999 && (final == 'C' || final == 'D')))
            probe_s(" SLOW");
        probe_ch('\n');
    }
}

static int big_open(void)
{
    if (!cm_init())
        return 0;
    w = OpenWindowTags(NULL, WA_Left, 0, WA_Top, 11, WA_Width, 640, WA_Height, 240,
                       WA_Title, (ULONG)"C", WA_Activate, TRUE, TAG_END);
    if (!w)
        return 0;
    Delay(10);
    if (!con_open())
        return 0;
    cols = cu->cu_XMax + 1;
    rows = cu->cu_YMax + 1;
    ps_kv("cols", cols);
    ps_kv("rows", rows);
    probe_ch('\n');

    return 1;
}

static void big_close(void)
{
    con_close();
    CloseWindow(w);
    cm_exit();
}

#endif
