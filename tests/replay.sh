#!/bin/sh
set -eu
build=$1
fixtures=tests/fixtures
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT HUP INT TERM
mkdir "$scratch/devices"
cp -R "$fixtures/sysfs/camera" "$scratch/devices/"
if "$build/test-panel" --find "$scratch/devices"; then
    printf "La caméra seule a été identifiée comme scanner.\n" >&2
    exit 1
fi
cp -R "$fixtures/sysfs/scanner" "$scratch/devices/"
test "$("$build/test-panel" --find "$scratch/devices")" = /dev/bus/usb/003/101
rm -r "$scratch/devices/scanner"
if "$build/test-panel" --find "$scratch/devices"; then exit 1; fi

SV600_REPLAY="$fixtures/parameters.usb" \
    "$build/test-capture" "$fixtures/device-descriptor.bin" --parameters > "$scratch/parameters"
test "$(wc -c < "$scratch/parameters")" -eq 80

test "$(SV600_REPLAY="$fixtures/button.usb" \
    "$build/test-panel" "$fixtures/device-descriptor.bin")" = Scan
SV600_REPLAY="$fixtures/stop.usb" \
    "$build/test-panel" "$fixtures/device-descriptor.bin" --expect-idle

SV600_REPLAY="$fixtures/capture.usb" \
    "$build/test-capture" "$fixtures/device-descriptor.bin" > "$scratch/capture.ppm"
printf 'P6\n5572 4352\n255\n' > "$scratch/header"
head -c 17 "$scratch/capture.ppm" | cmp "$scratch/header" -
test "$(wc -c < "$scratch/capture.ppm")" -eq 72748049
test "$(od -An -tu1 -j 17 -N 1 "$scratch/capture.ppm" | tr -d ' ')" = 71
test "$(od -An -tu1 -j 133745 -N 1 "$scratch/capture.ppm" | tr -d ' ')" = 71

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
set +e
SV600_REPLAY="$fixtures/cancel.usb" "$build/test-capture" "$fixtures/device-descriptor.bin" > "$scratch/cancel.ppm" 2> "$scratch/cancel.log"
status=$?
set -e
test "$status" -eq 2
grep -q "numérisation annulée" "$scratch/cancel.log"
test "$(wc -c < "$scratch/cancel.ppm")" -eq 401201
printf 'Descripteur, diagnostic, bouton et image complète : OK\n'
