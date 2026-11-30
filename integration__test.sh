#!/bin/sh
set -eu

# 1. Préparer un dossier isolé et rejouer la connexion puis le retrait du scanner.
build=$1
fixtures=scanner-sv600/_testing_tools/fixtures
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT HUP INT TERM
mkdir "$scratch/devices"
cp -R "$fixtures/sysfs/camera" "$scratch/devices/"
if "$build/test-usb" "$scratch/devices"; then
    printf "La caméra seule a été identifiée comme scanner.\n" >&2
    exit 1
fi
cp -R "$fixtures/sysfs/scanner" "$scratch/devices/"
test "$("$build/test-usb" "$scratch/devices")" = /dev/bus/usb/003/101
rm -r "$scratch/devices/scanner"
if "$build/test-usb" "$scratch/devices"; then exit 1; fi

# 2. Lire les paramètres du scanner et vérifier la taille de la réponse.
SV600_REPLAY="$fixtures/parameters.usb" \
    "$build/test-capture" "$fixtures/device-descriptor.bin" --parameters > "$scratch/parameters"
test "$(wc -c < "$scratch/parameters")" -eq 80

# 3. Rejouer Scan et Stop au repos et distinguer les deux boutons.
test "$(SV600_REPLAY="$fixtures/button.usb" \
    "$build/test-panel" "$fixtures/device-descriptor.bin")" = Scan
SV600_REPLAY="$fixtures/stop.usb" \
    "$build/test-panel" "$fixtures/device-descriptor.bin" --expect-idle

# 4. Rejouer une numérisation complète et vérifier le fichier PPM.
SV600_REPLAY="$fixtures/capture.usb" \
    "$build/test-capture" "$fixtures/device-descriptor.bin" > "$scratch/capture.ppm"
printf 'P6\n5572 4352\n255\n' > "$scratch/header"
head -c 17 "$scratch/capture.ppm" | cmp "$scratch/header" -
test "$(wc -c < "$scratch/capture.ppm")" -eq 72748049
test "$(od -An -tu1 -j 17 -N 1 "$scratch/capture.ppm" | tr -d ' ')" = 71
test "$(od -An -tu1 -j 133745 -N 1 "$scratch/capture.ppm" | tr -d ' ')" = 71

# 5. Vérifier le rejet d’un mauvais descripteur et d’un transfert tronqué.
printf 'Appareil différent' > "$scratch/other-device"
if SV600_REPLAY="$fixtures/parameters.usb" \
    "$build/test-capture" "$scratch/other-device" --parameters > /dev/null 2>&1; then
    printf 'Un descripteur USB invalide a été accepté.\n' >&2
    exit 1
fi
awk '$5 == "pixels" { print "USB 81 " $3 " 1 ff"; exit } { print }' "$fixtures/capture.usb" > "$scratch/short.usb"
set +e
SV600_REPLAY="$scratch/short.usb" "$build/test-capture" "$fixtures/device-descriptor.bin" > /dev/null 2> "$scratch/short.log"
status=$?
set -e
test "$status" -eq 1
grep -q "1 octets sur 133728" "$scratch/short.log"

# 6. Rejouer Stop pendant une acquisition et vérifier l’interruption du flux.
set +e
SV600_REPLAY="$fixtures/cancel.usb" "$build/test-capture" "$fixtures/device-descriptor.bin" > "$scratch/cancel.ppm" 2> "$scratch/cancel.log"
status=$?
set -e
test "$status" -eq 2
grep -q "numérisation annulée" "$scratch/cancel.log"
test "$(wc -c < "$scratch/cancel.ppm")" -eq 401201
printf 'Descripteur, diagnostic, bouton et image complète : OK\n'

# 7. Préparer le rejeu avec le même mode de lancement que le service utilisateur.
grep -Fxq 'ExecStart=/usr/libexec/sv600-capture --watch %h/Scans' \
    scanner-sv600/packaging/sv600-button.service
run_service_replay()
{
    scenario=$1
    {
        # Rejouer l’état au repos, puis l’appui sur Scan qui lance l’acquisition.
        awk '/^USB / && ++samples <= 6' "$fixtures/button.usb"
        cat "$fixtures/$scenario.usb"
    } > "$scratch/service.usb"
    SV600_REPLAY="$scratch/service.usb" SV600_REPLAY_WATCH=1 \
        timeout 10s "$build/test-capture" --watch "$scratch/Scans" \
        > "$scratch/service.out" 2> "$scratch/service-$scenario.log"
}

# 8. Vérifier que le service publie exactement une image complète après Scan.
run_service_replay capture
set -- "$scratch/Scans/"sv600-*.ppm
test "$#" -eq 1 && test -f "$1"
image=$1
cmp "$scratch/capture.ppm" "$image"
grep -Fq "$image" "$scratch/service-capture.log"
test "$(find "$scratch/Scans" -mindepth 1 -printf '.')" = .

# 9. Vérifier que Stop préserve l’image précédente et ne laisse aucun autre fichier.
run_service_replay cancel
grep -Fq 'numérisation annulée' "$scratch/service-cancel.log"
test "$(find "$scratch/Scans" -mindepth 1 -printf '.')" = .
cmp "$scratch/capture.ppm" "$image"
printf 'Service du bouton : image complète après Scan, aucun nouveau fichier après Stop\n'
