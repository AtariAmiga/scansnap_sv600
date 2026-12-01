#!/bin/sh
set -eu

usage()
{
    printf 'Usage : %s [--entete|--lignes] [--bord-px N] [--morpho-px N] --scanner [DOSSIER]\n' "$0" >&2
    printf '        %s [--entete|--lignes] [--bord-px N] [--morpho-px N] --brut FICHIER.ppm [DOSSIER]\n' "$0" >&2
    exit 2
}

root=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
border=59
morphology=8
reference_option=
correction='redressement guidé par les lignes de texte'
while :; do
    case "${1:-}" in
        --entete)
            [ -z "$reference_option" ] || usage
            reference_option=--entete
            correction='redressement local par le filet d’en-tête'
            shift
            ;;
        --lignes)
            [ -z "$reference_option" ] || usage
            reference_option=--lignes
            correction='redressement par les traits et les lignes de texte'
            shift
            ;;
        --bord-px|--morpho-px)
            [ "$#" -ge 2 ] || usage
            case "$2" in ''|*[!0-9]*) usage ;; esac
            if [ "$1" = --bord-px ]; then border=$2; else morphology=$2; fi
            shift 2
            ;;
        *) break ;;
    esac
done
source_path=
device=
case "${1:-}" in
    --scanner)
        shift
        command -v lsusb >/dev/null
        device=$(lsusb -d 04c5:128e |
            awk 'NR == 1 {sub(/:$/, "", $4); print "/dev/bus/usb/" $2 "/" $4}')
        if [ -z "$device" ]; then
            printf '%s\n' 'ScanSnap SV600 introuvable sur le bus USB.' >&2
            exit 1
        fi
        ;;
    --brut)
        [ "$#" -ge 2 ] || usage
        source_path=$2
        if [ ! -f "$source_path" ]; then
            printf 'Capture brute introuvable : %s\n' "$source_path" >&2
            exit 1
        fi
        shift 2
        ;;
    *) usage ;;
esac
[ "$#" -le 1 ] || usage
if ! command -v magick >/dev/null; then
    printf '%s\n' 'La commande magick est nécessaire pour produire les PNG.' >&2
    exit 1
fi

if [ -n "$device" ]; then
    make -C "$root" build/sv600-capture
fi
make -C "$root" build/sv600-prepare-book build/sv600-split-book \
    build/sv600-straighten-text build/sv600-finish-page

if [ "$#" -eq 1 ]; then
    output=$1
    mkdir -- "$output"
else
    mkdir -p "$root/essais"
    output=$(mktemp -d "$root/essais/$(date +%F_%H-%M-%S)_livre-XXXXXX")
fi
output=$(CDPATH= cd -- "$output" && pwd)
printf 'Dossier de l’essai : %s\n' "$output"
complete=no
trap 'if [ "$complete" = no ]; then printf "Essai interrompu. Étapes produites : %s\n" "$output" >&2; fi' EXIT

if [ -n "$device" ]; then
    origin='Nouvelle capture du ScanSnap SV600.'
    "$root/build/sv600-capture" "$device" > "$output/01_Brut.ppm"
else
    origin='Rejeu d’une capture brute existante.'
    cp -- "$source_path" "$output/01_Brut.ppm"
fi
"$root/build/sv600-prepare-book" < "$output/01_Brut.ppm" > "$output/02_Calibree.ppm"

"$root/build/sv600-split-book" --dewarp --arcs droite --recadrage 118 "$output/03_Recadree.ppm" \
    --contours "$output/04_Traces-et-points.svg" --points "$output/02_Calibree.ppm" \
    "$output/06_Page-gauche.ppm" "$output/06_Page-droite.ppm"
if [ ! -s "$output/04_Traces-et-points.svg" ]; then
    printf '%s\n' 'Contours insuffisants pour le redressement. Les premières étapes sont conservées.' >&2
    exit 1
fi

magick "$output/03_Recadree.ppm" "PNG24:$output/03_Recadree.png"
magick "$output/03_Recadree.png" \( -background none "$output/04_Traces-et-points.svg" \) \
    -compose over -composite "PNG24:$output/04_Double-page-annotee.png"
magick "$output/06_Page-gauche.ppm" "$output/06_Page-droite.ppm" \
    +append +repage "PNG24:$output/05_Double-page-redressee.png"

for page in gauche droite; do
    magick "$output/06_Page-$page.ppm" "PNG24:$output/06_Page-$page.png"
    "$root/build/sv600-straighten-text" ${reference_option:+"$reference_option"} "$output/06_Page-$page.ppm" \
        "$output/07_Page-$page-texte.ppm" "$output/07_Lignes-$page.svg"
    magick "$output/06_Page-$page.png" \( -background none "$output/07_Lignes-$page.svg" \) \
        -compose over -composite "PNG24:$output/07_Lignes-$page.png"
    "$root/build/sv600-finish-page" papier "$output/07_Page-$page-texte.ppm" "$output/08_Page-$page-finition.ppm"
    magick "$output/08_Page-$page-finition.ppm" "PNG24:$output/08_Page-$page-finition.png"
done
magick "$output/07_Page-gauche-texte.ppm" "$output/07_Page-droite-texte.ppm" \
    +append +repage "PNG24:$output/07_Double-page-texte.png"
magick "$output/08_Page-gauche-finition.png" "$output/08_Page-droite-finition.png" \
    +append +repage "PNG24:$output/08_Double-page-finition.png"
magick "$output/07_Double-page-texte.png" "$output/08_Double-page-finition.png" \
    -resize '1100x>' -append +repage "$output/08_Comparatif-finition.png"

for page in gauche droite; do
    "$root/build/sv600-finish-page" --bord "$border" "$output/08_Page-$page-finition.ppm" \
        "$output/09_Page-$page-bords-blancs.ppm"
    magick "$output/09_Page-$page-bords-blancs.ppm" "PNG24:$output/09_Page-$page-bords-blancs.png"
done
magick "$output/09_Page-gauche-bords-blancs.png" "$output/09_Page-droite-bords-blancs.png" \
    +append +repage "PNG24:$output/09_Double-page-bords-blancs.png"

for page in gauche droite; do
    "$root/build/sv600-finish-page" --morpho "$morphology" "$output/09_Page-$page-bords-blancs.ppm" \
        "$output/10_Page-$page-fond-nettoye.ppm"
    magick "$output/10_Page-$page-fond-nettoye.ppm" "PNG24:$output/10_Page-$page-fond-nettoye.png"
done
magick "$output/10_Page-gauche-fond-nettoye.png" "$output/10_Page-droite-fond-nettoye.png" \
    +append +repage "PNG24:$output/10_Double-page-fond-nettoye.png"

cat > "$output/README.md" <<EOF_STEPS
# Essai de redressement du livre

$origin La page gauche est redressée par splines et la droite par arcs robustes.

1. [Capture brute](01_Brut.ppm).
2. [Image après recalage RVB et correction du trapèze](02_Calibree.ppm).
3. [Double page recadrée](03_Recadree.png), avec 118 pixels de marge autour du cadre détecté.
4. [Contours et points superposés](04_Double-page-annotee.png) et [SVG](04_Traces-et-points.svg). Les points turquoise sont retenus, les gris sont écartés.
5. [Double page redressée](05_Double-page-redressee.png).
6. Pages découpées, [gauche](06_Page-gauche.png) et [droite](06_Page-droite.png).
7. [Double page après correction locale](07_Double-page-texte.png) avec $correction. Repères retenus sur les pages [gauche](07_Lignes-gauche.png) et [droite](07_Lignes-droite.png).
8. [Double page après finition](08_Double-page-finition.png) et pages séparées, [gauche](08_Page-gauche-finition.png) et [droite](08_Page-droite-finition.png). Le réglage \`papier\` accentue le texte et nettoie le fond. [Comparatif avant et après finition](08_Comparatif-finition.png).
9. [Double page aux bords blancs](09_Double-page-bords-blancs.png) et pages séparées, [gauche](09_Page-gauche-bords-blancs.png) et [droite](09_Page-droite-bords-blancs.png). Bande de $border pixels sur chaque bord.
10. [Double page finale après nettoyage du fond](10_Double-page-fond-nettoye.png) et pages séparées, [gauche](10_Page-gauche-fond-nettoye.png) et [droite](10_Page-droite-fond-nettoye.png). Rayon morphologique de $morphology pixels.
EOF_STEPS
complete=yes
