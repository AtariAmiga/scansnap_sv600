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
"$build/sv600-split-book" "$work/calibrated.ppm" "$work/left.ppm" "$work/right.ppm"
"$build/sv600-split-book" --dewarp --contours "$work/contours.svg" "$work/calibrated.ppm" \
    "$work/rect-left.ppm" "$work/rect-right.ppm"

# 3. Vérifier le tracé des deux bords, de la reliure et des courbes.
test "$(grep -c '^<polyline' "$work/contours.svg")" -eq 14
test "$(grep -c 'stroke="#8dfa55"' "$work/contours.svg")" -eq 2
test "$(grep -c 'stroke-dasharray' "$work/contours.svg")" -eq 1

# 4. Comparer les lignes bleues des deux pages et leur hauteur après la coupe.
"$build/test-book-dewarp" "$work/left.ppm" "$work/rect-left.ppm" \
    "$work/right.ppm" "$work/rect-right.ppm"

# 5. Rejouer le mode arc sur la page droite et comparer la page gauche octet par octet.
"$build/sv600-split-book" --dewarp --arcs droite "$work/calibrated.ppm" \
    "$work/arc-left.ppm" "$work/arc-right.ppm"
cmp "$work/rect-left.ppm" "$work/arc-left.ppm"
"$build/test-book-dewarp" "$work/left.ppm" "$work/arc-left.ppm" \
    "$work/right.ppm" "$work/arc-right.ppm"
