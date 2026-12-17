#include "../src/records.h"
#include <assert.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdatomic.h>

static _Atomic bool go;
static void *late(void *data)
{
    (void)data;
    while (!atomic_load(&go)) {}
    for (unsigned i = 0; i < 10000; i++) {
        record_panel(1, 200, 999);              // ticket 1 is now ticket 4
        record_gpu(3, false, (GpuSpan){ 1, 2 });
    }
    return NULL;
}

int main(void)
{
    assert(LOG_FRAMES == 3);
    assert(presentation_gap(1.0 / 60, 1.0 / 120));
    assert(!presentation_gap(1.0 / 60, 1.0 / 60));
    assert(!presentation_gap(NAN, 1.0 / 60));
    assert(gpu_total((GpuSpan){1, 3}, (GpuSpan){2, 4}) == 3);
    assert(gpu_total((GpuSpan){1, 3}, (GpuSpan){5, 6}) == 3);
    assert(isnan(gpu_total((GpuSpan){0}, (GpuSpan){5, 6})));
    pthread_t writer;
    assert(!pthread_create(&writer, NULL, late, NULL));
    for (int i = 1; i <= 4; i++) {
        const uint64_t seq = record_begin(i, 0, 1.0 / 120);
        record_encoded(seq, 1, 2, i != 4);
        if (i != 3) record_gpu(seq, false, (GpuSpan){1, 2});
        if (i == 2) {
            record_panel(seq, 0, NAN);         // explicit drop
            record_gpu(seq, true, (GpuSpan){2, 3});
        }
    }
    go = true;
    uint64_t evicted;
    assert(records_close(1, &evicted) == 3 && evicted == 1);
    record_panel(3, 5, 6);                     // post-timeout delivery
    assert(record_at(0)->sequence == 2 && record_complete(record_at(0)));
    assert(record_at(0)->presented && !record_at(0)->shown);
    assert(record_at(1)->sequence == 3 && !record_complete(record_at(1)) && !record_at(1)->presented);
    assert(record_at(2)->sequence == 4 && !record_at(2)->drawable && !record_at(2)->shown);
    assert(!pthread_join(writer, NULL));
    puts("records: wrap, no drawable, drop, pending, stale and late handlers, GPU union");
}
