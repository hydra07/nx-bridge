#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Builds build/tg5040/nx-bridge for the device. Needs zig and nothing else: clang and the device's C library are in it.
set -eu
cd "$(dirname "$0")"
out=build/tg5040
cc="zig cc -target aarch64-linux-gnu.2.28 -std=gnu99 -D_GNU_SOURCE -Wall -Wextra"
mkdir -p "$out"

# The device has the settings library, whatever version that is, and it is not shipped. To link with, one is made here that
# has every function of src/msettings.h with nothing in it.
{
	echo '#include "msettings.h"'
	sed -nE 's/^void ([A-Za-z]+)\(void\);/void \1(void) {}/p; s/^void ([A-Za-z]+)\(int value\);/void \1(int value) { (void)value; }/p; s/^int ([A-Za-z]+)\(void\);/int \1(void) { return 0; }/p' src/msettings.h
} >"$out/nothing.c"
$cc -Isrc -fPIC -shared "$out/nothing.c" -Wl,-soname,libmsettings.so -o "$out/libmsettings.so"
$cc -O2 src/*.c -L"$out" -lmsettings -lpthread -ldl -Wl,-rpath,/mnt/SDCARD/.system/lib -s -o "$out/nx-bridge"
echo "$out/nx-bridge"
