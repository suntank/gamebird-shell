#!/usr/bin/env python3
"""Convert the approved 36s 240x240 silent V2 master into seekable RGB565 frames."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import zlib

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("movie", type=Path)
parser.add_argument("output", type=Path)
args = parser.parse_args()
probe = subprocess.check_output(["ffprobe", "-v", "error", "-show_streams", "-of", "json", args.movie])
streams = json.loads(probe)["streams"]
if len(streams) != 1 or streams[0]["codec_type"] != "video":
    parser.error("expected one silent video stream")
video = streams[0]
if (video["width"], video["height"]) != (240, 240) or abs(float(video["duration"]) - 36) > 0.05:
    parser.error("expected the native 240x240, 36 second master")
count = int(video["nb_frames"])
if not 1 <= count <= 2160:
    parser.error("unsupported frame count")
with subprocess.Popen(["ffmpeg", "-loglevel", "error", "-nostdin", "-i", str(args.movie),
                       "-an", "-vsync", "0", "-f", "rawvideo", "-pix_fmt", "rgb565le", "-"],
                      stdout=subprocess.PIPE) as decode, args.output.open("xb") as output:
    output.write(struct.pack("<4sI", b"GBV2", count))
    output.seek(4 * (count + 1), 1)
    offsets = []
    for _ in range(count):
        pixels = decode.stdout.read(240 * 240 * 2)
        if len(pixels) != 240 * 240 * 2:
            raise ValueError("missing frame")
        offsets.append(output.tell())
        output.write(zlib.compress(pixels, 6))
    if decode.stdout.read(1) or decode.wait():
        raise ValueError("inconsistent frame count or decoder error")
    offsets.append(output.tell())
    output.seek(8)
    output.write(struct.pack(f"<{len(offsets)}I", *offsets))
print(count, "frames,", offsets[-1], "bytes")
for path in [args.movie, args.output]:
    print(hashlib.sha256(path.read_bytes()).hexdigest(), path.name)
