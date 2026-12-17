# make          build the demo: ./alexdemo-64k
# make debug    build ./build/alexdemo-debug from the same source, with offline rendering, seek and time log
# make test     check the score against the rules of DIRECTION.md
# make check    validate the shader offline and check the finished binary
# make clean    remove everything that was built

DEMO    := alexdemo-64k
SOURCES := main.m video.m audio.c synth.c score.c stage.c
HEADERS := $(wildcard src/*.h)

CC      := xcrun --sdk macosx clang
CFLAGS  := -arch arm64 -mmacosx-version-min=15.0 -O2 -std=gnu23 -fobjc-arc -fvisibility=hidden \
           -Wall -Wextra -Wshadow -Wno-unused-command-line-argument
LIBS    := -framework Cocoa -framework Metal -framework QuartzCore -framework AudioToolbox -framework CoreAudio

$(DEMO): $(SOURCES:%=build/ship/%.o)
	$(CC) $(CFLAGS) -Wl,-dead_strip -Wl,-x $^ $(LIBS) -o $@
	codesign --force --sign - $@

debug: build/alexdemo-debug

build/alexdemo-debug: $(SOURCES:%=build/debug/%.o) build/debug/debug.m.o
	$(CC) $(CFLAGS) $^ $(LIBS) -framework ImageIO -framework UniformTypeIdentifiers -o $@

build/ship/%.o: src/% $(HEADERS) Makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@

build/debug/%.o: src/% $(HEADERS) Makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -g -DDEBUG_BUILD -c $< -o $@

# The shader travels as plain text inside the binary and is compiled at start-up.
build/shader.metal: src/config.h src/shader.metal
	@mkdir -p $(@D)
	cat $^ > $@

build/ship/video.m.o build/debug/video.m.o: build/shader.metal
build/ship/synth.c.o build/debug/synth.c.o: CFLAGS += -O3 -ffast-math

test: build/score-test
	build/score-test

build/score-test: tests/score_test.c src/score.c $(HEADERS) Makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) tests/score_test.c src/score.c -o $@

check: $(DEMO) build/shader.metal
	xcrun metal -std=metal3.1 -Wall -Wextra -c build/shader.metal -o build/shader.air
	file $(DEMO)
	codesign --verify --strict --verbose=2 $(DEMO)
	otool -L $(DEMO)
	stat -f '%z bytes' $(DEMO)

clean:
	rm -rf build $(DEMO)

.PHONY: debug test check clean
