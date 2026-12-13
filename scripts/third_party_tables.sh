#!/usr/bin/env bash
# The tables of THIRD_PARTY.md's "Bundled in the AppImage" and "Bundled in
# the Windows build" sections, made from their licence reviews
# (packaging/appimage/licenses.tsv, packaging/windows/licenses.tsv), so the
# two can't drift: each package build fails unless every bundled package has
# a row there, and runs this with --check. Versions are the upstream ones (a
# new Debian revision or MSYS2 pkgrel of a reviewed version changes neither
# file).
#
#   scripts/third_party_tables.sh           print the tables
#   scripts/third_party_tables.sh --check   compare them with THIRD_PARTY.md's
#   scripts/third_party_tables.sh --update  write them into THIRD_PARTY.md
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
DOC="$REPO_ROOT/THIRD_PARTY.md"
END='<!-- End of the generated table. -->'
begin() {
    echo "<!-- Generated from packaging/$1/licenses.tsv by scripts/third_party_tables.sh --update; the $2 build checks it. -->"
}

# $1: appimage or windows.
table() {
    local kind=$1
    if [[ "$kind" == appimage ]]; then begin appimage AppImage; else begin windows "Windows zip's"; fi
    echo
    echo "| Component | From | Version | License | Source |"
    echo "|---|---|---|---|---|"
    awk -F'\t' -v kind="$kind" '
        /^#/ || NF == 0 || $1 == "package" { next }
        {
            v = $2
            sub(/^[0-9]+:/, "", v)          # epoch
            if (v ~ /-/) sub(/-[^-]*$/, "", v)  # Debian revision, MSYS2 pkgrel
            if ($1 == "ffmpeg") from = "our build (`scripts/build_ffmpeg.sh`), configure line in `licenses/ffmpeg/configure.txt`"
            else if ($1 == "ncnn") from = "Tencent'"'"'s release"
            else if ($1 == "type2-runtime") from = "upstream'"'"'s release (`scripts/build_appimage_runtime.sh`), the AppImage'"'"'s runtime"
            else if (kind == "appimage") from = "Debian 13"
            else if ($1 == "gcc-mingw-w64" || $1 == "mingw-w64") from = "Debian testing, the cross compiler'"'"'s runtime"
            else from = "MSYS2 UCRT64"
            if (kind == "appimage") { lic = $4; offer = $5 } else { lic = $3; offer = $4 }
            if (offer == "snapshot") src = "snapshot.debian.org"
            else if (offer == "hosted") src = "on the release"
            else src = "--"
            printf "| %s | %s | %s | %s | %s |\n", $1, from, v, lic, src
        }' "$REPO_ROOT/packaging/$kind/licenses.tsv"
    echo
    echo "$END"
}

# THIRD_PARTY.md with each table's lines, from its BEGIN to the END after
# it, replaced by the table.
updated() {
    local kind b t text
    text=$(cat "$DOC")
    for kind in appimage windows; do
        if [[ "$kind" == appimage ]]; then b=$(begin appimage AppImage); else b=$(begin windows "Windows zip's"); fi
        grep -qxF "$b" <<< "$text" \
            || { echo "THIRD_PARTY.md has no generated $kind table (its marker comment)" >&2; return 1; }
        t=$(table "$kind")
        text=$(awk -v begin="$b" -v end="$END" -v table="$t" '
            $0 == begin { print table; skip = 1; next }
            skip && $0 == end { skip = 0; next }
            !skip' <<< "$text")
    done
    echo "$text"
}

case "${1:-}" in
    "") table appimage; echo; table windows ;;
    --check)
        new=$(updated)
        if [[ "$new" != "$(cat "$DOC")" ]]; then
            echo "THIRD_PARTY.md's tables don't match the licence reviews (packaging/*/licenses.tsv):" >&2
            diff <(cat "$DOC") <(echo "$new") >&2 || true
            echo "(scripts/third_party_tables.sh --update writes them)" >&2
            exit 1
        fi
        ;;
    --update)
        new=$(updated)
        echo "$new" > "$DOC"
        ;;
    -h|--help) sed -n '2,12s/^# \{0,1\}//p' "$0" ;;
    *) echo "Unknown option: $1" >&2; exit 1 ;;
esac
