#!/bin/bash
# Summary of an endurance run (scripts/endurance/run.sh).
# Usage: scripts/endurance/report.sh [folder]   (default: ~/FusionEndurance)
K=${1:-$HOME/FusionEndurance}
HERE=$(cd "$(dirname "$0")" && pwd)
cd "$K" || exit 1

echo "== Run"; cat run-info.txt 2>/dev/null
if [ -f app.pid ] && kill -0 "$(cat app.pid)" 2>/dev/null; then
    echo "(still running)"
fi
echo; echo "== Encoders"; cat encoders.txt 2>/dev/null || echo "not measured"

echo; echo "== Memory and resources (every 30 minutes, and the last line)"
awk -F, 'NR==1 || (NR-2)%30==0' mem.csv 2>/dev/null; tail -1 mem.csv 2>/dev/null

echo; echo "== Program fps in the health lines"
grep -o 'Program [0-9.]*/[0-9.]* fps' app.log | sort | uniq -c | sort -rn | head
grep 'Health:' app.log | grep -o 'CPU [0-9]*%' | tr -dc '0-9\n' | sort -n |
    awk '{a[NR]=$1} END {if (NR) print "CPU median", a[int(NR/2)+1] "%, p90", a[int(NR*0.9)+1] "%, max", a[NR] "%"}'

echo; echo "== Endurance lines (first, every hour, last)"
grep -o 'ENDURANCE min.*' app.log | awk 'NR==1 || NR%60==0'; grep -o 'ENDURANCE min.*' app.log | tail -1
echo; echo "== Errors reported to the driver"
grep -o 'ENDURANCE .* error:.*' app.log | sort | uniq -c | sort -rn | head -20

echo; echo "== Warnings and critical messages (counted, numbers replaced by N)"
grep -E '\[(warning|critical|fatal)\]|\b(warning|critical)\b' app.log | grep -v 'ENDURANCE' | cut -c27- |
    sed -E 's/0x[0-9a-f]+/X/g; s/[0-9]+/N/g' | sort | uniq -c | sort -rn | head -25
echo; echo "== End of the application log"; tail -6 app.log | cut -c1-220
echo; echo "== Stream receiver"; tail -5 ffmpeg.log 2>/dev/null; echo "segments kept: $(ls stream 2>/dev/null | wc -l | tr -d ' ')"

echo; echo "== Recording"
echo "source clip (reference): $(python3 "$HERE/sync.py" media/sync.mp4 0 60 | tail -1)"
for f in rec/*; do
    [ -f "$f" ] || continue
    ls -l "$f"
    ffprobe -v error -show_entries format=duration -of csv=p=0 "$f" | awk '{printf "duration %.0f s (%.2f h)\n", $1, $1/3600}'
    # Gaps in the picture over the whole file.
    ffprobe -v error -select_streams v -show_entries packet=pts_time -of csv=p=0 "$f" | tr -d , | sort -n |
        awk 'NR>1 {d=$1-p; n++; if (d>0.025) {g++; lost+=d-1/60; if (d>mx) mx=d}} {p=$1}
             END {printf "frames %d, gaps %d, lost %.1f s, longest %.3f s\n", n+1, g, lost, mx}'
    echo "sync near the start:"; python3 "$HERE/sync.py" "$f" 30 300
    D=$(ffprobe -v error -show_entries format=duration -of csv=p=0 "$f" | cut -d. -f1)
    [ "${D:-0}" -gt 1200 ] && { echo "sync near the end:"; python3 "$HERE/sync.py" "$f" $((D - 600)) 300; }
done
echo; echo "== Stream segments (sync)"
for f in $(ls stream/*.mkv 2>/dev/null | awk 'NR%4==1'); do echo "$f: $(python3 "$HERE/sync.py" "$f" | tr '\n' ' ')"; done
echo; echo "== Sleep and wake during the run"
pmset -g log | grep -E 'Entering Sleep|Wake from|DarkWake from' | tail -5 | cut -c1-120
