// Debug builds only. Metal handlers may outlive both a ring turn and the report.
#ifndef RECORDS_H
#define RECORDS_H
#include <stdbool.h>
#include <stdint.h>
#ifndef LOG_FRAMES
#define LOG_FRAMES 65536
#endif

typedef struct { double start, end; } GpuSpan;
typedef struct {
    uint64_t sequence;
    double time, called, cpu, wait, period;     // seconds
    GpuSpan scene, film;
    double shown, error;
    bool encoded, drawable, scene_done, film_done, presented;
} Record;

uint64_t record_begin(double time, double called, double period);
void record_encoded(uint64_t seq, double cpu, double wait, bool drawable);
void record_gpu(uint64_t seq, bool film, GpuSpan span);
void record_panel(uint64_t seq, double shown, double error);
// After close the ring is frozen. Only the reporting thread reads it.
unsigned records_close(unsigned timeout_ms, uint64_t *evicted);
const Record *record_at(unsigned index);
bool record_complete(const Record *record);
static inline bool presentation_gap(double interval, double period)
{
    return period > 0 && interval > 1.5 * period;
}
double gpu_duration(GpuSpan span);
double gpu_total(GpuSpan scene, GpuSpan film);
#endif
