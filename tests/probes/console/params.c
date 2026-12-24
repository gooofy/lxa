/*
 * Probe (Phase 281): control sequences with more parameters, or more bytes,
 * than a console keeps: which parameters count, and what is printed after it.
 */
#include "conmap.h"

static char seq[700];
static char *p;

static void begin(void) { p = seq; *p++ = (char)0x9b; }
static void put(const char *s) { while (*s) *p++ = *s++; }
static void end(const char *s) { put(s); *p = 0; con(seq); }

/* n parameters, all of them other but the k-th (from 1) */
static void params(int n, int k, const char *kth, const char *other)
{
    int i;

    for (i = 1; i <= n; i++) {
        if (i > 1)
            *p++ = ';';
        put(i == k ? kth : other);
    }
}

static void pens(void)
{
    ps_kv("fg", cu->cu_FgPen);
    ps_kv("bg", cu->cu_BgPen);
    ps_kv("style", cu->cu_AlgoStyle);
    ps_kv("mode", cu->cu_DrawMode);
}

static void show(const char *name, int n)
{
    probe_s(name);
    probe_ch(' ');
    probe_dec(n);
    pens();
    con("\2330mHE");        /* with the default pens, for the map */
    ps_kv("XCP", cu->cu_XCP);
    ps_kv("YCP", cu->cu_YCP);
    con_map();
    probe_ch('\n');
    con("\2330m\f");
}

static void sgr(const char *s)
{
    con(s);
    probe_s(s + 1);
    show("", 0);
}

static void events(const char *name)
{
    int i;

    probe_s(name);
    for (i = 0; i < (int)sizeof(cu->cu_RawEvents); i++)
        ps_kx("", cu->cu_RawEvents[i], 2);
    probe_ch('\n');
}

int main(void)
{
    static const int counts[] = { 1, 2, 7, 8, 9, 10, 15, 16, 17, 20, 40, 100 };
    static const int zeros[] = { 10, 29, 30, 31, 61, 62, 63, 64, 100, 254, 255, 256, 400 };
    int i, k;

    if (!cm_init())
        return 20;
    w = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 20, WA_Width, 72, WA_Height, 45,
                       WA_Title, (ULONG)"C", WA_Activate, TRUE, TAG_END);
    if (!w)
        return 20;
    Delay(25);
    if (!con_open())
        return 20;

    P_SECTION("rendition, all kinds");
    sgr("\2330;1;3;4;7;31;42m");
    sgr("\2330;1;3;4;7;31;42;33m");
    sgr("\2330;1;3;4;7;31;42;33;44m");
    sgr("\2330;1;3;4;7;31;42;33;44;23;24;27;22;32;43;3;4;7;33;41m");
    sgr("\2331;3;4;7;31;42;33;0m");
    sgr("\2331;3;4;7;31;42;33;44;0m");

    P_SECTION("pen 3 in the last of n parameters");
    for (i = 0; i < (int)(sizeof(counts) / sizeof(counts[0])); i++) {
        begin(); params(counts[i], counts[i], "33", "23"); end("m");
        show("n", counts[i]);
    }

    P_SECTION("pen 3 in the last of n parameters, the limit");
    for (k = 21; k < 40; k++) {
        begin(); params(k, k, "33", "23"); end("m");
        probe_s("n ");
        probe_dec(k);
        ps_kv("fg", cu->cu_FgPen);
        probe_ch('\n');
        con("\2330m");
    }

    P_SECTION("pen 3 in parameter k of 40");
    for (k = 1; k <= 40; k++) {
        begin(); params(40, k, "33", "23"); end("m");
        probe_s("k ");
        probe_dec(k);
        ps_kv("fg", cu->cu_FgPen);
        probe_ch('\n');
        con("\2330m");
    }

    P_SECTION("values are 16 bit wide, a negative one ends the list");
    sgr("\233289m");
    sgr("\23365569m");
    sgr("\233655360033m");
    sgr("\2331;32767;32m");
    sgr("\2331;32768;32m");
    sgr("\2331;65535;32m");

    P_SECTION("empty parameters, then pen 3");
    for (i = 0; i < (int)(sizeof(counts) / sizeof(counts[0])); i++) {
        begin(); params(counts[i], counts[i], "33", ""); end("m");
        show("n", counts[i]);
    }

    P_SECTION("cursor position 2;3 with surplus parameters");
    for (i = 1; i < (int)(sizeof(counts) / sizeof(counts[0])); i++) {
        begin(); put("2;3");
        for (k = 2; k < counts[i]; k++)
            put(";1");
        end("H");
        show("n", counts[i]);
    }

    P_SECTION("leading zeros before 33");
    for (i = 0; i < (int)(sizeof(zeros) / sizeof(zeros[0])); i++) {
        begin();
        for (k = 0; k < zeros[i]; k++)
            put("0");
        end("33m");
        show("zeros", zeros[i]);
    }

    P_SECTION("intermediate after many bytes: cursor off, on");
    for (i = 1; i >= 0; i--) {
        begin();
        for (k = 0; k < 100; k++)
            put("0");
        end(i ? "0 p" : "1 p");
        probe_s(i ? "off" : "on");
        con_map();
        probe_ch('\n');
    }

    P_SECTION("raw events");
    events("none");
    con("\2331;2;3;4;5;6;7{");           events("7 set");
    con("\2331;2;3;4;5;6;7}");           events("7 reset");
    con("\2331;2;3;4;5;6;7;8{");         events("8 set");
    con("\2331;2;3;4;5;6;7;8}");         events("8 reset");
    con("\2331;2;3;4;5;6;7;8;9{");       events("9 set");
    con("\2331;2;3;4;5;6;7;8;9}");       events("9 reset");
    con("\2331;2;3;4;5;6;7;8;9;10;11;12;13;14;15;16;17;18;19;20{"); events("20 set");
    con("\2331;2;3;4;5;6;7;8;9;10;11;12;13;14;15;16;17;18;19;20}"); events("20 reset");

    con_close();
    CloseWindow(w);
    cm_exit();
    return 0;
}
