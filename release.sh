#!/bin/bash
# frank-snes — release images for every board: ./release.sh [A.BB]
# Output: release/<board>_frank-snes_A_BB.uf2 (console on the UART: the native USB is the host)
# and release/sdcard_A_BB.zip: sdcard/, without box art (the covers are their owners'); for a card of
# your own, $FRANK_SNES_METADATA is a ScreenScraper download (tools/mkmeta.py; descr/ and images/160/ inside)
# SPDX-License-Identifier: GPL-3.0-or-later
set -e
cd "$(dirname "$0")"
[ -n "$1" ] && echo "$1" > version.txt
V=$(tr -d '[:space:]' < version.txt); V=${V//./_}
mkdir -p release
export V CMAKE_BUILD_PARALLEL_LEVEL=${CMAKE_BUILD_PARALLEL_LEVEL:-3}
one() {   # BOARD [OUTPUT]: its own empty build directory, its log beside the image
    l=$(echo "$1" | tr A-Z a-z)
    o=${2:-hdmi}; d=build-$l; t=""
    [ $o = hdmi ] || { d=$d-$o; t=_$o; }
    log=release/$d.log
    ./build.sh "$1" $o -clean -uart > "$log" 2>&1 || { echo "FAILED $1 $o: $log" >&2; return 1; }
    f=$(ls "$d"/*.uf2 | head -1)
    n=$(basename "$f" .uf2)
    cp "$f" "release/${n}${t}_$V.uf2"
    rm "$log"
    echo "release/${n}${t}_$V.uf2"
}
export -f one
printf '%s\n' M2 PB M1 Z0 OP OL NA NB FZ FN "M2 vga" "PB vga" "M1 vga" "OP vga" "M2 composite" "M1 composite" | xargs -P "${JOBS:-4}" -L1 bash -c 'one "$@"' _

# the card: sdcard/ as it is in git, and metadata.bin when a download is given
META=${FRANK_SNES_METADATA:-}
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
cp -R sdcard/ "$T/"
find "$T" -name .gitkeep -delete
if [ -n "$META" ]; then   # for a card of your own: the covers are their owners', not for a release
    python3 tools/mkmeta.py "$META" "$T/snes/metadata.bin"
fi
rm -f "release/sdcard_$V.zip"
(cd "$T" && zip -qr -X "$OLDPWD/release/sdcard_$V.zip" README.md snes)
echo "release/sdcard_$V.zip"
