#include "records.h"
#include <math.h>
#include <pthread.h>
#include <time.h>

// No access from the audio thread. No callback captures an address inside the ring.
static Record ring[LOG_FRAMES];
static uint64_t count;
static unsigned pending;
static bool closed, waiting;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t drained = PTHREAD_COND_INITIALIZER;

bool record_complete(const Record *r)
{
    return r->encoded && r->scene_done && (!r->drawable || (r->film_done && r->presented));
}

uint64_t record_begin(double time, double called, double period)
{
    pthread_mutex_lock(&lock);
    if (closed) { pthread_mutex_unlock(&lock); return 0; }
    const uint64_t seq = ++count;
    Record *r = &ring[(seq - 1) % LOG_FRAMES];
    if (!r->sequence || record_complete(r)) pending++;
    *r = (Record){ .sequence = seq, .time = time, .called = called, .period = period };
    pthread_mutex_unlock(&lock);
    return seq;
}

static Record *writing(uint64_t seq)
{
    pthread_mutex_lock(&lock);
    Record *r = &ring[(seq - 1) % LOG_FRAMES];
    if (!closed && r->sequence == seq && !record_complete(r)) return r;
    pthread_mutex_unlock(&lock);
    return NULL;
}

static void publish(Record *r)
{
    if (record_complete(r)) {
        pending--;
        if (!pending && waiting) pthread_cond_signal(&drained);
    }
    pthread_mutex_unlock(&lock);
}

void record_encoded(uint64_t seq, double cpu, double wait, bool drawable)
{
    Record *r = writing(seq);
    if (!r) return;
    r->cpu = cpu;
    r->wait = wait;
    r->drawable = drawable;
    r->encoded = true;
    publish(r);
}

void record_gpu(uint64_t seq, bool film, GpuSpan span)
{
    Record *r = writing(seq);
    if (!r) return;
    if (film) r->film = span, r->film_done = true;
    else r->scene = span, r->scene_done = true;
    publish(r);
}

void record_panel(uint64_t seq, double shown, double error)
{
    Record *r = writing(seq);
    if (!r) return;
    r->shown = shown;
    r->error = error;
    r->presented = true;
    publish(r);
}

// Producer has stopped. A timeout only ends the wait, the mutex excludes all later writers.
unsigned records_close(unsigned timeout_ms, uint64_t *evicted)
{
    struct timespec deadline;
    clock_gettime(CLOCK_REALTIME, &deadline);
    deadline.tv_nsec += (long)timeout_ms * 1000000;
    deadline.tv_sec += deadline.tv_nsec / 1000000000;
    deadline.tv_nsec %= 1000000000;
    pthread_mutex_lock(&lock);
    waiting = true;
    while (pending && !pthread_cond_timedwait(&drained, &lock, &deadline)) {}
    closed = true;
    *evicted = count > LOG_FRAMES ? count - LOG_FRAMES : 0;
    const unsigned size = (unsigned)(count - *evicted);
    pthread_mutex_unlock(&lock);
    return size;
}

const Record *record_at(unsigned index)
{
    return &ring[((count > LOG_FRAMES ? count - LOG_FRAMES : 0) + index) % LOG_FRAMES];
}

double gpu_duration(GpuSpan s)
{
    return s.start > 0 && s.end > s.start ? s.end - s.start : NAN;
}

double gpu_total(GpuSpan scene, GpuSpan film)
{
    const double overlap = fmin(scene.end, film.end) - fmax(scene.start, film.start);
    return gpu_duration(scene) + gpu_duration(film) - fmax(0, overlap);
}
