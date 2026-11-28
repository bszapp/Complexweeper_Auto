// Windows ships msvcrt.dll with every Win7+ install, but it predates C99 and
// does not export the handful of math functions the solver uses. Zig's -lc
// would pull in the Universal CRT instead, which needs api-ms-win-crt-*.dll
// (absent on Win7 RTM, and only on SP1 after KB2999226). Linking msvcrt.dll
// directly keeps the executable a single file that runs on all Win7+ systems.

#include <math.h>

double log2(double x) {
    return log(x) * 1.4426950408889634073599246810019;
}

double log1p(double x) {
    double y = 1.0 + x;
    return log(y) - ((y - 1.0) - x) / y;
}

double hypot(double x, double y) {
    x = fabs(x);
    y = fabs(y);
    if (x < y) { double t = x; x = y; y = t; }
    if (x == 0.0) return x;
    double r = y / x;
    return x * sqrt(1.0 + r * r);
}

double fmin(double a, double b) {
    if (a != a) return b;
    if (b != b) return a;
    return a < b ? a : b;
}

double fmax(double a, double b) {
    if (a != a) return b;
    if (b != b) return a;
    return a > b ? a : b;
}

// Lanczos log-gamma; the solver only feeds it positive integers, but the
// reflection formula covers the rest of the domain as well.
double lgamma(double x) {
    static const double cof[6] = {
        76.18009172947146, -86.50532032941677, 24.01409824083091,
        -1.231739572450155, 0.1208650973866179e-2, -0.5395239384953e-5
    };
    if (x == 0.0 || x == -1.0) return INFINITY;
    if (x < 0.5)
        return log(3.14159265358979323846 / sin(3.14159265358979323846 * x)) -
               lgamma(1.0 - x);
    double y = x;
    double tmp = x + 5.5;
    tmp -= (x + 0.5) * log(tmp);
    double ser = 1.000000000190015;
    for (int j = 0; j < 6; j++) ser += cof[j] / ++y;
    return -tmp + log(2.5066282746310005 * ser / x);
}
