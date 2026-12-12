#!/usr/bin/env bash
# The Windows build's package (scripts/package.sh --target windows): a clean
# Release build cross-compiled with every feature (docs/dev-environment.md,
# "The Windows build"), its tests under Wine, then one folder zipped ->
#   dist/windows/orbis-reframe-<version>-windows-x86_64.zip (+ .sha256)
#     orbis-reframe-<version>-windows-x86_64/
#       orbis-reframe.exe, the DLLs it loads, qt.conf, plugins/
#       share/orbis-reframe/           models, LUTs
#       share/doc/orbis-reframe/       licences, the manual
#       README.txt                     packaging/windows/README.txt
# followed by the cheap checks (--version under Wine, no build-machine paths,
# the data and licence files).
#
# The DLLs are found by walking the import tables from the program, Qt's
# plugins and ONNX Runtime (both loaded at run time) with objdump, in our
# FFmpeg's, ncnn's, the sysroot's and the compiler's folders, in that order;
# a DLL MinGW has an import library for is Windows' own and stays out. One
# found nowhere fails the package. Each DLL from an MSYS2 package brings that
# package's licence folder (share/doc/orbis-reframe/licenses/msys2/), and
# BUNDLED.txt lists every DLL with where it came from.
#
# Runs on the build machine with the Windows build's tools (g++-mingw-w64-ucrt64,
# nasm, wine, fonts-liberation, zip). Needs the same as package.sh otherwise.
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$REPO_ROOT"
BUILD_DIR="$REPO_ROOT/build-package/windows"
DIST_DIR="$REPO_ROOT/dist/windows"
TP="$REPO_ROOT/third_party"

project_version=$(sed -nE 's/^project\(orbis-reframe VERSION ([0-9.]+).*/\1/p' CMakeLists.txt)
version_header=$(mktemp)
trap 'rm -f "$version_header"' EXIT
cmake -DSOURCE_DIR="$REPO_ROOT" -DVERSION="$project_version" -DOUT="$version_header" \
    -P cmake/GitVersion.cmake
version=$(sed -nE 's/.*ORBIS_VERSION_STRING "([^"]+)".*/\1/p' "$version_header")
name="orbis-reframe-$version-windows-x86_64"
echo "== orbis-reframe $version (windows)"

# The libraries, fetched or built once and reused.
"$REPO_ROOT/scripts/windows_sysroot.py"
"$REPO_ROOT/scripts/build_qt_host_tools.sh"
"$REPO_ROOT/scripts/build_ffmpeg.sh" --windows
"$REPO_ROOT/scripts/fetch_ncnn.sh" --windows
sysroot="$("$REPO_ROOT/scripts/windows_sysroot.py" --print-dir)/ucrt64"
ffmpeg="$("$REPO_ROOT/scripts/build_ffmpeg.sh" --windows --print-dir)/usr"
ncnn=$(echo "$TP"/ncnn/ncnn-*-windows-mingw)

rm -rf "$BUILD_DIR" "$DIST_DIR"
mkdir -p "$DIST_DIR"
PKG_CONFIG_PATH="$ffmpeg/lib/pkgconfig" cmake -B "$BUILD_DIR" -S "$REPO_ROOT" -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="$REPO_ROOT/cmake/mingw-w64-ucrt64.cmake" \
    -DCMAKE_BUILD_TYPE=Release \
    -DORBIS_SOURCE_TREE_FALLBACK=OFF \
    -DORBIS_REQUIRE_ALL_FEATURES=ON \
    -DCMAKE_CXX_FLAGS="-ffile-prefix-map=$REPO_ROOT/=" \
    -DNCNN_ROOT="$ncnn" -DONNXRUNTIME_ROOT="$sysroot"
cmake --build "$BUILD_DIR" -j"$(nproc)"
QT_QPA_PLATFORM=offscreen ctest --test-dir "$BUILD_DIR" --output-on-failure --no-tests=error \
    -j"$(nproc)"

top="$BUILD_DIR/stage/$name"
cmake --install "$BUILD_DIR" --prefix "$top" --strip > /dev/null
cp packaging/windows/README.txt "$top/README.txt"
printf '[Paths]\nPlugins = plugins\n' > "$top/qt.conf"

# Qt's plugins: the Windows platform and style, and SVG for the icons.
plugins=(platforms/qwindows.dll styles/qmodernwindowsstyle.dll
         iconengines/qsvgicon.dll imageformats/qsvg.dll)
for p in "${plugins[@]}"; do
    mkdir -p "$top/plugins/$(dirname "$p")"
    cp "$sysroot/share/qt6/plugins/$p" "$top/plugins/$p"
done

# --- the DLLs
runtime_dirs=("$(dirname "$(x86_64-w64-mingw32ucrt-g++ -print-file-name=libstdc++-6.dll)")"
              "$(dirname "$(x86_64-w64-mingw32ucrt-g++ -print-file-name=libwinpthread-1.dll)")")
search=("$ffmpeg/bin" "$ncnn/bin" "$sysroot/bin" "${runtime_dirs[@]}")
mingw_lib=/usr/x86_64-w64-mingw32ucrt/lib
is_windows_dll() {
    local n=${1,,}
    [[ $n == api-ms-* || $n == ext-ms-* || -e "$mingw_lib/lib${n%.dll}.a" ]]
}
find_dll() {
    local d f
    for d in "${search[@]}"; do
        f=$(find "$d" -maxdepth 1 -iname "$1" -print -quit 2> /dev/null)
        [[ -n "$f" ]] && { echo "$f"; return 0; }
    done
    return 1
}
declare -A from=()
queue=("$top/orbis-reframe.exe")
for p in "${plugins[@]}"; do queue+=("$top/plugins/$p"); done
queue+=("$(find_dll onnxruntime.dll)") # loaded at run time (the voice modes)
missing=0
while [[ ${#queue[@]} -gt 0 ]]; do
    file=${queue[0]}
    queue=("${queue[@]:1}")
    base=$(basename "$file")
    if [[ "$file" != "$top"/* ]]; then
        [[ -n "${from[${base,,}]:-}" ]] && continue
        from[${base,,}]=$file
        cp "$file" "$top/$base"
    fi
    while read -r dll; do
        [[ -n "${from[${dll,,}]:-}" || -e "$top/$dll" ]] && continue
        is_windows_dll "$dll" && continue
        if found=$(find_dll "$dll"); then
            queue+=("$found")
        else
            echo "FAIL: $dll (needed by $base) not found" >&2
            missing=1
        fi
    done < <(x86_64-w64-mingw32ucrt-objdump -p "$file" | sed -nE 's/^\s*DLL Name: (.*)$/\1/p')
done
[[ "$missing" -eq 0 ]] || exit 1
# Debian's runtime DLLs and our ncnn come with their symbols (libstdc++
# alone 29 MB); MSYS2's are stripped already.
x86_64-w64-mingw32ucrt-strip --strip-unneeded "$top"/*.dll

# --- licences: each MSYS2 package a DLL came from, FFmpeg's, the compiler
# runtime's; and the list of every DLL bundled.
licenses="$top/share/doc/orbis-reframe/licenses"
mkdir -p "$licenses/msys2" "$licenses/ffmpeg" "$licenses/mingw-w64"
cp "$ffmpeg"/share/doc/ffmpeg/* "$licenses/ffmpeg/"
cp /usr/share/doc/gcc-mingw-w64-base/copyright "$licenses/mingw-w64/gcc-runtime-copyright"
cp /usr/share/doc/mingw-w64-common/copyright "$licenses/mingw-w64/mingw-w64-copyright"
# Which package each DLL is from, and each package's licence files: those
# under share/licenses/, or named so elsewhere (ICU keeps its in share/icu/).
declare -A owner=() pkgver=() pkglic=()
while read -r pkg ver file _; do
    [[ "$pkg" == \#* || -z "$pkg" ]] && continue
    pkgver[$pkg]=$ver
    while read -r f; do
        if [[ "$f" == ucrt64/bin/*.dll ]]; then
            owner[$(basename "${f,,}")]=$pkg
        elif [[ "$f" != */ && ( "$f" == ucrt64/share/licenses/* ||
                 "$(basename "${f^^}")" =~ ^(LICENSE|LICENCE|COPYING|NOTICE|COPYRIGHT) ) ]]; then
            pkglic[$pkg]+="$f"$'\n'
        fi
    done < <(tar --zstd -tf "$TP/windows/msys2/$file")
done < packaging/windows/msys2-packages.lock
{
    echo "The DLLs in this folder and where each comes from."
    echo
    for key in $(printf '%s\n' "${!from[@]}" | sort); do
        src=${from[$key]}
        if [[ "$src" == "$ffmpeg"/* ]]; then
            echo "$(basename "$src")  FFmpeg $("$REPO_ROOT/scripts/build_ffmpeg.sh" --print-version), built from source (licenses/ffmpeg/)"
        elif [[ "$src" == "$ncnn"/* ]]; then
            echo "$(basename "$src")  ncnn, built from source (licenses/ncnn-LICENSE.txt)"
        elif [[ -n "${owner[$key]:-}" ]]; then
            pkg=${owner[$key]}
            echo "$(basename "$src")  MSYS2 mingw-w64-ucrt-x86_64-$pkg ${pkgver[$pkg]} (licenses/msys2/$pkg/)"
            if [[ -z "${pkglic[$pkg]:-}" ]]; then
                echo "FAIL: MSYS2 package $pkg has no licence file" >&2
                missing=1
            fi
            while read -r f; do
                [[ -z "$f" ]] && continue
                rel=${f#ucrt64/share/licenses/}
                rel=${rel#ucrt64/}
                mkdir -p "$licenses/msys2/$pkg/$(dirname "$rel")"
                cp "$sysroot/${f#ucrt64/}" "$licenses/msys2/$pkg/$rel"
            done <<< "${pkglic[$pkg]:-}"
        else
            echo "$(basename "$src")  the MinGW-w64 GCC runtime (licenses/mingw-w64/)"
        fi
    done
} > "$licenses/BUNDLED.txt"
[[ "$missing" -eq 0 ]] || exit 1

(cd "$BUILD_DIR/stage" && zip -q -r -9 "$DIST_DIR/$name.zip" "$name")
(cd "$DIST_DIR" && sha256sum "$name.zip" > "$name.zip.sha256")

# --- cheap checks, on the unpacked zip
echo "== checks"
check="$BUILD_DIR/check"
mkdir -p "$check"
unzip -q "$DIST_DIR/$name.zip" -d "$check"
dir="$check/$name"
fail=0
# Wine itself, not scripts/wine_run.sh: with no build folders on its DLL
# path, so the program runs from what the zip holds.
reported=$(WINEPREFIX="$TP/windows/wineprefix" WINEDEBUG=-all WINEDLLOVERRIDES="mscoree,mshtml=" \
    wine "$dir/orbis-reframe.exe" --version | tr -d '\r')
[[ "$reported" == "orbis-reframe $version" ]] \
    || { echo "FAIL: --version says '$reported', expected $version" >&2; fail=1; }
for needle in "$REPO_ROOT" "$HOME"; do
    hits=$(grep -rlF "$needle" "$dir" || true)
    [[ -z "$hits" ]] || { echo "FAIL: '$needle' found in:" >&2; echo "$hits" >&2; fail=1; }
done
for f in share/orbis-reframe/models/deepfilternet3/enc.onnx \
         share/orbis-reframe/models/vittrack/vittrack.onnx \
         share/orbis-reframe/models/plates/yolo_v9_s_608_license_plates_heads.ncnn.param \
         "share/orbis-reframe/luts/HLG to Rec.709.cube" share/doc/orbis-reframe/LICENSE \
         share/doc/orbis-reframe/THIRD_PARTY.md share/doc/orbis-reframe/licenses/BUNDLED.txt \
         plugins/platforms/qwindows.dll onnxruntime.dll avcodec-63.dll libncnn.dll; do
    [[ -e "$dir/$f" ]] || { echo "FAIL: $f missing" >&2; fail=1; }
done
if [[ "$fail" -ne 0 ]]; then
    echo "== package checks failed" >&2
    exit 1
fi
echo "== done"
ls -l "$DIST_DIR"
