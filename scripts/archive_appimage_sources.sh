#!/usr/bin/env bash
# Keep a copy of the Debian sources an AppImage release links to, in case
# snapshot.debian.org loses them while the release is still offered
# (docs/RELEASE.md). Reads the sources list in a release's
# orbis-reframe-<version>-appimage-sources.tar (or -windows-sources.tar: the
# Windows zip's MinGW-w64 runtime), or such a list itself, and downloads each
# linked source package version from snapshot.debian.org into
# DIR/<package>/<version>/ (the .dsc and its tarballs), checked against the
# SHA-1 snapshot.debian.org files them under. A version already there is
# checked and kept, so each one is stored once however many releases link it.
#
#   scripts/archive_appimage_sources.sh SOURCES_TAR|SOURCES_TXT DIR
#
# Needs curl and jq. The sources this project hosts itself (FFmpeg, the
# AppImage runtime, MSYS2's source packages) are in that archive and not
# fetched.
set -euo pipefail

die() { echo "$*" >&2; exit 1; }
# shellcheck source=snapshot_debian.sh
. "$(dirname "${BASH_SOURCE[0]}")/snapshot_debian.sh"

case "${1:-}" in
    -h|--help) sed -n '2,17s/^# \{0,1\}//p' "$0"; exit 0 ;;
esac
[[ $# -eq 2 ]] || die "Usage: $(basename "$0") SOURCES_TAR|SOURCES_TXT DIR"
list=$1
dir=$2
[[ -f "$list" ]] || die "no $list"
command -v jq > /dev/null || die "jq isn't installed"
listing=$(mktemp)
extracted=$(mktemp)
trap 'rm -f "$listing" "$extracted"' EXIT
# The archive holds one folder, named as the archive, with the list
# (appimage-sources.txt or windows-sources.txt) in it.
if [[ "$list" == *.tar ]]; then
    name=$(basename "$list" .tar)
    tar -xOf "$list" --wildcards "$name/*-sources.txt" > "$extracted" || die "no sources list in $list"
    list=$extracted
fi
unreachable="snapshot.debian.org is unreachable or overloaded; run this again later (what's already downloaded is kept)"

mapfile -t urls < <(grep -o 'https://snapshot\.debian\.org/package/[^ ]*/' "$list")
(( ${#urls[@]} > 0 )) || die "no snapshot.debian.org links in $list"
for url in "${urls[@]}"; do
    path=${url#https://snapshot.debian.org/package/}
    src=${path%%/*}
    ver=${path#*/}
    ver=${ver%/}
    dest="$dir/$src/${ver//%3A/:}"
    mkdir -p "$dest"
    # hash <TAB> file name, one per source file of that version.
    rc=0
    snapshot_fetch "https://snapshot.debian.org/mr/package/$src/$ver/srcfiles?fileinfo=1" "$listing" || rc=$?
    (( rc == 2 )) && die "can't list $src $ver: $unreachable"
    (( rc == 0 )) || die "snapshot.debian.org has no $src $ver"
    files=$(jq -r '.fileinfo | to_entries[] | "\(.key)\t\(.value[0].name)"' "$listing") \
        || die "snapshot.debian.org's list of $src $ver isn't the JSON expected"
    [[ -n "$files" ]] || die "snapshot.debian.org lists no files for $src $ver"
    while IFS=$'\t' read -r sha1 name; do
        f="$dest/$name"
        if ! echo "$sha1  $f" | sha1sum -c --status - 2> /dev/null; then
            echo "Downloading $src $ver: $name"
            rc=0
            snapshot_fetch "https://snapshot.debian.org/file/$sha1" "$f.part" || rc=$?
            (( rc == 2 )) && die "can't download $name: $unreachable"
            (( rc == 0 )) || die "snapshot.debian.org lists $name for $src $ver but doesn't have it"
            mv "$f.part" "$f"
            echo "$sha1  $f" | sha1sum -c --quiet - || die "$f: not the file snapshot.debian.org lists"
        fi
    done <<< "$files"
    echo "$src $ver: $(wc -l <<< "$files") files in $dest"
done
echo "Archive: $(du -sh "$dir" | cut -f1) in $dir"
