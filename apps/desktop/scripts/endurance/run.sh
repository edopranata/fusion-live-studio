#!/bin/bash
# Endurance test: first measures how many hardware encoders keep up (encoders.txt), then runs
# the release build offscreen for HOURS hours while EnduranceDriver works it like an
# operator. A local ffmpeg receives the RTMP stream. Once a minute mem.csv gets memory, CPU,
# open files, threads and battery. Stops early when the battery is below 25 % and discharging
# or less than 12 GB of disk are free. `touch <folder>/stop` ends it at any time.
# Usage: scripts/endurance/run.sh [hours] [folder] [--no-encoders]
#        then scripts/endurance/report.sh [folder]
# Prepare the folder first with scripts/endurance/prepare.sh.
set -u
# The Mac must not sleep (on the charger, lid open): run under caffeinate.
if [ -z "${FUSION_ENDURANCE_AWAKE:-}" ]; then
    FUSION_ENDURANCE_AWAKE=1 exec caffeinate -ims "$0" "$@"
fi
HOURS=${1:-8}
K=${2:-$HOME/FusionEndurance}
ENCODERS=1
[ "${3:-}" = "--no-encoders" ] && ENCODERS=0
REPO=$(cd "$(dirname "$0")/../.." && pwd)
APP_BIN=$REPO/build/release/app/FusionLiveStudio.app/Contents/MacOS/FusionLiveStudio
[ -x "$APP_BIN" ] || { echo "Build the release first: cmake --build --preset release"; exit 1; }
[ -f "$K/media/sync.mp4" ] || { echo "Run scripts/endurance/prepare.sh $K first"; exit 1; }
if pgrep -f "MacOS/FusionLiveStudio" >/dev/null; then echo "Close Fusion Live Studio first (it would share the encoders)"; exit 1; fi
if pgrep -f "rtmp://127.0.0.1:19350" >/dev/null; then echo "A receiver on port 19350 runs already"; exit 1; fi

cd "$K" || exit 1
rm -f stop reason app.log mem.csv ffmpeg.log encoders.txt
rm -f rec/* stream/*
{
    echo "started $(date '+%Y-%m-%d %H:%M:%S') for $HOURS h"
    echo "commit $(git -C "$REPO" rev-parse --short HEAD) $(git -C "$REPO" status --short | wc -l | tr -d ' ') changed files"
    pmset -g batt | tail -n +1
    pmset -g | grep -iE "lowpowermode|powermode" || true
} > run-info.txt

if [ "$ENCODERS" = 1 ]; then
    if cc "$REPO/scripts/endurance/encoders.c" -o encoders $(pkg-config --cflags --libs gstreamer-1.0) 2>>encoders.txt; then
        echo "Encoder measurement ($(pmset -g batt | head -1))" >> encoders.txt
        for n in 1 2 3 4 5 6; do ./encoders $n smpte 15 >> encoders.txt 2>&1; sleep 3; done
        for n in 1 2 3; do ./encoders $n snow 15 >> encoders.txt 2>&1; sleep 3; done
    else
        echo "encoders.c did not compile" >> encoders.txt
    fi
    sleep 20 # let the machine cool down a little
fi

export CFFIXED_USER_HOME=$K/home HOME=$K/home FUSION_ENDURANCE=$K QT_QPA_PLATFORM=offscreen
(
    while [ ! -f stop ]; do
        ffmpeg -v error -listen 1 -i rtmp://127.0.0.1:19350/live/endurance -c copy -f segment -segment_time 60 \
            -strftime 1 stream/%d_%H%M%S.mkv </dev/null 2>>ffmpeg.log
        echo "$(date '+%H:%M:%S') receiver ended" >> ffmpeg.log
        sleep 2
    done
) &
RECEIVER=$!
"$APP_BIN" </dev/null >app.log 2>&1 &
APP=$!
echo "$APP" > app.pid
END=$(( $(date +%s) + HOURS * 3600 ))
echo "time,rss_kb,cpu,footprint,open_files,threads,battery" > mem.csv
while kill -0 "$APP" 2>/dev/null; do
    sleep 60
    kill -0 "$APP" 2>/dev/null || break
    echo "$(date +%H:%M:%S),$(ps -o rss=,pcpu= -p "$APP" | awk '{print $1","$2}'),$(footprint "$APP" 2>/dev/null | grep -m1 -o 'Footprint: [0-9.]* [KMG]B' | cut -d' ' -f2-),$(lsof -p "$APP" 2>/dev/null | wc -l | tr -d ' '),$(( $(ps -M "$APP" | wc -l) - 1 )),$(pmset -g batt | grep -o '[0-9]*%;[^;]*' | tr -d ' ')" >> mem.csv
    # Keep the stream of every tenth minute (minute ending in 5) and the last three.
    ls -t stream/*.mkv 2>/dev/null | tail -n +4 | while read -r f; do
        m=$(basename "$f" | cut -c7); [ "$m" != 5 ] && rm -f "$f"
    done
    B=$(pmset -g batt | grep -o '[0-9]*%' | tr -d %)
    FREE=$(df -g "$K" | tail -1 | awk '{print $4}')
    if [ "$(date +%s)" -gt "$END" ]; then echo "time over" > reason; touch stop
    elif pmset -g batt | grep -q discharging && [ "$B" -lt 25 ]; then echo "battery $B %" > reason; touch stop
    elif [ "$FREE" -lt 12 ]; then echo "disk $FREE GB free" > reason; touch stop; fi
done
wait "$APP" 2>/dev/null
CODE=$?
[ -f stop ] && [ ! -f reason ] && echo "stop file" > reason
touch stop
pkill -f "rtmp://127.0.0.1:19350/live/endurance" 2>/dev/null
wait "$RECEIVER" 2>/dev/null
echo "$(date '+%Y-%m-%d %H:%M:%S') ended with exit code $CODE: $(cat reason 2>/dev/null || echo 'the application ended by itself')" >> run-info.txt
