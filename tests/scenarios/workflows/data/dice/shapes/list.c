#include "shapes.h"

static int whole(const Shape *s)
{
    return s->width * s->height;
}

static int half(const Shape *s)
{
    return s->width * s->height / 2;
}

const Shape all_shapes[] = {
    { "square", 6, 3, whole },
    { "triangle", 8, 4, half },
};
const int number_of_shapes = sizeof(all_shapes) / sizeof(all_shapes[0]);
