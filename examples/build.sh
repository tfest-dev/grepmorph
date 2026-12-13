#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Build a deterministic PE32 and retain the map separately as a test oracle.
set -eu
out=${1:-build/lantern}
mkdir -p "$out"
clang --target=i686-pc-windows-msvc -O0 -c "$(dirname "$0")/lantern.c" -o "$out/lantern.obj"
lld-link /entry:start /subsystem:console /nodefaultlib /timestamp:0 /machine:x86 \
    "/out:$out/lantern.exe" "/map:$out/lantern.map" "$out/lantern.obj"
printf 'Outside the mapped image' >>"$out/lantern.exe"
