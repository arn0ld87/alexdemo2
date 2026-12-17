// Tools of the debug target. Nothing in here is compiled into the shipping binary.
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>
#include <stdbool.h>

// Reads the options and calls audio_prepare(). Returns true when the job is done without a window.
bool debug_main(int argc, const char **argv);

// Set by --hidden: the window is invisible, lets clicks through and takes no focus.
extern bool debug_hidden;

// Records one live frame: its scene with CPU and GPU time, then its presentation. `called` is the host time at which
// the work on the frame began. Returns the number of the record.
unsigned int debug_scene(id<MTLCommandBuffer> scene, double time, double called);
void debug_present(id<MTLDrawable> drawable, unsigned int number);

// Prints the summary of a live run and writes the per-frame log.
void debug_report(void);
