#!/bin/sh
# The SP-16 release ZIP, whose contents are dragged into the stick's Plugins folder: Mystik.clap and Mystik/docs/.
#   tools/package-sp16.sh <sp16plugins checkout> build/Mystik-sp16.clap build/Mystik-<version>-SP-16.zip
set -eu
if [ "$#" -ne 3 ]; then
    echo "Usage: $0 <sp16plugins> <unit.clap> <output.zip>" >&2
    exit 2
fi
repo=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
version=$(sed -n 's/^#define MYSTIK_VERSION "\(.*-sp16\..*\)"$/\1/p' "$repo/src/params.h")
if [ "$(basename -- "$3")" != "Mystik-$version-SP-16.zip" ]; then
    echo "Name the ZIP Mystik-$version-SP-16.zip" >&2
    exit 2
fi
LC_ALL=C grep -aFq "$version" "$2" || { echo "$2 is not version $version: build it again" >&2; exit 1; }
grep -Fq "**$version**" "$repo/docs/sp16/README.md" || { echo "docs/sp16/README.md is not the guide for $version" >&2; exit 1; }
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
trap 'exit 1' HUP INT TERM
mkdir -p "$stage/docs/licenses"
cp "$2" "$stage/Mystik.clap"
cp "$repo"/docs/sp16/*.webp "$repo/docs/sp16/README.md" "$repo/THIRD_PARTY.md" "$repo/LICENSE.txt" "$stage/docs/"
cp "$repo"/licenses/*.txt "$stage/docs/licenses/"
cp "$repo/third_party/clap/LICENSE" "$stage/docs/licenses/MIT-CLAP.txt"
sh "$1/template/package.sh" "$stage/Mystik.clap" "$stage/docs" "$3"
