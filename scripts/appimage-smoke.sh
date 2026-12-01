#!/usr/bin/env bash
# On a plain Linux, outside nix (what a download lands on): the AppImage starts, and
# draws a picture in its window under Xvfb. CI only: AppImageLauncher on a desktop
# would stop each run with a dialog.
#   scripts/appimage-smoke.sh dist/rega-<version>-x86_64.AppImage
set -euo pipefail
app=$(readlink -f "$1")
# GitHub's runners have no FUSE 2: the runtime unpacks to /tmp instead of mounting.
export APPIMAGE_EXTRACT_AND_RUN=1

version=$("$app" --version | head -1)
echo "version: $version"
[ -n "$version" ]

shot=$(mktemp -d)/shot.png
timeout 120 xvfb-run -a -s "-screen 0 1280x800x24" \
    "$app" --gui-screenshot "$shot" "$PWD/assets/icons/rega.png"
size=$(stat -c %s "$shot")
echo "screenshot: $size bytes"
[ "$size" -gt 10000 ]
