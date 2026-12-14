#!/usr/bin/env python3
"""Sound minus picture of the Sync clip (white flash and 1 kHz beep together every five
seconds, scripts/endurance/prepare.sh) in a recording or a received stream segment.

Usage: sync.py <file> [start seconds] [duration seconds]
Prints the number of frames, gaps in the picture, and the offsets in milliseconds
(positive: the sound comes after the picture). Only the standard library and ffmpeg."""
import re
import subprocess
import sys

path = sys.argv[1]
start = sys.argv[2] if len(sys.argv) > 2 else "0"
duration = sys.argv[3] if len(sys.argv) > 3 else "100000"
base = ["ffmpeg", "-v", "error", "-copyts", "-ss", start, "-t", duration, "-i", path]

video = subprocess.run(base + ["-map", "0:v", "-vf",
                               "crop=200:200:860:440,scale=2:2,signalstats,"
                               "metadata=print:key=lavfi.signalstats.YAVG:file=-",
                               "-f", "null", "-"], capture_output=True, text=True).stdout
flashes, gaps = [], []
frames, pts, previous, last_y = 0, 0.0, None, 0.0
for line in video.splitlines():
    m = re.search(r"pts_time:([\d.]+)", line)
    if m:
        pts = float(m[1])
        frames += 1
        if previous is not None and pts - previous > 0.05:
            gaps.append((round(previous, 2), round(pts - previous, 3)))
        previous = pts
    elif "YAVG" in line:
        y = float(line.split("=")[1])
        if y > 225 and last_y <= 225:
            flashes.append(pts)
        last_y = y

audio = subprocess.run(base + ["-map", "0:a:0", "-af",
                               "aresample=async=1,bandpass=f=1000:w=100,asetnsamples=240,"
                               "astats=metadata=1:reset=1,ametadata=print:key=lavfi.astats.Overall.RMS_level:file=-",
                               "-f", "null", "-"], capture_output=True, text=True).stdout
beeps, quiet = [], 99
for line in audio.splitlines():
    m = re.search(r"pts_time:([\d.]+)", line)
    if m:
        pts = float(m[1])
    elif "RMS" in line:
        value = line.split("=")[1]
        level = -99.0 if ("inf" in value or "nan" in value) else float(value)
        if level > -25 and quiet > 40:
            beeps.append(pts)
        quiet = 0 if level > -25 else quiet + 1

pairs = []
for flash in flashes:
    beep = min(beeps, key=lambda b: abs(b - flash), default=None)
    if beep is not None and abs(beep - flash) < 1.5:
        pairs.append((flash, (beep - flash) * 1000))
print("frames", frames, "flashes", len(flashes), "beeps", len(beeps), "gaps", len(gaps), gaps[:5])
if pairs:
    offsets = sorted(x for _, x in pairs)
    print("offset median %.0f ms, min %.0f, max %.0f (%d pairs)"
          % (offsets[len(offsets) // 2], offsets[0], offsets[-1], len(offsets)))
else:
    print("offset: no flash and beep pairs (Sync not on Program in this part?)")
