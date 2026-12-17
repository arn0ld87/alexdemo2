"""Independent IEEE float WAV validator. No third-party modules or fast math."""
import array
import math
from pathlib import Path
import struct
import sys

RATE = 48000
FRAMES = 3000000


def check(path):
    with path.open("rb") as f:
        header = struct.unpack("<4sI4s4sIHHIIHH4sI", f.read(44))
        expected = (b"RIFF", 36 + FRAMES * 8, b"WAVE", b"fmt ", 16, 3, 2,
                    RATE, RATE * 8, 8, 32, b"data", FRAMES * 8)
        if header != expected or path.stat().st_size != 44 + FRAMES * 8:
            raise ValueError(f"{path} wrong format or length {header}")
        frames = array.array("f")
        frames.fromfile(f, FRAMES * 2)
    if sys.byteorder != "little":
        frames.byteswap()
    if not all(map(math.isfinite, frames)):
        raise ValueError("nonfinite samples")
    for c in range(2):
        data = frames[c::2]
        peak = max(map(abs, data))
        dc = sum(data) / FRAMES
        windows = [sum(x*x for x in data[i:i+RATE]) for i in range(0, FRAMES, RATE)]
        rms = math.sqrt(sum(windows) / FRAMES)
        quiet = math.sqrt(min(windows[:-1]) / RATE)
        print(f"channel {c} peak {peak:.8f} RMS {rms:.7f} DC {dc:.8f} quietest full second {quiet:.7f}")
        if not (0.8 <= peak <= 0.8600002 and .14 <= rms <= .17 and abs(dc) <= .0005 and quiet > .005):
            raise ValueError(f"channel {c} outside full mix bounds")
        if any(0 < abs(x) < 2**-126 for x in data):
            raise ValueError("subnormal output")
    if frames[0::2] == frames[1::2]:
        raise ValueError("identical channels")


if __name__ == "__main__":
    check(Path(sys.argv[1]))
