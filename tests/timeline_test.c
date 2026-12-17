#include "../src/timeline.h"
#include <assert.h>
#include <stdio.h>

int main(void)
{
    Range r;
    assert(time_range("1:1:1e-15", &r) && r.count == 1);
    assert(time_range("0:0.3:0.1", &r) && r.count == 4);
    assert(time_range("0:9.9999:.0001", &r) && r.count == MAX_TIMES);
    assert(!time_range("0:10:.0001", &r));
    assert(!time_range("0:60:1e-320", &r));
    assert(!time_range("0:1:inf", &r));
    assert(!time_range("1:0:1", &r));
    assert(!time_range("1::1", &r));
    assert(!time_range("1:2:1x", &r));
    assert(!time_range("NaN", &r));
    assert(!time_range("1e300", &r));
    assert(!time_range("-1", &r));
    assert(!playable(0, 0.000001) && playable(0, 1.0 / RATE));
    assert(playable(1, 1 + 1.0 / RATE));
    assert(!playable(-1, 0) && !playable(1, 0) && !playable(1, INFINITY));
    assert(raw_range(60, 0, 62.5, &r) && r.count == 3750);
    assert(!raw_range(1e99, 0, 1, &r) && !raw_range(1, 0, 0, &r));
    puts("timeline: inclusive stills, exclusive video, bounded sample intervals");
}
