/* Counts the words of a file: files, strings, memory, sorting, printf(). */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

typedef struct Word {
    struct Word *next;
    int count;
    char text[1];
} Word;

static Word *table[64];
static int different;

static Word *find(const char *text)
{
    unsigned hash = 0;
    const char *p;
    Word *w;

    for (p = text; *p; p++)
        hash = hash * 31 + (unsigned char)*p;
    for (w = table[hash % 64]; w; w = w->next)
        if (strcmp(w->text, text) == 0)
            return w;
    w = malloc(sizeof(Word) + strlen(text));
    if (!w) {
        fprintf(stderr, "no memory\n");
        exit(20);
    }
    w->count = 0;
    strcpy(w->text, text);
    w->next = table[hash % 64];
    table[hash % 64] = w;
    different++;
    return w;
}

static int by_count(const void *a, const void *b)
{
    const Word *x = *(const Word **)a, *y = *(const Word **)b;

    return y->count != x->count ? y->count - x->count : strcmp(x->text, y->text);
}

int main(int argc, char **argv)
{
    char line[256], *p, *end;
    int lines = 0, words = 0, i, n = 0;
    long bytes = 0;
    Word **all, *w;
    FILE *in;

    if (argc != 2) {
        printf("usage: %s <file>\n", argv[0]);
        return 5;
    }
    in = fopen(argv[1], "r");
    if (!in) {
        printf("%s: cannot be read\n", argv[1]);
        return 10;
    }
    while (fgets(line, sizeof(line), in)) {
        lines++;
        bytes += strlen(line);
        for (p = line; *p; p = end) {
            while (*p && !isalpha(*p))
                p++;
            for (end = p; isalnum(*end) || *end == '_'; end++)
                *end = tolower(*end);
            if (end > p) {
                if (*end)
                    *end++ = 0;
                find(p)->count++;
                words++;
            }
        }
    }
    fclose(in);
    all = calloc(different, sizeof(Word *));
    for (i = 0; i < 64; i++)
        for (w = table[i]; w; w = w->next)
            all[n++] = w;
    qsort(all, n, sizeof(Word *), by_count);
    printf("%d lines, %d words, %d different, %ld bytes (0x%04lx)\n", lines, words, n, bytes, bytes);
    for (i = 0; i < n && i < 8; i++)
        printf("%5d  %-10s|%10.3s|%+d%%\n", all[i]->count, all[i]->text, all[i]->text, 100 * all[i]->count / words);
    return 0;
}
