#!/bin/sh
set -eu
binary=$(realpath "$1")
output=$(realpath -m "$2")
tool=$3
runtime=${4:-}
root=$(cd "$(dirname "$0")/../.." && pwd)
appdir=$(mktemp -d)/b-launcher.AppDir
mkdir -p "$appdir/usr/bin" "$appdir/usr/share/icons/hicolor/scalable/apps"
cp "$binary" "$appdir/usr/bin/b-launcher"
chmod 755 "$appdir/usr/bin/b-launcher"
cp "$root/assets/images/logo.svg" "$appdir/usr/share/icons/hicolor/scalable/apps/b-launcher.svg"
python3 - "$root/assets/images/b-launcher.icns" "$appdir/b-launcher.png" <<'PY'
import struct, sys
with open(sys.argv[1], "rb") as f:
    data = f.read()
pos = 8
while pos + 8 <= len(data):
    tag = data[pos:pos + 4]
    size = struct.unpack(">I", data[pos + 4:pos + 8])[0]
    if tag == b"ic08" and size > 8:
        with open(sys.argv[2], "wb") as out:
            out.write(data[pos + 8:pos + size])
        sys.exit(0)
    pos += size
sys.exit("ic08 PNG icon not found in " + sys.argv[1])
PY
cp "$root/assets/b-launcher.desktop" "$appdir/b-launcher.desktop"
ln -s usr/bin/b-launcher "$appdir/AppRun"
if [ -n "$runtime" ]; then
    ARCH=${ARCH:-x86_64} APPIMAGE_EXTRACT_AND_RUN=1 "$tool" --no-appstream --runtime-file "$runtime" "$appdir" "$output"
else
    ARCH=${ARCH:-x86_64} APPIMAGE_EXTRACT_AND_RUN=1 "$tool" --no-appstream "$appdir" "$output"
fi
rm -rf "$(dirname "$appdir")"
