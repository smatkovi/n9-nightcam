#!/bin/sh
# Packs build/nachtkamera, the QML and the icon into a Harmattan .deb.
#
#   tools/build-deb.sh VERSION      # -> build/nachtkamera_VERSION_armel.deb
#
# No versioned dependencies: the installed Qt is 4.7.4~git..., and "~" sorts
# below the empty string in Debian, so ">= 4.7.4" would fail.
set -e
cd "$(dirname "$0")/.."
VERSION=${1:?version}
STAGE=build/stage
rm -rf "$STAGE"
[ -x build/nachtkamera ] || { echo "build/nachtkamera missing -- run tools/build.sh" >&2; exit 1; }

mkdir -p "$STAGE/opt/nachtkamera/bin" "$STAGE/opt/nachtkamera/qml" \
         "$STAGE/usr/share/applications" "$STAGE/usr/share/icons/hicolor/80x80/apps" "$STAGE/DEBIAN"
cp build/nachtkamera "$STAGE/opt/nachtkamera/bin/"
chmod 755 "$STAGE/opt/nachtkamera/bin/nachtkamera"
if [ -x build/fcamtest ]; then
    cp build/fcamtest "$STAGE/opt/nachtkamera/bin/"
    chmod 755 "$STAGE/opt/nachtkamera/bin/fcamtest"
fi
mkdir -p "$STAGE/usr/share/policy/etc/syspart.conf.d"
cp packaging/nachtkamera.syspart.conf "$STAGE/usr/share/policy/etc/syspart.conf.d/nachtkamera.conf"
cp qml/*.qml "$STAGE/opt/nachtkamera/qml/"
cp packaging/nachtkamera.desktop "$STAGE/usr/share/applications/"
cp icons/icon-80.png "$STAGE/usr/share/icons/hicolor/80x80/apps/nachtkamera.png"
cp packaging/postinst "$STAGE/DEBIAN/"
chmod 755 "$STAGE/DEBIAN/postinst"
cp packaging/_aegis "$STAGE/DEBIAN/_aegis"

VERSION="$VERSION" python3 - <<'PY'
import base64, io, os, textwrap
icon = base64.b64encode(open("icons/icon-64.png", "rb").read()).decode("ascii")
text = io.open("packaging/control.in", encoding="utf-8").read()
text = text.replace("@VERSION@", os.environ["VERSION"])
# each base64 line needs a leading space, or the package manager shows no icon
text = text.replace("@ICON@", "\n".join(" " + z for z in textwrap.wrap(icon, 76)))
io.open("build/stage/DEBIAN/control", "w", encoding="utf-8").write(text)
PY
python3 tools/mkdeb.py "$STAGE" "build/nachtkamera_${VERSION}_armel.deb"
