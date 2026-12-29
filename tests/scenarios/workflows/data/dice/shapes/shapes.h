/* What the modules know of each other. */

typedef struct Shape {
    const char *name;
    int width, height;
    int (*area)(const struct Shape *);
} Shape;

extern const Shape all_shapes[];
extern const int number_of_shapes;

void draw(const Shape *);
