/* Mistakes on purpose: the compiler goes on after all but the last. */

#include <stdio.h>

struct Point { int x, y; };

static int sum(struct Point *p)
{
    return p->x + p->y + p->z;
}

int main(void)
{
    struct Point p;
    char *text = 5;
    int i;

    p = 3;
    for (i = 0; i < 3; i++)
        printf("%d %s\n", unknown, text);
    i = sum(p);
    return i
}
