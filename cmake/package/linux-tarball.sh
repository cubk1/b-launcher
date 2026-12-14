#!/bin/sh
set -eu
binary=$(realpath "$1")
output=$(realpath -m "$2")
root=$(cd "$(dirname "$0")/../.." && pwd)
stage=$(mktemp -d)
pkg="$stage/b-launcher"
mkdir -p "$pkg/share/applications" "$pkg/share/icons/hicolor/scalable/apps"
cp "$binary" "$pkg/b-launcher"
chmod 755 "$pkg/b-launcher"
cp "$root/assets/b-launcher.desktop" "$pkg/share/applications/b-launcher.desktop"
cp "$root/assets/images/logo.svg" "$pkg/share/icons/hicolor/scalable/apps/b-launcher.svg"
mkdir -p "$(dirname "$output")"
tar -C "$stage" -czf "$output" b-launcher
rm -rf "$stage"
