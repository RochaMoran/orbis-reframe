#!/usr/bin/env bash
# Run a cross-built Windows program under Wine: the Windows build's test
# runner (CMAKE_CROSSCOMPILING_EMULATOR in cmake/mingw-w64-ucrt64.cmake).
# Finds the DLLs where the build has them -- our FFmpeg and ncnn first, then
# the sysroot's, then the compiler's runtime -- and uses its own Wine prefix,
# third_party/windows/wineprefix, not ~/.wine.
#
#   scripts/wine_run.sh build-windows/orbis-reframe.exe --version
set -euo pipefail
REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TP="$REPO_ROOT/third_party"

dirs=()
for d in "$("$REPO_ROOT/scripts/build_ffmpeg.sh" --windows --print-dir)/usr/bin" \
         "$TP"/ncnn/*-windows-mingw/bin \
         "$TP/windows/sysroot/ucrt64/bin" \
         "$(dirname "$(x86_64-w64-mingw32ucrt-g++ -print-file-name=libstdc++-6.dll)")" \
         "$(dirname "$(x86_64-w64-mingw32ucrt-g++ -print-file-name=libwinpthread-1.dll)")"; do
    [[ -d "$d" ]] && dirs+=("Z:$(realpath "$d")")
done
WINEPATH=$(IFS=';'; echo "${dirs[*]}")
export WINEPATH
export WINEPREFIX="${WINEPREFIX:-$TP/windows/wineprefix}"
# Wine brings almost no fonts, so titles and gauges would draw no text:
# Liberation Sans (fonts-liberation), metric-compatible, as Arial -- Windows'
# own Arial on a real PC.
fonts="$WINEPREFIX/drive_c/windows/Fonts"
liberation=/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf
if [[ -d "$fonts" && ! -e "$fonts/arial.ttf" && -f "$liberation" ]]; then
    cp "$liberation" "$fonts/arial.ttf"
fi
export WINEDEBUG="${WINEDEBUG:--all}"
# Qt's plugins (platforms, styles, image formats) from the sysroot.
export QT_PLUGIN_PATH="${QT_PLUGIN_PATH:-Z:$TP/windows/sysroot/ucrt64/share/qt6/plugins}"
# No Wine dialogs ("install Mono?") in an unattended run.
export WINEDLLOVERRIDES="${WINEDLLOVERRIDES:-mscoree,mshtml=}"
exec wine "$@"
