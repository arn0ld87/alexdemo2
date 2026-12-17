"""Check actual motion through the first pick and the rack focus, at 60 Hz."""
import subprocess
import sys
from PIL import Image, ImageChops, ImageStat

SIZE = (1280, 832)
FPS = 60


def check(app, start, end, maximum):
    args = [app, "--size", *map(str, SIZE), "--raw", str(FPS), str(start), str(end)]
    with subprocess.Popen(args, stdout=subprocess.PIPE) as proc:
        previous = None
        jumps = []
        brightness = []
        count = round(FPS * (end - start))
        for _ in range(count):
            data = proc.stdout.read(SIZE[0] * SIZE[1] * 4)
            if len(data) != SIZE[0] * SIZE[1] * 4:
                raise ValueError("short RAW frame")
            current = Image.frombytes("RGBA", SIZE, data).convert("L")
            brightness.append(ImageStat.Stat(current).mean[0])
            if previous is not None:
                jumps.append(ImageStat.Stat(ImageChops.difference(current, previous)).mean[0])
            previous = current
        if proc.stdout.read(1) or proc.wait():
            raise ValueError("unexpected RAW length or render failure")
    print(f"{start}–{end} s, {count} frames, max luma step {max(jumps):.3f}")
    if min(brightness) < 5 or max(jumps) > maximum or max(jumps) < 1:
        raise ValueError("black, frozen or discontinuous transition")


if __name__ == "__main__":
    check(sys.argv[1], 27.5, 28.75, 9)
    check(sys.argv[1], 29.5, 30.2, 15)
