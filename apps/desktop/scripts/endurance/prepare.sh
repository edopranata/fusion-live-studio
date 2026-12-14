#!/bin/bash
# Prepares a folder for the endurance test: test media, a settings home of its own (sound
# monitoring off) and folders for the recording and the received stream.
# Usage: scripts/endurance/prepare.sh [folder]   (default: ~/FusionEndurance)
# Needs ffmpeg and python3. The project file is made by the application itself on the
# first run (FUSION_ENDURANCE, app/endurance_driver.cpp).
set -euo pipefail
K=${1:-$HOME/FusionEndurance}
mkdir -p "$K/media" "$K/rec" "$K/stream" "$K/home/Library/Preferences/FusionLiveStudio/FusionLiveStudio"
cd "$K/media"

if [ ! -f sync.mp4 ]; then
    # 1080p60 with a white flash and a 1 kHz beep together every five seconds (sync.py).
    ffmpeg -v error -y \
        -f lavfi -i "testsrc2=size=1920x1080:rate=60,drawbox=x=0:y=0:w=iw:h=ih:color=white:t=fill:enable='lt(mod(t,5),0.1)'" \
        -f lavfi -i "sine=frequency=1000:sample_rate=48000,volume='if(lt(mod(t,5),0.1),1,0)':eval=frame" \
        -t 300 -pix_fmt yuv420p -c:v h264_videotoolbox -b:v 8M -c:a aac -b:a 160k sync.mp4
fi
if [ ! -f clip2.mp4 ]; then
    ffmpeg -v error -y -f lavfi -i "mandelbrot=size=1280x720:rate=30" -f lavfi -i "sine=frequency=300:sample_rate=48000" \
        -t 120 -pix_fmt yuv420p -c:v h264_videotoolbox -b:v 5M -c:a aac -b:a 128k clip2.mp4
fi
[ -f still.png ] || ffmpeg -v error -y -f lavfi -i "color=c=0x204060:size=1920x1080" -frames:v 1 still.png
cat > page.html <<'E'
<!DOCTYPE html>
<html><body style="margin:0;background:#202020;color:#fff;font:48px sans-serif;overflow:hidden">
<div id="box" style="position:absolute;top:40%;width:200px;height:200px;background:#e08020"></div>
<div id="n" style="position:absolute;top:20px;left:20px">0</div>
<script>
let n = 0;
function step(t) {
    document.getElementById('box').style.left = (Math.sin(t / 900) * 0.4 + 0.45) * innerWidth + 'px';
    document.getElementById('n').textContent = ++n;
    requestAnimationFrame(step);
}
requestAnimationFrame(step);
</script>
</body></html>
E
# A three-page PDF written by hand (no extra Python packages).
python3 - doc.pdf <<'E'
import sys
pages = 3
objs = ["<< /Type /Catalog /Pages 2 0 R >>",
        "<< /Type /Pages /Kids [%s] /Count %d >>" % (" ".join("%d 0 R" % (4 + 2 * i) for i in range(pages)), pages),
        "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>"]
for i in range(pages):
    text = "BT /F1 96 Tf 200 500 Td (Page %d) Tj ET 0.2 0.4 0.8 rg 200 200 %d 120 re f" % (i + 1, 300 * (i + 1))
    objs.append("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 1600 900] /Resources << /Font << /F1 3 0 R >> >> /Contents %d 0 R >>" % (5 + 2 * i))
    objs.append("<< /Length %d >>\nstream\n%s\nendstream" % (len(text), text))
out = b"%PDF-1.4\n"; offsets = []
for k, o in enumerate(objs):
    offsets.append(len(out)); out += ("%d 0 obj\n%s\nendobj\n" % (k + 1, o)).encode()
xref = len(out)
out += ("xref\n0 %d\n0000000000 65535 f \n" % (len(objs) + 1)).encode()
out += "".join("%010d 00000 n \n" % o for o in offsets).encode()
out += ("trailer\n<< /Size %d /Root 1 0 R >>\nstartxref\n%d\n%%%%EOF\n" % (len(objs) + 1, xref)).encode()
open(sys.argv[1], "wb").write(out)
E

# Settings of the test home: no sound on the speakers, no downloads, no last project.
cat > "$K/home/Library/Preferences/FusionLiveStudio/FusionLiveStudio/settings.json" <<'E'
{
    "audio_monitor": { "enabled": false },
    "download_fonts": false,
    "keep_display_awake": false,
    "open_last_project": false
}
E
echo "Prepared $K"
ls -la "$K/media"
