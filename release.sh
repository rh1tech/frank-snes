#!/bin/bash
# frank-snes — release images for every board: ./release.sh [A.BB]
# Output: release/<board>_frank-snes_A_BB.uf2 (console on the UART: the native USB is the host)
# and release/sdcard_A_BB.zip: sdcard/, with metadata.bin when a ScreenScraper download is
# in $FRANK_SNES_METADATA (tools/mkmeta.py; descr/ and images/160/ inside)
# SPDX-License-Identifier: GPL-3.0-or-later
set -e
cd "$(dirname "$0")"
[ -n "$1" ] && echo "$1" > version.txt
V=$(tr -d '[:space:]' < version.txt); V=${V//./_}
mkdir -p release
# one chip, and FRANK Next's two (the masters NA, NB and their slaves SL, SB)
for b in M2 M1 PC OL NA NB SL SB; do
    ./build.sh "$b" -clean -uart >/dev/null
    l=$(echo "$b" | tr A-Z a-z)
    f=$(ls "build-$l"/*.uf2 | head -1)
    n=$(basename "$f" .uf2)
    cp "$f" "release/${n}_$V.uf2"
    echo "release/${n}_$V.uf2"
done

# the card: sdcard/ as it is in git, and metadata.bin made now when there is a download
META=${FRANK_SNES_METADATA:-/Volumes/1TB/Documents/FRANK/snes/metadata}
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
cp -R sdcard/ "$T/"
find "$T" -name .gitkeep -delete
if [ -d "$META" ]; then
    python3 tools/mkmeta.py "$META" "$T/snes/metadata.bin"
else
    echo "no ScreenScraper metadata in $META (FRANK_SNES_METADATA): the card without box art" >&2
fi
rm -f "release/sdcard_$V.zip"
(cd "$T" && zip -qr -X "$OLDPWD/release/sdcard_$V.zip" README.md snes)
echo "release/sdcard_$V.zip"
