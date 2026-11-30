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
test "$(grep -c '^<polyline.*stroke-dasharray=' "$work/contours.svg")" -eq 4
test "$(grep -c '^<polyline.*stroke-opacity="0.36"' "$work/contours.svg")" -eq 10
test "$(grep -c '^<path.*stroke-dasharray=' "$work/contours.svg")" -eq 1

# 4. Comparer les lignes bleues des deux pages et leur hauteur après la coupe.
"$build/test-book-dewarp" "$work/left.ppm" "$work/rect-left.ppm" \
    "$work/right.ppm" "$work/rect-right.ppm"

# 5. Rejouer le mode arc sur la page droite et comparer la page gauche octet par octet.
"$build/sv600-split-book" --dewarp --arcs droite "$work/calibrated.ppm" \
    "$work/arc-left.ppm" "$work/arc-right.ppm"
cmp "$work/rect-left.ppm" "$work/arc-left.ppm"
"$build/test-book-dewarp" "$work/left.ppm" "$work/arc-left.ppm" \
    "$work/right.ppm" "$work/arc-right.ppm"

# 6. Exporter un cadre sans rééchantillonnage et vérifier son alignement avec le SVG.
"$build/sv600-split-book" --dewarp --arcs droite --recadrage 118 "$work/frame.ppm" \
    --contours "$work/frame.svg" --points "$work/calibrated.ppm" "$work/frame-left.ppm" "$work/frame-right.ppm"
for page in gauche droite; do
    for bord in haut bas lateral; do
        grep -q "class=\"retenu\" data-page=\"$page\" data-bord=\"$bord\"" "$work/frame.svg"
    done
done
test "$(grep -c 'class="ecarte"' "$work/frame.svg")" -gt 0
test "$(grep -c 'class="ancrage"' "$work/frame.svg")" -eq 8
set -- $(sed -n '1s/.*viewBox="\([0-9 ]*\)".*/\1/p' "$work/frame.svg")
test "$#" -eq 4
x=$1 y=$2 width=$3 height=$4
test "$(sed -n '2{p;q;}' "$work/frame.ppm")" = "$width $height"
set -- $(sed -n '2{p;q;}' "$work/calibrated.ppm")
source_width=$1 source_height=$2
test "$((x + width))" -le "$source_width"
test "$((y + height))" -le "$source_height"
test "$width" -lt "$source_width"
source_header=$(head -n 3 "$work/calibrated.ppm" | wc -c)
frame_header=$(head -n 3 "$work/frame.ppm" | wc -c)
dd if="$work/calibrated.ppm" bs=1 skip="$((source_header + 3 * (y * source_width + x)))" \
    count="$((3 * width))" status=none > "$work/source-row"
dd if="$work/frame.ppm" bs=1 skip="$frame_header" count="$((3 * width))" status=none |
    cmp "$work/source-row" -
cmp "$work/arc-left.ppm" "$work/frame-left.ppm"
cmp "$work/arc-right.ppm" "$work/frame-right.ppm"
