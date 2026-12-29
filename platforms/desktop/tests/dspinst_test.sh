#!/bin/sh
# Needs g++, g++-arm-linux-gnueabihf and qemu-user
set -e
cd "$(dirname "$0")"
out=$(mktemp -d)
flags="-O1 -std=c++17 -w -I../include -I../../../core/libs/Audio/utility"
g++ $flags -DPLATFORM_DESKTOP dspinst_test.cpp -o "$out/mac"
arm-linux-gnueabihf-g++ $flags -static -mthumb -mcpu=cortex-a15 -DKINETISK dspinst_test.cpp -o "$out/arm"
"$out/mac" > "$out/mac.txt"
qemu-arm "$out/arm" > "$out/arm.txt"
cmp "$out/mac.txt" "$out/arm.txt"
echo "all DSP functions give the same results as the ARM instructions"
rm -r "$out"
