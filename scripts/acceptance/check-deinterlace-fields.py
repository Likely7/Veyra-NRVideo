"""Compare hardware off/on fields.csv from veyra_network_interlace_tests --field-signatures.

For constant-rate interlaced clips on processors which retain the original
scanlines. Hash only the native field, never the interpolated lines.
"""
import argparse
import csv
from pathlib import Path


def read(path):
    with path.open(newline="", encoding="ascii") as source:
        for row in csv.DictReader(source):
            yield {name: int(value) for name, value in row.items()}


def compare(source, output):
    count = failures = 0
    for picture in source:
        for field in (0, 1):
            frame = next(output, None)
            if frame is None:
                raise ValueError("output ended before the last field")
            parity = ("even", "odd")[field ^ (1 - picture["topFirst"])]
            expected = 2 * picture["frame"] + field
            if (frame["pass"] != picture["pass"] or frame["frame"] != expected
                    or picture[parity] != frame[parity]
                    or (field == 0 and abs(frame["pts100ns"] - picture["pts100ns"]) > 1)):
                if failures < 5:
                    print(f'Field mismatch at pass {picture["pass"]}, output {expected}, {parity} lines')
                failures += 1
            count += 1
    if not count or next(output, None) is not None:
        raise ValueError("empty source or unexpected trailing fields")
    print(f"Matched {count - failures}/{count} native fields")
    return int(failures != 0)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("off", type=Path)
    parser.add_argument("on", type=Path)
    args = parser.parse_args()
    raise SystemExit(compare(read(args.off), read(args.on)))
