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
# found nowhere fails the package. Every DLL is mapped to the package and
# version it comes from (MSYS2's by the lock, the compiler runtime's by
# Debian's package), checked against the licence review
# (packaging/windows/licenses.tsv); each MSYS2 package brings its licence
# folder (share/doc/orbis-reframe/licenses/msys2/), and BUNDLED.txt lists
# every DLL with where it came from.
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

# --- licences: every bundled DLL mapped to the package and version it comes
# from, checked against the licence review (packaging/windows/licenses.tsv);
# each package's licence texts; BUNDLED.txt lists the DLLs.
licenses="$top/share/doc/orbis-reframe/licenses"
mkdir -p "$licenses/msys2" "$licenses/ffmpeg" "$licenses/mingw-w64"
cp "$ffmpeg"/share/doc/ffmpeg/* "$licenses/ffmpeg/"
cp /usr/share/doc/gcc-mingw-w64-base/copyright "$licenses/mingw-w64/gcc-runtime-copyright"
cp /usr/share/doc/mingw-w64-common/copyright "$licenses/mingw-w64/mingw-w64-copyright"
ffmpeg_version=$("$REPO_ROOT/scripts/build_ffmpeg.sh" --print-version)
ncnn_version=$(basename "$ncnn")
ncnn_version=${ncnn_version#ncnn-}
ncnn_version=${ncnn_version%-windows-mingw}
# The upstream part of a version: without MSYS2's pkgrel or Debian's revision.
upstream() { if [[ "$1" == *-* ]]; then echo "${1%-*}"; else echo "$1"; fi; }
# Which MSYS2 package file each DLL is from, by lock row (two versions of a
# package can both be bundled), and each package's licence files: those
# under share/licenses/, or named so elsewhere (ICU keeps its in share/icu/).
declare -A owner=() pkglic=()
while read -r pkg ver file _; do
    [[ "$pkg" == \#* || -z "$pkg" ]] && continue
    while read -r f; do
        if [[ "$f" == ucrt64/bin/*.dll ]]; then
            owner[$(basename "${f,,}")]="$pkg $ver"
        elif [[ "$f" != */ && ( "$f" == ucrt64/share/licenses/* ||
                 "$(basename "${f^^}")" =~ ^(LICENSE|LICENCE|COPYING|NOTICE|COPYRIGHT) ) ]]; then
            pkglic[$pkg]+="$f"$'\n'
        fi
    done < <(tar --zstd -tf "$TP/windows/msys2/$file")
done < packaging/windows/msys2-packages.lock
# DLL <TAB> package <TAB> version <TAB> origin (msys2, debian, ours).
manifest="$BUILD_DIR/bundled.tsv"
: > "$manifest"
for key in $(printf '%s\n' "${!from[@]}" | sort); do
    src=${from[$key]}
    dll=$(basename "$src")
    if [[ "$src" == "$ffmpeg"/* ]]; then
        printf '%s\tffmpeg\t%s\tours\n' "$dll" "$ffmpeg_version"
    elif [[ "$src" == "$ncnn"/* ]]; then
        printf '%s\tncnn\t%s\tours\n' "$dll" "$ncnn_version"
    elif [[ -n "${owner[$key]:-}" ]]; then
        read -r pkg ver <<< "${owner[$key]}"
        printf '%s\t%s\t%s\tmsys2\n' "$dll" "$pkg" "$ver"
    else
        # The compiler's runtime: Debian's package, by its source package.
        deb=$(dpkg -S "$(readlink -f "$src")" 2> /dev/null | sed -n '1s/:.*//p' || true)
        if [[ -z "$deb" ]]; then
            echo "FAIL: $dll: can't tell which package it comes from ($src)" >&2
            missing=1
            continue
        fi
        printf '%s\t%s\tdebian\n' "$dll" "$(dpkg-query -W -f '${source:Package}\t${source:Version}' "$deb")"
    fi
done >> "$manifest"
[[ "$missing" -eq 0 ]] || exit 1

# The review: a row for every package and upstream version bundled, and no
# row nothing bundled needs.
declare -A review=() used=()
while IFS=$'\t' read -r pkg ver _ offer _; do
    [[ -z "$pkg" || "$pkg" == \#* || "$pkg" == package ]] && continue
    review["$pkg $(upstream "$ver")"]=$offer
done < packaging/windows/licenses.tsv
lic_fail=0
while IFS=$'\t' read -r dll pkg ver _; do
    k="$pkg $(upstream "$ver")"
    if [[ -z "${review[$k]:-}" ]]; then
        echo "FAIL: $dll: $pkg $ver isn't in packaging/windows/licenses.tsv (review it)" >&2
        lic_fail=1
    fi
    used[$k]=$ver
done < "$manifest"
for k in "${!review[@]}"; do
    [[ -n "${used[$k]:-}" ]] \
        || { echo "FAIL: $k is in packaging/windows/licenses.tsv but nothing bundled comes from it" >&2; lic_fail=1; }
done
[[ "$lic_fail" -eq 0 ]] \
    || { echo "== the zip and its licence review (packaging/windows/licenses.tsv) differ" >&2; exit 1; }

# Each MSYS2 package's licence texts.
for pkg in $(awk -F'\t' '$4 == "msys2" { print $2 }' "$manifest" | sort -u); do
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
done
[[ "$missing" -eq 0 ]] || exit 1
{
    echo "The DLLs in this folder and where each comes from, with where its"
    echo "licence texts are."
    echo
    while IFS=$'\t' read -r dll pkg ver origin; do
        case "$origin:$pkg" in
            ours:ffmpeg) echo "$dll  FFmpeg $ver, built from source (licenses/ffmpeg/)" ;;
            ours:ncnn) echo "$dll  ncnn $ver, built from source (licenses/ncnn-LICENSE.txt)" ;;
            msys2:*) echo "$dll  MSYS2 mingw-w64-ucrt-x86_64-$pkg $ver (licenses/msys2/$pkg/)" ;;
            debian:*) echo "$dll  Debian $pkg $ver, the MinGW-w64 runtime (licenses/mingw-w64/)" ;;
        esac
    done < "$manifest"
} > "$licenses/BUNDLED.txt"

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
"$REPO_ROOT/scripts/third_party_tables.sh" --check || fail=1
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
