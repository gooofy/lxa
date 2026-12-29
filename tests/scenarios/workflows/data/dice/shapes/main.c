#include <stdio.h>
#include "shapes.h"

int main(int argc, char **argv)
{
    int i;

    for (i = 0; i < number_of_shapes; i++) {
        printf("%s, %d x %d, area %d\n", all_shapes[i].name, all_shapes[i].width, all_shapes[i].height,
            all_shapes[i].area(&all_shapes[i]));
        draw(&all_shapes[i]);
    }
    if (argc > 1)       /* any argument: the program fails */
        return 10;
    printf("%d shapes\n", number_of_shapes);
    return 0;
}
