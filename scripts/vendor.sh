#!/usr/bin/env bash
# Copies Blood's Android host (MIT) into android/vendor at the version workspace.blood pins.
set -euo pipefail
cd "$(dirname "$0")/.."
version=$(sed -n 's/.*toolchain: "\(.*\)".*/\1/p' workspace.blood)
out=android/vendor
[ "$(cat $out/.version 2>/dev/null || true)" = "$version" ] && exit 0
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
git clone --quiet --depth 1 --branch "v$version" https://github.com/anomalyco/blood "$tmp/blood"
ui=$tmp/blood/pkg/ui
rm -rf $out
mkdir -p $out/android $out/mac
cp "$ui"/{ui_host_abi.h,ui_host_abi_gen.h,ui_clips.h,ui_icons.h,ui_ime.h} $out/
cp "$ui/mac/ui_types.h" $out/mac/
cp "$ui/android/AndroidApp.h" $out/android/
cp -r "$ui/android/host" "$ui/android/java" $out/android/
rm -rf $out/android/host/test_stubs $out/android/host/*_test.c
echo "$version" > $out/.version
