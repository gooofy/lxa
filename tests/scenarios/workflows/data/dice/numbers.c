/* Floating point: constants, conversions, the mathematical library, printf(). */

#include <stdio.h>
#include <stdlib.h>
#include <math.h>

typedef struct { double x, y; float w; } Point;

static double integral(double (*f)(double), double from, double to, int steps)
{
    double h = (to - from) / steps, sum = (f(from) + f(to)) / 2.0;
    int i;

    for (i = 1; i < steps; i++)
        sum += f(from + i * h);
    return sum * h;
}

static double bell(double x)
{
    return exp(-x * x);
}

int main(void)
{
    /* the compiler multiplies powers of ten for these: the last bits show how */
    static const double small[] = { 1.5e-10, 6.25e-23, 1.2345678901234567890123456, 9.109e-31 };
    static const float single[] = { 1.5e-10f, 0.000123f, 6.674e-11f, 2.5e23f };
    static const char *const text[] = { "3.25", "-1e-3", "6.02e23", "0.1" };
    double pi = 4.0 * atan(1.0), x;
    float third = 1.0f / 3.0f;
    Point p = { 1.5, -2.25, 0.75f };
    int i;

    printf("pi %.12f, third %.6f, %e, %g\n", pi, third, 1.0 / 3.0, 1.0 / 1024.0);
    for (i = 0; i <= 6; i++) {
        x = i * pi / 6.0;
        printf("%d  %9.6f %9.6f %9.6f %12.6f\n", i, sin(x), cos(x), sqrt(x), pow(1.5, x));
    }
    for (i = 0; i < 4; i++)
        printf("%08lx %08lx  %08lx\n", ((unsigned long *)&small[i])[0], ((unsigned long *)&small[i])[1],
               *(unsigned long *)&single[i]);
    for (i = 0; i < 4; i++) {
        x = atof(text[i]);
        printf("%-8s %14.6e %d\n", text[i], x, x > 1.0);
    }
    printf("integral %.8f, root of pi %.8f\n", integral(bell, -5.0, 5.0, 200), sqrt(pi));
    printf("length %.6f, weighted %.6f\n", sqrt(p.x * p.x + p.y * p.y), p.w * (p.x + p.y));
    printf("%d %d %u %ld\n", (int)-2.75, (int)(2.75 + 0.5), (unsigned)4000000000.0, (long)1e6);
    printf("log %.8f, log10 %.8f, floor %.1f, ceil %.1f\n", log(10.0), log10(2.0), floor(-1.5),
        ceil(-1.5));
    return 0;
}
