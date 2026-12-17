"""Compare against an explicitly supplied set. Never create or approve references."""
import argparse
import subprocess
from pathlib import Path
from PIL import Image, ImageChops, ImageStat

TIMES = (3, 11, 19.99, 20, 22, 23, 33, 37.5, 42.5, 44.99, 45, 46, 50, 57.4, 57.5, 60, 62.4)


ATTEMPTS = 3


def difference(reference, candidate, name, output):
    a, b = [Image.open(folder / name).convert("RGB") for folder in (reference, candidate)]
    if a.size != b.size:
        raise ValueError(f"{name} size mismatch")
    delta = ImageChops.difference(a, b)
    delta.point(lambda x: min(255, 16 * x)).save(output / name)
    mean = max(ImageStat.Stat(delta).mean)
    peak = max(upper for _, upper in delta.getextrema())
    tail = sum(n for i, n in enumerate(delta.histogram()) if i % 256 > 2) / (3 * a.width * a.height)
    print(f"{name} max channel MAE {mean:.6f}, max {peak}, fraction >2 {tail:.8f}")
    return mean <= 0.05 and tail <= 0.0001 and peak <= 16


def compare(app, reference, candidate, output):
    if len({p.resolve() for p in (reference, candidate, output)}) != 3:
        raise ValueError("use distinct reference, candidate and difference directories")
    output.mkdir(parents=True, exist_ok=True)
    failed = []
    for time in TIMES:
        name = f"{time:07.3f}.png"
        # About one render in ten differs in a few pixels on the M3, with the original code as well.
        # The limits stay. A real change fails every attempt, a stray pixel does not come back.
        for attempt in range(1, ATTEMPTS + 1):
            if difference(reference, candidate, name, output):
                break
            if attempt == ATTEMPTS:
                failed.append(name)
            else:
                print(f"{name} over the limit, render {attempt + 1} of {ATTEMPTS}")
                subprocess.run([app, "--frames", str(candidate), str(time)], check=True, stderr=subprocess.DEVNULL)
    if failed:
        raise SystemExit(f"inspect differences in {failed}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("app")
    for arg in ("reference", "candidate", "differences"):
        parser.add_argument(arg, type=Path)
    args = parser.parse_args()
    compare(args.app, args.reference, args.candidate, args.differences)
