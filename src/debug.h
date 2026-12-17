// Tools of the debug target. Nothing in here is compiled into the shipping binary.
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>
#include <stdbool.h>

// Reads the options and calls audio_prepare(). Returns true when the job is done without a window.
bool debug_main(int argc, const char **argv);

// Records the CPU and GPU time and the presentation of one live frame.
void debug_frame(id<MTLCommandBuffer> commands, CAMetalDisplayLinkUpdate *update, double time);

// Prints the summary of a live run and writes the per-frame log.
void debug_report(void);
