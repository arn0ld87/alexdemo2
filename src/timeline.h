// Seconds at the CLI boundary. No floating-to-integer conversions before validation.
#ifndef TIMELINE_H
#define TIMELINE_H

#include "config.h"
#include <float.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

enum { MAX_TIMES = 100000 };
typedef struct { double start, end, step; unsigned count; } Range;

static inline bool playable(double a, double b)
{
    return a >= 0 && b <= LENGTH_SEC && a + 1.0 / RATE <= b;
}

static inline bool time_range(const char *text, Range *r)
{
    char *end;
    const double a = strtod(text, &end);
    if (end == text || !(a >= 0 && a <= LENGTH_SEC)) return false;
    *r = (Range){ a, a, 0, 1 };
    if (!*end) return true;
    if (*end++ != ':') return false;
    const char *part = end;
    const double b = strtod(part, &end);
    if (part == end || !(b >= a && b <= LENGTH_SEC) || *end++ != ':') return false;
    part = end;
    const double step = strtod(part, &end);
    if (part == end || *end || !isfinite(step) || step <= 0) return false;
    // Include a decimal endpoint that rounded just below an integral step count.
    // Tolerance is in steps, never an absolute duration added to the loop bound.
    const double n = (b - a) / step;
    if (!isfinite(n) || n >= MAX_TIMES) return false;
    const double count = 1 + floor(n + 8 * DBL_EPSILON * fmax(n, 1));
    if (count > MAX_TIMES) return false;
    *r = (Range){ a, b, step, (unsigned)count };
    return true;
}

static inline bool raw_range(double fps, double a, double b, Range *r)
{
    if (!playable(a, b) || !(fps > 0) || !isfinite(1 / fps)) return false;
    double n = (b - a) * fps;
    if (!isfinite(n)) return false;
    n = fmax(1, ceil(n - 8 * DBL_EPSILON * n));
    if (n > MAX_TIMES) return false;
    *r = (Range){ a, b, 1 / fps, (unsigned)n };
    return true;
}

#endif
