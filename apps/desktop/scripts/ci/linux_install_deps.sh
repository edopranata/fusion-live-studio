#!/usr/bin/env bash
# Installs build dependencies on Ubuntu 24.04 (CI and local containers).
# Qt >= 6.5 is required but Ubuntu 24.04 ships 6.4, so Qt comes from the official Qt
# archives via aqtinstall (MIT). GStreamer and GoogleTest come from apt.
#
# Usage: scripts/ci/linux_install_deps.sh [qt-version] [qt-output-dir]
set -euo pipefail

QT_VERSION="${1:-6.8.3}"
QT_ROOT="${2:-$HOME/Qt}"

SUDO=""
if [[ $(id -u) -ne 0 ]]; then
    SUDO="sudo"
fi

export DEBIAN_FRONTEND=noninteractive
$SUDO apt-get update -qq
$SUDO apt-get install -y -qq --no-install-recommends \
    build-essential cmake ninja-build pkg-config git ca-certificates \
    python3 python3-venv \
    libgtest-dev \
    libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev libgstreamer-plugins-bad1.0-dev \
    libgstrtspserver-1.0-dev libssl-dev gstreamer1.0-nice \
    gstreamer1.0-plugins-base gstreamer1.0-plugins-good \
    gstreamer1.0-plugins-bad gstreamer1.0-plugins-ugly gstreamer1.0-libav \
    libsecret-1-dev \
    libgl1-mesa-dev libegl1 libxkbcommon0 libfontconfig1 libfreetype6 \
    libdbus-1-3 libglib2.0-0 libpulse0 libva2 libva-drm2 libvdpau1 libxrandr2

case "$(uname -m)" in
    x86_64) QT_HOST="linux"; QT_ARCH="linux_gcc_64" ;;
    aarch64) QT_HOST="linux_arm64"; QT_ARCH="linux_gcc_arm64" ;;
    *) echo "Unsupported architecture: $(uname -m)" >&2; exit 1 ;;
esac

if [[ -d "$QT_ROOT/$QT_VERSION" ]]; then
    echo "Qt $QT_VERSION already present in $QT_ROOT (cache hit)"
else
    VENV="$(mktemp -d)/aqt"
    python3 -m venv "$VENV"
    "$VENV/bin/pip" install --quiet aqtinstall
    "$VENV/bin/aqt" install-qt "$QT_HOST" desktop "$QT_VERSION" "$QT_ARCH" \
        -m qtmultimedia --outputdir "$QT_ROOT"
fi
