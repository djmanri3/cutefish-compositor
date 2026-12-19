#!/usr/bin/env bash
# Build the companion Settings package against Webtop's Cutefish SDK.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
out=${1:-"$here/../dist"}
mkdir -p "$out"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
git clone --quiet https://github.com/cutefishos/settings.git "$work/settings"
git -C "$work/settings" checkout --quiet e0ce505035b0f88676ea6c92812e417317f80202
git -C "$work/settings" apply "$here/settings-all-screens.patch"
cmake -S "$work/settings" -B "$work/build" -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX=/usr -DBUILD_TESTING=OFF
cmake --build "$work/build" --parallel "${JOBS:-4}"
DESTDIR="$work/stage" cmake --install "$work/build" --strip
install -Dm644 "$work/settings/LICENSE" "$work/stage/usr/share/doc/cutefish-settings/copyright"
install -Dm644 "$here/settings-control" "$work/stage/DEBIAN/control"
echo "Architecture: $(dpkg --print-architecture)" >> "$work/stage/DEBIAN/control"
dpkg-deb --root-owner-group --build "$work/stage" "$out/"
