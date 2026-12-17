// Tools of the debug target. Nothing in here is compiled into the shipping binary.
#import <Metal/Metal.h>
#import "records.h"

bool debug_main(int argc, const char **argv);
extern bool debug_hidden;
extern double debug_end;
bool debug_report(void);
