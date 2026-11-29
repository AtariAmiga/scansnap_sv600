#!/bin/sh
set -eu

build=$1
fixture=$2
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

# 1. Préparer la capture brute du cahier avec le profil de calibration.
gzip -dc "$fixture" > "$work/raw.ppm"
"$build/sv600-prepare-book" < "$work/raw.ppm" > "$work/calibrated.ppm"

# 2. Séparer les pages avant et après le redressement par splines.
"$build/sv600-split-book" --no-rgb "$work/calibrated.ppm" "$work/left.ppm" "$work/right.ppm"
"$build/sv600-split-book" --dewarp --no-rgb "$work/calibrated.ppm" \
    "$work/rect-left.ppm" "$work/rect-right.ppm"

# 3. Comparer les lignes bleues des deux pages et leur hauteur après la coupe.
"$build/test-book-dewarp" "$work/left.ppm" "$work/rect-left.ppm" \
    "$work/right.ppm" "$work/rect-right.ppm"
