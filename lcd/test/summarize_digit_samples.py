#!/usr/bin/env python3
"""Summarize SAMPLE records from the touchscreen digit test's serial log."""

import argparse
import binascii
import dataclasses
import re
import statistics
import struct
import sys
import zlib
from pathlib import Path


SAMPLE_PATTERN = re.compile(
    r"^SAMPLE,(\d+),(\d+),(\d+),(\d+),([01]),(\d+)$"
)
IMAGE_PATTERN = re.compile(r"^IMAGE,(\d+),(\d+),(\d+),(\d+),(\d+),(.+)$")
IMAGE_SIZE = 28
PNG_SCALE = 8


@dataclasses.dataclass
class Sample:
    index: int
    box: int
    actual: int
    predicted: int
    latency_us: int
    pixels: bytes | None = None


def read_samples(path: Path) -> list[Sample]:
    samples = []
    malformed = 0
    current_sample = None

    with path.open(encoding="utf-8", errors="replace") as log:
        for line_number, line in enumerate(log, start=1):
            sample_marker = line.find("SAMPLE,")
            image_marker = line.find("IMAGE,")
            if sample_marker >= 0:
                record = line[sample_marker:].strip()
                if record.startswith("SAMPLE,index,"):
                    continue

                match = SAMPLE_PATTERN.fullmatch(record)
                if not match:
                    current_sample = None
                    malformed += 1
                    print(
                        f"Warning: ignored malformed SAMPLE record at line "
                        f"{line_number}",
                        file=sys.stderr,
                    )
                    continue

                index, box, actual, predicted, _recorded_correct, latency = (
                    int(value) for value in match.groups()
                )
                if not (
                    1 <= box <= 4
                    and 0 <= actual <= 9
                    and 0 <= predicted <= 9
                ):
                    current_sample = None
                    malformed += 1
                    print(
                        f"Warning: ignored out-of-range SAMPLE record at line "
                        f"{line_number}",
                        file=sys.stderr,
                    )
                    continue

                # Keep records in file order; indexes can restart between runs.
                current_sample = Sample(index, box, actual, predicted, latency)
                samples.append(current_sample)
                continue

            if image_marker < 0:
                continue

            record = line[image_marker:].strip()
            match = IMAGE_PATTERN.fullmatch(record)
            if not match or current_sample is None:
                malformed += 1
                print(
                    f"Warning: ignored unmatched or malformed IMAGE record at "
                    f"line {line_number}",
                    file=sys.stderr,
                )
                continue

            index, box, actual, predicted, latency = (
                int(value) for value in match.groups()[:5]
            )
            pixels_hex = match.group(6)
            if (
                (index, box, actual, predicted, latency)
                != (
                    current_sample.index,
                    current_sample.box,
                    current_sample.actual,
                    current_sample.predicted,
                    current_sample.latency_us,
                )
                or len(pixels_hex) != IMAGE_SIZE * IMAGE_SIZE * 2
            ):
                malformed += 1
                print(
                    f"Warning: ignored mismatched or incomplete IMAGE record "
                    f"at line {line_number}",
                    file=sys.stderr,
                )
                continue

            try:
                current_sample.pixels = bytes.fromhex(pixels_hex)
            except ValueError:
                malformed += 1
                print(
                    f"Warning: ignored invalid hex IMAGE record at line "
                    f"{line_number}",
                    file=sys.stderr,
                )

    if malformed:
        print(f"Ignored malformed records: {malformed}")
    return samples


def png_chunk(kind: bytes, data: bytes) -> bytes:
    payload = kind + data
    checksum = binascii.crc32(payload) & 0xFFFFFFFF
    return struct.pack(">I", len(data)) + payload + struct.pack(">I", checksum)


def save_grayscale_png(path: Path, pixels: bytes) -> None:
    expanded_rows = []
    for row_index in range(IMAGE_SIZE):
        row = pixels[
            row_index * IMAGE_SIZE : (row_index + 1) * IMAGE_SIZE
        ]
        expanded_rows.append(
            b"\x00" + b"".join(bytes((pixel,)) * PNG_SCALE for pixel in row)
        )

    scanlines = b"".join(row for row in expanded_rows for _ in range(PNG_SCALE))
    width = height = IMAGE_SIZE * PNG_SCALE
    header = struct.pack(">IIBBBBB", width, height, 8, 0, 0, 0, 0)
    png_data = (
        b"\x89PNG\r\n\x1a\n"
        + png_chunk(b"IHDR", header)
        + png_chunk(b"IDAT", zlib.compress(scanlines))
        + png_chunk(b"IEND", b"")
    )
    path.write_bytes(png_data)


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Summarize per-digit accuracy and inference latency."
    )
    parser.add_argument(
        "log",
        nargs="?",
        type=Path,
        default=Path.home() / "digit_samples.log",
        help="Minicom capture log (default: ~/digit_samples.log)",
    )
    parser.add_argument(
        "--exclude-last",
        type=int,
        default=0,
        metavar="N",
        help="exclude the final N sample records from the summary",
    )
    parser.add_argument(
        "--save-failures-to",
        type=Path,
        metavar="DIR",
        help="save misclassified 28x28 inputs as enlarged PNGs in DIR",
    )
    args = parser.parse_args()

    if args.exclude_last < 0:
        parser.error("--exclude-last must be zero or greater")

    try:
        samples = read_samples(args.log)
    except OSError as error:
        parser.error(f"cannot read {args.log}: {error}")

    if args.exclude_last > len(samples):
        parser.error(
            f"cannot exclude {args.exclude_last} records; only "
            f"{len(samples)} valid samples were found"
        )
    if args.exclude_last:
        samples = samples[:-args.exclude_last]

    if not samples:
        parser.error(f"no valid SAMPLE records found in {args.log}")

    correct = sum(sample.actual == sample.predicted for sample in samples)
    latencies = [sample.latency_us for sample in samples]

    print(f"Log: {args.log}")
    if args.exclude_last:
        print(f"Excluded final records: {args.exclude_last}")
    print(f"Samples: {len(samples)}")
    print(
        f"Overall accuracy: {correct}/{len(samples)} "
        f"({100 * correct / len(samples):.1f}%)"
    )
    print(
        "Inference latency (ms): "
        f"mean {statistics.mean(latencies) / 1000:.2f}, "
        f"median {statistics.median(latencies) / 1000:.2f}, "
        f"min {min(latencies) / 1000:.2f}, "
        f"max {max(latencies) / 1000:.2f}"
    )
    print("\nPer-class results:")
    print("Digit  Correct/Total  Accuracy")

    class_results = []
    for digit in range(10):
        matching = [
            sample.actual == sample.predicted
            for sample in samples
            if sample.actual == digit
        ]
        if matching:
            class_correct = sum(matching)
            accuracy = 100 * class_correct / len(matching)
            class_results.append((accuracy, digit, class_correct, len(matching)))
            print(
                f"{digit:>5}  {class_correct:>3}/{len(matching):<3}         "
                f"{accuracy:>5.1f}%"
            )
        else:
            print(f"{digit:>5}  {'-':>3}/{'-':<3}         {'n/a':>5}")

    worst = min(class_results)
    print(
        f"\nWorst represented class: {worst[1]} "
        f"({worst[2]}/{worst[3]}, {worst[0]:.1f}%)"
    )

    if args.save_failures_to:
        args.save_failures_to.mkdir(parents=True, exist_ok=True)
        saved = 0
        missing_images = 0
        for ordinal, sample in enumerate(samples, start=1):
            if sample.actual == sample.predicted:
                continue
            if sample.pixels is None:
                missing_images += 1
                continue
            filename = (
                f"sample_{ordinal:03d}_box{sample.box}_"
                f"actual{sample.actual}_pred{sample.predicted}.png"
            )
            save_grayscale_png(
                args.save_failures_to / filename,
                sample.pixels,
            )
            saved += 1

        print(f"\nMisclassified images saved: {saved}")
        print(f"Output directory: {args.save_failures_to}")
        if missing_images:
            print(f"Failed samples without image records: {missing_images}")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
