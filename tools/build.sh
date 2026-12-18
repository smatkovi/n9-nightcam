#!/bin/sh
# Cross-builds bin/nachtkamera for the N9 (MeeGo Harmattan) with the QtSDK's
# MADDE toolchain (GCC 4.4, C++98) against the Harmattan sysroot.
#
#   tools/build.sh      # -> build/nachtkamera
set -e
cd "$(dirname "$0")/.."
MADDE=${MADDE:-$HOME/QtSDK/Madde}
CXX=${CXX_HARMATTAN:-$MADDE/toolchains/arm-2009q3-67-arm-none-linux-gnueabi-x86_64-unknown-linux-gnu/arm-2009q3-67/bin/arm-none-linux-gnueabi-g++}
SYSROOT=${SYSROOT:-$MADDE/sysroots/harmattan_sysroot_10.2011.34-1_slim}
MOC=${MOC:-$HOME/QtSDK/Simulator/Qt/gcc/bin/moc}
QTINC=$SYSROOT/usr/include/qt4
INC="-I$QTINC -I$QTINC/QtMobility -I$QTINC/QtMultimediaKit -Isrc"
for m in QtCore QtGui QtDeclarative QtOpenGL; do INC="$INC -I$QTINC/$m"; done
CXXFLAGS="--sysroot=$SYSROOT -O2 -Wall -DQT_NO_DEBUG -DQ_WS_MAEMO_6 $INC"
LIBS="-lQtMultimediaKit -lQtDeclarative -lQtOpenGL -lQtMeeGoGraphicsSystemHelper -lQtGui -lQtCore -lpthread"

OBJ=build/obj
mkdir -p "$OBJ"
"$MOC" -DQ_WS_MAEMO_6 $INC src/Kamera.h -o "$OBJ/moc_Kamera.cpp"
for f in src/main.cpp src/Kamera.cpp src/Bildarbeit.cpp "$OBJ/moc_Kamera.cpp"; do
    "$CXX" $CXXFLAGS -c "$f" -o "$OBJ/$(basename "$f" .cpp).o"
done
"$CXX" --sysroot="$SYSROOT" -Wl,-O1 -Wl,--as-needed -s -o build/nachtkamera \
    "$OBJ"/main.o "$OBJ"/Kamera.o "$OBJ"/Bildarbeit.o "$OBJ"/moc_Kamera.o \
    -L"$SYSROOT/usr/lib" -Wl,-rpath-link,"$SYSROOT/usr/lib" $LIBS
echo "== build/nachtkamera ($(stat -c %s build/nachtkamera) B)"
