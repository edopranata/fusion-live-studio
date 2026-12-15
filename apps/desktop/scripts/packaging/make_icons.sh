#!/usr/bin/env bash
# Generates the application icons from app/resources/icon/fusion_live_studio.svg:
#   app/resources/icon/FusionLiveStudio.icns  (macOS bundle)
#   app/resources/icon/FusionLiveStudio.ico   (Windows executable and installer)
#   app/resources/icon/fusion_live_studio_256.png (window icon, in the Qt resources)
# The generated files are committed; run this only after changing the SVG.
# Needs rsvg-convert (librsvg), iconutil (macOS) and python3.
set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
icon_dir="$(cd "$here/../../app/resources/icon" && pwd)"
svg="$icon_dir/fusion_live_studio.svg"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

render() { rsvg-convert -w "$1" -h "$1" "$svg" -o "$2"; }

# macOS: iconset with 1x and 2x sizes.
iconset="$work/FusionLiveStudio.iconset"
mkdir -p "$iconset"
for size in 16 32 128 256 512; do
    render "$size" "$iconset/icon_${size}x${size}.png"
    render "$((size * 2))" "$iconset/icon_${size}x${size}@2x.png"
done
iconutil -c icns "$iconset" -o "$icon_dir/FusionLiveStudio.icns"

# Windows: ICO with PNG entries.
ico_sizes=(16 24 32 48 64 128 256)
for size in "${ico_sizes[@]}"; do
    render "$size" "$work/ico_$size.png"
done
python3 - "$icon_dir/FusionLiveStudio.ico" "$work" "${ico_sizes[@]}" <<'PY'
import struct, sys
out, work, sizes = sys.argv[1], sys.argv[2], [int(s) for s in sys.argv[3:]]
images = [open(f"{work}/ico_{s}.png", "rb").read() for s in sizes]
header = struct.pack("<HHH", 0, 1, len(images))
offset = 6 + 16 * len(images)
entries = b""
for size, data in zip(sizes, images):
    dim = 0 if size >= 256 else size
    entries += struct.pack("<BBBBHHII", dim, dim, 0, 0, 1, 32, len(data), offset)
    offset += len(data)
with open(out, "wb") as f:
    f.write(header + entries + b"".join(images))
PY

# Window icon.
render 256 "$icon_dir/fusion_live_studio_256.png"
echo "Icons written to $icon_dir"
