#!/usr/bin/env bash
# Builds the release application and packages it as a disk image for macOS (Apple Silicon):
# apps/desktop/dist/FusionLiveStudio-<version>-macOS-arm64.dmg.
#
# The package carries Qt (macdeployqt), GStreamer with its plugins and plugin scanner, the
# GIO TLS module and CA certificates (RTMPS), so it runs on a Mac without Homebrew. It is
# signed ad hoc (no Apple Developer ID): the first start needs System Settings ›
# Privacy & Security › Open Anyway.
# Built from Homebrew, it needs the macOS version Homebrew built for (see docs/PACKAGING.md).
#
# Usage: scripts/packaging/macos/package.sh [--skip-build]
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"   # apps/desktop
REPO="$(cd "$ROOT/../.." && pwd)"                 # repository root (licenses)
BREW="$(brew --prefix)"
VERSION="$(sed -n 's/^ *VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt" | head -1)"
OUT="$ROOT/dist"
WORK="$OUT/work"
APP="$WORK/Fusion Live Studio.app"
DMG="$OUT/FusionLiveStudio-$VERSION-macOS-arm64.dmg"
# Plugins left out: they bring GTK or Python, which the application does not use.
EXCLUDED_PLUGINS="libgstgtk.dylib libgstgtk4.dylib libgstpython.dylib"

step() { printf '\n== %s\n' "$*"; }

if [[ "${1:-}" != "--skip-build" ]]; then
    step "Release build"
    cmake --preset release -DFUSION_WARNINGS_AS_ERRORS=ON >/dev/null
    cmake --build --preset release --target fusion_live_studio
fi

step "Application bundle"
rm -rf "$WORK"
mkdir -p "$WORK"
cp -R "$ROOT/build/release/app/FusionLiveStudio.app" "$APP"
CONTENTS="$APP/Contents"

step "Qt (macdeployqt)"
# The second folder names the QML modules that C++ code loads (Qt WebEngine for web pages).
macdeployqt "$APP" -qmldir="$ROOT/app/qml" \
    -qmldir="$ROOT/scripts/packaging/qml_imports" -verbose=1
for module in QtWebEngine QtQuick/Controls QtQuick/Dialogs; do
    [[ -d "$CONTENTS/Resources/qml/$module" ]] || { echo "error: QML module $module is missing" >&2; exit 1; }
done
# The offscreen platform, for --screenshot and tests of the package (macdeployqt adds only cocoa).
cp -L "$BREW/share/qt/plugins/platforms/libqoffscreen.dylib" "$CONTENTS/PlugIns/platforms/"
chmod 755 "$CONTENTS/PlugIns/platforms/libqoffscreen.dylib"

step "GStreamer plugins and scanner"
mkdir -p "$CONTENTS/PlugIns/gstreamer" "$CONTENTS/Helpers"
count=0
for plugin in "$BREW"/lib/gstreamer-1.0/*.dylib; do
    name="$(basename "$plugin")"
    [[ -e "$plugin" ]] || continue # broken link of a plugin whose formula is gone
    [[ " $EXCLUDED_PLUGINS " == *" $name "* ]] && continue
    cp -L "$plugin" "$CONTENTS/PlugIns/gstreamer/$name"
    chmod 755 "$CONTENTS/PlugIns/gstreamer/$name"
    count=$((count + 1))
done
echo "$count plugins"
cp -L "$BREW/opt/gstreamer/libexec/gstreamer-1.0/gst-plugin-scanner" "$CONTENTS/Helpers/"
chmod 755 "$CONTENTS/Helpers/gst-plugin-scanner"

step "TLS for RTMPS: GIO module and CA certificates"
mkdir -p "$CONTENTS/PlugIns/gio-modules" "$CONTENTS/Resources/certs"
cp -L "$BREW/lib/gio/modules/libgiognutls.so" "$CONTENTS/PlugIns/gio-modules/"
cp -L "$BREW/etc/ca-certificates/cert.pem" "$CONTENTS/Resources/certs/cert.pem"

step "Libraries into the bundle"
python3 "$ROOT/scripts/packaging/macos/bundle_dylibs.py" "$APP"

step "Licenses"
mkdir -p "$CONTENTS/Resources/licenses"
cp "$REPO/THIRD_PARTY.md" "$REPO/LICENSE" "$CONTENTS/Resources/licenses/"
if [[ -d "$ROOT/third_party/pptx-renderer" ]]; then
    for f in LICENSE THIRD_PARTY_NOTICES.md; do
        [[ -f "$ROOT/third_party/pptx-renderer/$f" ]] && cp "$ROOT/third_party/pptx-renderer/$f" "$CONTENTS/Resources/licenses/pptx-renderer-$f"
    done
    [[ -d "$ROOT/third_party/pptx-renderer/licenses" ]] && cp -R "$ROOT/third_party/pptx-renderer/licenses" "$CONTENTS/Resources/licenses/pptx-renderer"
fi

step "Signing (ad hoc)"
codesign --force --deep --sign - "$APP"
codesign --verify --deep --strict "$APP"

step "Disk image"
STAGE="$WORK/dmg"
mkdir -p "$STAGE"
mv "$APP" "$STAGE/"
ln -s /Applications "$STAGE/Applications"
rm -f "$DMG"
hdiutil create -volname "Fusion Live Studio" -srcfolder "$STAGE" -ov -format UDZO "$DMG" >/dev/null
rm -rf "$WORK"
echo "$DMG ($(du -h "$DMG" | cut -f1))"
