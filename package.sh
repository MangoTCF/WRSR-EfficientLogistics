#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "$0")"
output=build/workshop
plugins="$output/content/tesmioloader/plugins"
mkdir -p "$plugins"
cp build/efficientlogistics_tesmio.{dll,ini} "$plugins/"
cp LICENSE "$output/content/LICENSE.txt"
cp README.md README_RU.md CHANGELOG.md "$output/content/"
cp workshop/{description.txt,description.ru.txt,previewimage.png} "$output/"
git archive --format=zip --prefix=efficient-logistics-tesmio/ -o "$output/content/source.zip" HEAD
