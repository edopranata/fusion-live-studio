#!/usr/bin/env bash
# Verifies that the development environment has every tool Fusion Live Studio needs.
# Usage: scripts/setup/check_environment.sh
set -u

status=0

check_command() {
    local name="$1" command="$2" version_args="$3"
    if command -v "$command" >/dev/null 2>&1; then
        printf "  %-14s OK   %s\n" "$name" "$("$command" $version_args 2>&1 | head -n 1)"
    else
        printf "  %-14s MISSING\n" "$name"
        status=1
    fi
}

check_pkg() {
    local name="$1" module="$2"
    if pkg-config --exists "$module" 2>/dev/null; then
        printf "  %-14s OK   %s %s\n" "$name" "$module" "$(pkg-config --modversion "$module")"
    else
        printf "  %-14s MISSING (%s)\n" "$name" "$module"
        status=1
    fi
}

check_gst_element() {
    local element="$1"
    if gst-inspect-1.0 "$element" >/dev/null 2>&1; then
        printf "  %-14s OK\n" "$element"
    else
        printf "  %-14s MISSING\n" "$element"
        status=1
    fi
}

echo "Toolchain"
check_command "C++ compiler" c++ --version
check_command "CMake" cmake --version
check_command "Ninja" ninja --version
check_command "pkg-config" pkg-config --version
check_command "Git" git --version

echo "Frameworks"
check_command "Qt 6" qmake6 "-query QT_VERSION"
check_command "GStreamer" gst-launch-1.0 --version
check_command "FFmpeg" ffmpeg -version
check_pkg "GStreamer dev" gstreamer-1.0
check_pkg "GStreamer app" gstreamer-app-1.0
check_pkg "GStreamer video" gstreamer-video-1.0
check_pkg "GStreamer audio" gstreamer-audio-1.0
check_pkg "libavcodec" libavcodec
check_pkg "libavformat" libavformat

if command -v gst-inspect-1.0 >/dev/null 2>&1; then
    echo "GStreamer elements"
    for element in videotestsrc appsink appsrc compositor videoscale videoconvert imagefreeze videocrop alpha \
        audiotestsrc audiomixer audioconvert audioresample volume level autoaudiosink \
        x264enc mp4mux matroskamux rtmp2sink srtsink; do
        check_gst_element "$element"
    done
    if [[ "$(uname)" == "Darwin" ]]; then
        check_gst_element avfvideosrc
        check_gst_element osxaudiosrc
        check_gst_element osxaudiosink
        check_gst_element vtenc_h264
    fi
fi

if [[ $status -eq 0 ]]; then
    echo "Environment OK."
else
    echo "Some requirements are missing; see docs/BUILD_GUIDE.md."
fi
exit $status
