#include <stdio.h>
#include "shapes.h"

void draw(const Shape *s)
{
    int x, y;

    for (y = 0; y < s->height; y++) {
        for (x = 0; x < s->width; x++)
            putchar(s->area(s) == s->width * s->height || x * s->height <= y * s->width ? '*' : ' ');
        putchar('\n');
    }
}
