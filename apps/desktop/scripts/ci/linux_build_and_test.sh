#!/usr/bin/env bash
# Configures, builds (warnings as errors) and tests on Linux.
# Usage: scripts/ci/linux_build_and_test.sh [qt-version] [qt-output-dir]
set -euo pipefail

QT_VERSION="${1:-6.8.3}"
QT_ROOT="${2:-$HOME/Qt}"

QT_PREFIX="$(find "$QT_ROOT/$QT_VERSION" -maxdepth 1 -mindepth 1 -type d -name 'gcc_*' | head -n 1)"
if [[ -z "$QT_PREFIX" ]]; then
    echo "Qt $QT_VERSION not found under $QT_ROOT; run linux_install_deps.sh first" >&2
    exit 1
fi

# QtKeychain (stream keys) is built from source against this Qt: Ubuntu's package is
# built for Ubuntu's older Qt.
cmake --preset debug -DCMAKE_PREFIX_PATH="$QT_PREFIX" -DFUSION_WARNINGS_AS_ERRORS=ON \
    -DFUSION_FETCH_QTKEYCHAIN=ON
cmake --build --preset debug -- -k 0  # report every failing file
# No display on CI: render offscreen. Qt finds its plugins relative to its libraries.
QT_QPA_PLATFORM=offscreen ctest --preset debug
