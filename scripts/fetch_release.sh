#!/usr/bin/env bash
# Download a GitHub release's files -- usually the draft the release workflow
# (.github/workflows/release.yml) made -- into dist/<target>/,
# dist/appimage/ and dist/windows/, laid out as scripts/package.sh leaves them, so
# scripts/release_test.sh tests exactly
# what will be published (docs/RELEASE.md). Needs the GitHub CLI, logged in
# (drafts are only visible to the repository's maintainers).
#
# Usage: scripts/fetch_release.sh vX.Y.Z
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# shellcheck source=targets.sh
. "$REPO_ROOT/scripts/targets.sh"

tag=${1:-}
[[ $tag == v* ]] || { echo "Usage: $(basename "$0") vX.Y.Z" >&2; exit 1; }
version=${tag#v}

download=$(mktemp -d)
trap 'rm -rf "$download"' EXIT
gh release download "$tag" --dir "$download"
[[ -f "$download/SHA256SUMS" ]] \
    || { echo "$tag has no SHA256SUMS (releases up to 0.14.0 have a .sha256 per file)" >&2; exit 1; }

# put DIR FILE...: FILEs into DIR, with their lines of the release's
# SHA256SUMS in DIR/SHA256SUMS. Every file has one but the .zsync (only
# update tools read it, and they check the AppImage against the hash in it).
put() {
    local dir=$1 f line
    shift
    for f in "$@"; do
        cp "$download/$f" "$dir/"
        line=$(awk -v f="$f" '$2 == f || $2 == "*" f' "$download/SHA256SUMS")
        [[ -n $line || $f == *.zsync ]] || { echo "$f isn't in the release's SHA256SUMS" >&2; exit 1; }
        [[ -z $line ]] || echo "$line" >> "$dir/SHA256SUMS"
    done
}

for target in "${ORBIS_TARGETS[@]}"; do
    # The .deb's file name per target (package.sh: its Version's '~' as '.').
    case $target in
        debian-testing) deb="orbis-reframe_${version}_amd64.deb" ;;
        debian-13) deb="orbis-reframe_${version}.deb13_amd64.deb" ;;
        ubuntu-26.04) deb="orbis-reframe_${version}.ubuntu26.04_amd64.deb" ;;
    esac
    dir="$REPO_ROOT/dist/$target"
    rm -rf "$dir"
    mkdir -p "$dir"
    put "$dir" "$deb" "orbis-reframe-$version-$target-x86_64.tar.xz" "orbis-reframe-$version-source.tar.xz"
    echo "== $target: $(ls "$dir" | tr '\n' ' ')"
done

# The AppImage and the files that go with it, as package.sh --target
# appimage leaves them.
dir="$REPO_ROOT/dist/appimage"
rm -rf "$dir"
mkdir -p "$dir"
put "$dir" "orbis-reframe-$version-x86_64.AppImage" "orbis-reframe-$version-x86_64.AppImage.zsync" \
    "orbis-reframe-$version-appimage-sources.tar"
# A download isn't executable; package.sh leaves the AppImage so.
chmod +x "$dir/orbis-reframe-$version-x86_64.AppImage"
echo "== appimage: $(ls "$dir" | tr '\n' ' ')"

# The Windows zip, as package.sh --target windows leaves it. It's tested by
# hand on a Windows PC.
dir="$REPO_ROOT/dist/windows"
rm -rf "$dir"
mkdir -p "$dir"
put "$dir" "orbis-reframe-$version-windows-x86_64.zip" "orbis-reframe-$version-windows-sources.tar"
echo "== windows: $(ls "$dir" | tr '\n' ' ')"
