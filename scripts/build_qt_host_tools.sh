#!/usr/bin/env bash
# Build Qt's host tools (moc, rcc, uic, ...) for the Windows cross build:
# Linux programs of exactly the Qt version in the Windows sysroot
# (packaging/windows/msys2-packages.lock), which Qt requires of a cross build
# -- a distribution's Qt is a different version and Qt doesn't promise its
# tools' output works across versions. A qtbase build for this machine,
# without the parts no tool needs; nothing of it is shipped.
#
# The source is checked against its pinned SHA-256 (Qt publishes it next to
# the tarball). Output, under third_party/windows/ (gitignored):
#   qtbase-everywhere-src-<version>.tar.xz   the verified source
#   qt-host-<version>/                       the install, QT_HOST_PATH for
#                                            cmake/mingw-w64-ucrt64.cmake
# A finished build of the same version is reused. Needs cmake, ninja and a
# C++ compiler.
set -euo pipefail

QT_VERSION=6.12.1
QT_SHA256=cd837bb9fd631e20439a04eaa0c2f252f19ad92fdf5adf10229d0fbc2fab2d53
URL="https://download.qt.io/official_releases/qt/${QT_VERSION%.*}/${QT_VERSION}/submodules/qtbase-everywhere-src-${QT_VERSION}.tar.xz"

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
CACHE="$REPO_ROOT/third_party/windows"
OUT="$CACHE/qt-host-$QT_VERSION"

case "${1:-}" in
    --print-dir) echo "$OUT"; exit 0 ;;
    "") ;;
    -h|--help)
        echo "Usage: $(basename "$0") [--print-dir]"
        echo "Builds Qt $QT_VERSION's host tools into $OUT (reused when done)."
        exit 0
        ;;
    *) echo "Unknown option: $1" >&2; exit 1 ;;
esac

# The tools must be the sysroot's Qt version: a lock update that moves Qt
# needs this script's version and checksum moved with it.
LOCKED=$(awk '$1 == "qt6-base" { sub(/-[0-9]+$/, "", $2); print $2 }' \
    "$REPO_ROOT/packaging/windows/msys2-packages.lock")
if [[ "$LOCKED" != "$QT_VERSION" ]]; then
    echo "The Windows sysroot has Qt $LOCKED, this script builds $QT_VERSION's tools:" \
        "update QT_VERSION and QT_SHA256" >&2
    exit 1
fi

if [[ -x "$OUT/libexec/moc" && -f "$OUT/.built" ]]; then
    echo "Qt $QT_VERSION host tools already in $OUT"
    exit 0
fi

mkdir -p "$CACHE"
TARBALL="$CACHE/qtbase-everywhere-src-$QT_VERSION.tar.xz"
if [[ ! -f "$TARBALL" ]]; then
    echo "Downloading $URL"
    curl -fsSL --retry 3 -o "$TARBALL.part" "$URL"
    mv "$TARBALL.part" "$TARBALL"
fi
echo "$QT_SHA256  $TARBALL" | sha256sum -c -

WORK=$(mktemp -d "$CACHE/qt-host-build.XXXXXX")
trap 'rm -rf "$WORK"' EXIT
tar -xJf "$TARBALL" -C "$WORK"
# Gui and Widgets are built because their tools packages (Qt6GuiTools,
# Qt6WidgetsTools) are what a cross build's find_package(Qt6 Widgets) asks
# the host for; what they'd draw with isn't.
# OpenGL is ruled out as an input too: FEATURE_opengl=OFF alone still
# fails configure on a machine without GL headers.
cmake -S "$WORK/qtbase-everywhere-src-$QT_VERSION" -B "$WORK/build" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$OUT" \
    -DQT_BUILD_EXAMPLES=OFF -DQT_BUILD_TESTS=OFF -DBUILD_WITH_PCH=OFF \
    -DFEATURE_xcb=OFF -DFEATURE_opengl=OFF -DFEATURE_vulkan=OFF -DFEATURE_dbus=OFF \
    -DFEATURE_sql=OFF -DFEATURE_network=OFF -DFEATURE_printsupport=OFF \
    -DFEATURE_glib=OFF -DFEATURE_icu=OFF -DFEATURE_fontconfig=OFF \
    -DFEATURE_system_freetype=OFF -DFEATURE_system_harfbuzz=OFF \
    -DFEATURE_system_png=OFF -DFEATURE_system_jpeg=OFF -DFEATURE_system_zlib=OFF \
    -DFEATURE_system_pcre2=OFF -DFEATURE_system_doubleconversion=OFF \
    -DINPUT_openssl=no -DINPUT_opengl=no > "$WORK/configure.log" 2>&1 \
    || { tail -40 "$WORK/configure.log"; exit 1; }
cmake --build "$WORK/build" -j"$(nproc)" > "$WORK/build.log" 2>&1 \
    || { tail -40 "$WORK/build.log"; exit 1; }
rm -rf "$OUT"
cmake --install "$WORK/build" > /dev/null
touch "$OUT/.built"
echo "Qt $QT_VERSION host tools ready in $OUT"
