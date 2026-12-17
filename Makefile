# make          build the demo: ./alexdemo-64k
# make debug    build ./build/alexdemo-debug from the same source, with offline rendering, seek and time log
# make test     portable tests of score, ranges and callbacks
# make verify   all native checks including GPU and separate sanitizers
# make check    validate the shader offline and check the finished binary
# make clean    remove everything that was built

DEMO    := alexdemo-64k
SOURCES := main.m video.m audio.c synth.c score.c stage.c
HEADERS := $(wildcard src/*.h)

CC      := xcrun --sdk macosx clang
CFLAGS  := -arch arm64 -mmacosx-version-min=15.0 -O2 -std=gnu23 -fobjc-arc -fvisibility=hidden -fno-common \
           -Wall -Wextra -Wshadow -Werror -Wno-unused-command-line-argument
LIBS    := -framework Cocoa -framework Metal -framework QuartzCore -framework AudioToolbox -framework CoreAudio

$(DEMO): $(SOURCES:%=build/ship/%.o)
	$(CC) $(CFLAGS) -Wl,-dead_strip -Wl,-x $^ $(LIBS) -o $@
	codesign --force --sign - $@

debug: build/alexdemo-debug

build/alexdemo-debug: $(SOURCES:%=build/debug/%.o) build/debug/debug.m.o build/debug/records.c.o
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

check: $(DEMO) build/shader.metal
	xcrun metal -std=metal3.1 -Wall -Wextra -Werror -c build/shader.metal -o build/shader.air
	file $(DEMO)
	codesign --verify --strict --verbose=2 $(DEMO)
	otool -L $(DEMO)
	stat -f '%z bytes' $(DEMO)

clean:
	rm -rf build $(DEMO)

.PHONY: debug test check clean
# Portable checks need a C23 compiler with 16-byte vector support, no Apple SDK.
HOST_CC ?= clang
WARN := -Wall -Wextra -Wshadow -Werror -fno-common
TESTFLAGS := -std=gnu2x -O2 $(WARN)
PYTHON ?= python3
APP := build/alexdemo-debug
TIMES := 3 11 19.99 20 22 23 33 37.5 42.5 44.99 45 46 50 57.4 57.5 60 62.4
BENCH_TIMES ?= 3 11 19.99 20 22 27.5 28.125 29.5 30 33 37.5 40 42.5 45 46 50 57.5 60
REFERENCE ?=
.PHONY: test test-audio test-native test-render test-live sanitize asan tsan benchmark regression verify

test: build/score-test build/timeline-test build/records-test
	build/score-test
	build/timeline-test
	build/records-test

build/score-test: tests/score_test.c src/score.c $(HEADERS) Makefile
	@mkdir -p $(@D)
	$(HOST_CC) $(TESTFLAGS) $(filter %.c,$^) -lm -o $@

build/timeline-test: tests/timeline_test.c $(HEADERS) Makefile
	@mkdir -p $(@D)
	$(HOST_CC) $(TESTFLAGS) $< -lm -o $@

build/records-test: tests/records_test.c src/records.c $(HEADERS) Makefile
	@mkdir -p $(@D)
	$(HOST_CC) $(TESTFLAGS) -DLOG_FRAMES=3 $(filter %.c,$^) -pthread -lm -o $@

build/filters-test: src/synth.c
build/stage-test: src/stage.c
build/stage-test build/filters-test: build/%-test: tests/%_test.c src/score.c $(HEADERS) Makefile
	@mkdir -p $(@D)
	$(CC) $(TESTFLAGS) $< src/score.c -o $@

build/audio-test: tests/audio_test.c build/debug/synth.c.o build/debug/score.c.o $(HEADERS) Makefile
	$(CC) $(TESTFLAGS) -fno-fast-math $(filter %.c %.o,$^) -o $@

AUDIO_LIBS := -framework AudioToolbox -framework CoreAudio
build/output-test: tests/output_test.c src/audio.c $(HEADERS) Makefile
	@mkdir -p $(@D)
	$(CC) $(TESTFLAGS) -DDEBUG_BUILD $< $(AUDIO_LIBS) -o $@

test-audio: $(APP) build/audio-test build/filters-test build/output-test
	build/audio-test
	build/filters-test
	build/output-test
	$(APP) --wav build/track.wav
	$(PYTHON) tests/wav_test.py build/track.wav

test-native: test test-audio build/stage-test
	build/stage-test
	sh tests/cli.sh

build/video-test: tests/video_test.m src/video.m build/shader.metal build/debug/score.c.o build/debug/stage.c.o $(HEADERS) Makefile
	$(CC) $(CFLAGS) -DDEBUG_BUILD $< $(filter %.o,$^) $(LIBS) -o $@

test-render: $(APP) build/video-test
	build/video-test
	sh tests/cli.sh render
	$(APP) --frames build/frames $(TIMES)

test-live: $(APP)
	sh tests/cli.sh live

benchmark: $(APP)
	$(APP) --bench $(BENCH_TIMES)

regression:
	@test -n "$(REFERENCE)" || { echo "Set REFERENCE to an existing external PNG directory" >&2; exit 2; }
	@test "$(realpath $(REFERENCE))" != "$(abspath build/frames)" || { echo "Use an external reference" >&2; exit 2; }
	$(MAKE) test-render
	$(PYTHON) tests/images.py $(APP) "$(REFERENCE)" build/frames build/diff
	$(PYTHON) tests/transition.py $(APP)

SAN := -std=gnu23 -O1 -g $(WARN) -fno-omit-frame-pointer
ASAN := $(SAN) -fsanitize=address,undefined,float-cast-overflow -fno-sanitize-recover=all
TSAN := $(SAN) -fsanitize=thread
asan:
	@mkdir -p build/asan
	$(CC) $(ASAN) tests/audio_test.c src/score.c src/synth.c -o build/asan/audio
	$(CC) $(ASAN) tests/stage_test.c src/score.c -o build/asan/stage
	$(CC) $(ASAN) tests/timeline_test.c -o build/asan/timeline
	$(CC) $(ASAN) -DLOG_FRAMES=3 tests/records_test.c src/records.c -o build/asan/records
	$(CC) $(ASAN) -DDEBUG_BUILD tests/output_test.c $(AUDIO_LIBS) -o build/asan/output
	build/asan/audio
	build/asan/stage
	build/asan/timeline
	build/asan/records
	build/asan/output

tsan:
	@mkdir -p build/tsan
	$(CC) $(TSAN) -DLOG_FRAMES=3 tests/records_test.c src/records.c -o build/tsan/records
	$(CC) $(TSAN) -DDEBUG_BUILD tests/output_test.c $(AUDIO_LIBS) -o build/tsan/output
	build/tsan/records
	build/tsan/output

sanitize: asan tsan

verify: check test-native sanitize
	$(MAKE) regression REFERENCE="$(REFERENCE)"
	$(MAKE) test-live
