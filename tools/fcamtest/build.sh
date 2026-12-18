#!/bin/sh
# Cross-builds tools/fcamtest/fcamtest for the N9. Needs the phone's
# libFCam.so.1.2.2 in fcam-ref/ (not in git; copy it from /usr/lib on the N9).
set -e
cd "$(dirname "$0")/../.."
MADDE=${MADDE:-$HOME/QtSDK/Madde}
CXX=${CXX_HARMATTAN:-$MADDE/toolchains/arm-2009q3-67-arm-none-linux-gnueabi-x86_64-unknown-linux-gnu/arm-2009q3-67/bin/arm-none-linux-gnueabi-g++}
SYSROOT=${SYSROOT:-$MADDE/sysroots/harmattan_sysroot_10.2011.34-1_slim}
mkdir -p build/fcamlib
ln -sf ../../fcam-ref/libFCam.so.1.2.2 build/fcamlib/libFCam.so.1
"$CXX" --sysroot="$SYSROOT" -O2 -Wall -Wno-invalid-offsetof -Isrc -c tools/fcamtest/fcamtest.cpp -o build/fcamtest.o
"$CXX" --sysroot="$SYSROOT" -Wl,-O1 -o build/fcamtest build/fcamtest.o \
    -Lbuild/fcamlib -l:libFCam.so.1 -L"$SYSROOT/usr/lib" -Wl,-rpath-link,"$SYSROOT/usr/lib" -ljpeg -lrt -lpthread
# libFCam has no SONAME, so ld records the search path; point it at the phone's name.
patchelf --replace-needed build/fcamlib/libFCam.so.1 libFCam.so.1 build/fcamtest
echo "== build/fcamtest ($(stat -c %s build/fcamtest) B)"
