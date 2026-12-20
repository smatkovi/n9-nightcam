#!/bin/sh
# Cross-builds bin/nachtkamera for the N9 (MeeGo Harmattan) with the QtSDK's
# MADDE toolchain (GCC 4.4, C++98) against the Harmattan sysroot.
#
#   tools/build.sh      # -> build/nachtkamera
#
# Links against the phone's libFCam: copy /usr/lib/libFCam.so.1.2.2 from the
# N9 to fcam-ref/ (it is Nokia's, never commit it).
set -e
cd "$(dirname "$0")/.."
MADDE=${MADDE:-$HOME/QtSDK/Madde}
CXX=${CXX_HARMATTAN:-$MADDE/toolchains/arm-2009q3-67-arm-none-linux-gnueabi-x86_64-unknown-linux-gnu/arm-2009q3-67/bin/arm-none-linux-gnueabi-g++}
SYSROOT=${SYSROOT:-$MADDE/sysroots/harmattan_sysroot_10.2011.34-1_slim}
MOC=${MOC:-$HOME/QtSDK/Simulator/Qt/gcc/bin/moc}
QTINC=$SYSROOT/usr/include/qt4
INC="-I$QTINC -Isrc"
for m in QtCore QtGui QtDeclarative; do INC="$INC -I$QTINC/$m"; done
CXXFLAGS="--sysroot=$SYSROOT -O2 -Wall -DQT_NO_DEBUG -DQ_WS_MAEMO_6 $INC"
# libFCam uses libjpeg and librt without recording them: keep both.
LIBS="-lQtDeclarative -lQtMeeGoGraphicsSystemHelper -lQtGui -lQtCore -Wl,--no-as-needed -ljpeg -lrt -lpthread"

OBJ=build/obj
mkdir -p "$OBJ" build/fcamlib
[ -f fcam-ref/libFCam.so.1.2.2 ] || { echo "fcam-ref/libFCam.so.1.2.2 missing (copy it from the N9)" >&2; exit 1; }
ln -sf ../../fcam-ref/libFCam.so.1.2.2 build/fcamlib/libFCam.so.1
# The pixel loops (src/kern) with a current GCC and NEON: the SDK's GCC 4.4
# leaves float maths on the A8's slow, non-pipelined VFP. Plain C without
# libc calls and the same hard-float calling convention, so the object
# links into the GCC 4.4 binary. Any armv7 hard-float GCC >= 8 will do; the
# default is the musl cross compiler the Rust builds of the other N9 apps use.
CC_NEON=${CC_NEON:-/tmp/rust/armv7l-linux-musleabihf-cross/bin/armv7l-linux-musleabihf-gcc}
[ -x "$CC_NEON" ] || { echo "CC_NEON ($CC_NEON) missing: an armv7 hard-float GCC >= 8" >&2; exit 1; }
"$CC_NEON" -std=c99 -O3 -ffast-math -ftree-vectorize -mcpu=cortex-a8 -mfpu=neon -mfloat-abi=hard \
    -fno-stack-protector -fno-pic -fno-pie -fno-asynchronous-unwind-tables -Wall \
    -c src/kern/nk_kerne.c -o "$OBJ/nk_kerne.o"
"$MOC" -DQ_WS_MAEMO_6 $INC src/Kamera.h -o "$OBJ/moc_Kamera.cpp"
for f in src/main.cpp src/Kamera.cpp src/Bildarbeit.cpp "$OBJ/moc_Kamera.cpp"; do
    "$CXX" $CXXFLAGS -c "$f" -o "$OBJ/$(basename "$f" .cpp).o"
done
"$CXX" --sysroot="$SYSROOT" -Wl,-O1 -Wl,--as-needed -s -o build/nachtkamera \
    "$OBJ"/main.o "$OBJ"/Kamera.o "$OBJ"/Bildarbeit.o "$OBJ"/moc_Kamera.o "$OBJ"/nk_kerne.o \
    -Lbuild/fcamlib -l:libFCam.so.1 \
    -L"$SYSROOT/usr/lib" -Wl,-rpath-link,"$SYSROOT/usr/lib" $LIBS
# libFCam has no SONAME, so ld records the search path; point it at the phone's name.
patchelf --replace-needed build/fcamlib/libFCam.so.1 libFCam.so.1 build/nachtkamera
echo "== build/nachtkamera ($(stat -c %s build/nachtkamera) B)"
