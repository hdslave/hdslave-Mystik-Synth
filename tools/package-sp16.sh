#!/bin/sh
# Pass the sp16plugins checkout, the checked unit binary and the output ZIP.
set -eu
if [ "$#" -ne 3 ]; then
    echo "Usage: $0 <sp16plugins> <unit.clap> <output.zip>" >&2
    exit 2
fi
repo=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
trap 'exit 1' HUP INT TERM
mkdir -p "$stage/docs/licenses"
cp "$2" "$stage/Mystik.clap"
cp "$repo"/docs/sp16/*.webp "$repo/docs/sp16/README.md" "$repo/THIRD_PARTY.md" "$repo/LICENSE.txt" "$stage/docs/"
cp "$repo"/licenses/*.txt "$stage/docs/licenses/"
cp "$repo/third_party/clap/LICENSE" "$stage/docs/licenses/MIT-CLAP.txt"
sh "$1/template/package.sh" --name "hdslave Mystik" "$stage/Mystik.clap" "$stage/docs" "$3"
