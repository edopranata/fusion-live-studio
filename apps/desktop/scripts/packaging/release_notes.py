#!/usr/bin/env python3
"""Writes the notes of a GitHub release: the version's section of docs/CHANGELOG.md, and
where the sources of the third-party parts in the macOS package are (the GPL and LGPL ask
for it). Versions come from the Homebrew formulas installed on the build machine, the
ones the package was made from.

Usage: release_notes.py <version>      e.g. release_notes.py 0.1.0 (or the tag desktop-v0.1.0)
Only the Python standard library and Homebrew's command line are used. With WINDOWS_QT_VERSION
and WINDOWS_GST_VERSION set (the release workflow sets them), the notes also cover the
Windows installer.
"""

import json
import os
import pathlib
import re
import subprocess
import sys

REPO = pathlib.Path(__file__).resolve().parents[4]  # apps/desktop/scripts/packaging/ -> root
# Formulas whose code is inside the package and whose license asks for the source.
FORMULAS = ["qt", "gstreamer", "glib", "glib-networking", "gnutls", "x264", "ffmpeg", "srt",
            "libnice", "libnice-gstreamer"]


def changelog_section(version):
    text = (REPO / "docs" / "CHANGELOG.md").read_text(encoding="utf-8")
    match = re.search(rf"^## \[{re.escape(version)}\][^\n]*\n(.*?)(?=^## \[|\Z)", text, re.M | re.S)
    if not match:
        raise SystemExit(f"error: docs/CHANGELOG.md has no section '## [{version}]'; "
                         "rename [Unreleased] to the version before tagging (docs/RELEASING.md)")
    return match.group(1).strip()


def source_url(formula, installed):
    url = formula["urls"]["stable"]["url"]
    # The formula may have moved on since the package was built: point at the installed one.
    latest = formula["versions"]["stable"]
    version = re.sub(r"_\d+$", "", installed)  # Homebrew's own revision suffix
    if version != latest:
        url = url.replace(latest, version)
    if formula["name"] == "qt":  # Homebrew points at a checksum file in the source folder
        url = url.rsplit("/", 2)[0] + "/"
    return url


def sources():
    out = subprocess.run(["brew", "info", "--json=v2", *FORMULAS], check=True,
                         capture_output=True, text=True).stdout
    rows = []
    for formula in json.loads(out)["formulae"]:
        installed = formula.get("installed") or []
        if not installed:
            continue
        version = installed[0]["version"]
        license_ = formula.get("license") or "see the project"
        rows.append(f"| {formula['name']} | {version} | {license_} | {source_url(formula, version)} |")
    return rows


def main():
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    version = sys.argv[1].removeprefix("desktop-").removeprefix("v")
    print(changelog_section(version))
    print()
    windows_qt = os.environ.get("WINDOWS_QT_VERSION")
    windows_gst = os.environ.get("WINDOWS_GST_VERSION")
    if windows_qt and windows_gst:
        print("## Installing on Windows")
        print()
        print("Windows 10 (1809) or 11, x64. Run the Setup file. It is not signed yet, so Windows "
              "SmartScreen may say it protected your PC: click More info, then Run anyway. "
              "Recording and streaming use the graphics card's encoder (NVIDIA, Intel, AMD) "
              "when there is one.")
        print()
    print("## Installing on macOS")
    print()
    print("Apple Silicon, macOS 26 or newer. Copy the application from the disk image to "
          "Applications. The package is not notarized by Apple yet, so macOS blocks its first "
          "start (\"Apple could not verify …\"); do not move it to the Trash. Click Done, open "
          "System Settings › Privacy & Security, click Open Anyway next to Fusion Live Studio "
          "and confirm. Later starts open normally.")
    print()
    print("## Sources of the third-party parts in the macOS package")
    print()
    print("Fusion Live Studio is GPL-3.0-or-later; its source is attached to this release. "
          "The package also contains the following, built by Homebrew; their sources:")
    print()
    print("| Component | Version | License | Source |")
    print("|---|---|---|---|")
    for row in sources():
        print(row)
    if windows_qt and windows_gst:
        print()
        print("## Sources of the third-party parts in the Windows installer")
        print()
        print("The installer contains the official binaries of Qt and GStreamer for MSVC "
              "(GStreamer's include x264 and FFmpeg's libraries, GPL / LGPL); their sources:")
        print()
        print("| Component | Version | Source |")
        print("|---|---|---|")
        qt_minor = ".".join(windows_qt.split(".")[:2])
        print(f"| Qt | {windows_qt} | https://download.qt.io/official_releases/qt/{qt_minor}/{windows_qt}/ |")
        print(f"| GStreamer and the libraries it bundles | {windows_gst} | "
              f"https://gstreamer.freedesktop.org/src/ and the build recipes with every bundled "
              f"library's source: https://gitlab.freedesktop.org/gstreamer/cerbero/-/tree/{windows_gst} |")
        print("| Microsoft Visual C++ runtime | 2022 | Redistributable binaries (Microsoft license) |")
    print()
    print("All third-party software and licenses: THIRD_PARTY.md in the repository.")


if __name__ == "__main__":
    main()
