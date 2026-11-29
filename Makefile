CC ?= cc
CFLAGS ?= -O2 -Wall -Wextra
MULTIARCH ?= $(shell dpkg-architecture -qDEB_HOST_MULTIARCH)
ARCH ?= $(shell dpkg-architecture -qDEB_HOST_ARCH)
VERSION := 0.1.3
PACKAGE := sane-sv600
BUILD := build
STAGE := $(BUILD)/package
DRIVER := usb-transport/usb-transport.c scan-buttons/scan-buttons.c scanner-protocol/scanner-protocol.c
DRIVER_HEADERS := usb-transport/usb-transport.h scan-buttons/scan-buttons.h scanner-protocol/scanner-protocol.h
CAPTURE := command-line/main.c ppm-capture/ppm-capture.c scan-button-service/scan-button-service.c
CAPTURE_HEADERS := ppm-capture/ppm-capture.h scan-button-service/scan-button-service.h
REPLAY := _testing_tools/usb-wire__test.c _testing_tools/chromatic-pattern__test.h scanner-protocol/scanner-protocol.h
REPLAY_FLAGS := -Wl,--wrap=ioctl,--wrap=sv600_find
GEOMETRY_FIXTURE := geometric-correction/fixtures/calibration/mire-sv600-brute.ppm.gz
DEWARP_FIXTURE := book-page-dewarp/fixtures/cahier-quadrille-courbe-brut.ppm.gz
GEOMETRY := geometric-correction/geometric-correction.c geometric-correction/geometric-correction.h $(BUILD)/geometry-profile.h
CHROMATIC := rgb-alignment/rgb-alignment.c rgb-alignment/rgb-alignment.h

.PHONY: all deb clean

all: $(BUILD)/sv600-capture $(BUILD)/libsane-sv600.so.1

$(BUILD):
	mkdir -p $@

$(BUILD)/sv600-capture: $(CAPTURE) $(CAPTURE_HEADERS) $(DRIVER) $(DRIVER_HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I. -std=c11 $(LDFLAGS) -o $@ $(filter %.c,$^)

$(BUILD)/libsane-sv600.so.1: sane-backend/sane-backend.c sane-backend/sane-backend.h $(DRIVER) $(DRIVER_HEADERS) $(GEOMETRY) $(CHROMATIC) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I. -I$(BUILD) -std=c11 $(LDFLAGS) -fPIC -shared -Wl,-soname,libsane-sv600.so.1 -o $@ $(filter %.c,$^) -lm

deb: all
	install -Dm755 $(BUILD)/sv600-capture $(STAGE)/usr/libexec/sv600-capture
	install -Dm644 $(BUILD)/libsane-sv600.so.1 $(STAGE)/usr/lib/$(MULTIARCH)/sane/libsane-sv600.so.1
	install -Dm644 packaging/70-sv600.rules $(STAGE)/usr/lib/udev/rules.d/70-sv600.rules
	install -Dm644 packaging/sv600-button.service $(STAGE)/usr/lib/systemd/user/sv600-button.service
	install -Dm644 README.md $(STAGE)/usr/share/doc/$(PACKAGE)/README.md
	mkdir -p $(STAGE)/DEBIAN $(STAGE)/etc/sane.d/dll.d
	printf '%s\n' sv600 > $(STAGE)/etc/sane.d/dll.d/sv600
	printf '%s\n' /etc/sane.d/dll.d/sv600 > $(STAGE)/DEBIAN/conffiles
	printf '%s\n' 'Package: $(PACKAGE)' 'Version: $(VERSION)' 'Architecture: $(ARCH)' 'Maintainer: ScanSnap SV600 project' 'Section: graphics' 'Priority: optional' 'Depends: libc6 (>= 2.34), libsane1, udev' 'Description: Native SANE backend and Scan button service for the ScanSnap SV600' > $(STAGE)/DEBIAN/control
	dpkg-deb --root-owner-group --build $(STAGE) $(BUILD)/$(PACKAGE)_$(VERSION)_$(ARCH).deb

clean:
	rm -f $(BUILD)/sv600-capture $(BUILD)/libsane-sv600.so.1 $(BUILD)/$(PACKAGE)_$(VERSION)_$(ARCH).deb $(BUILD)/test-capture $(BUILD)/test-panel $(BUILD)/test-sane $(BUILD)/test-usb $(BUILD)/sv600-calibrate $(BUILD)/test-geometry $(BUILD)/sv600-split-book $(BUILD)/test-book $(BUILD)/test-chromatic $(BUILD)/test-book-dewarp $(BUILD)/sv600-prepare-book
	rm -f $(BUILD)/geometry-profile.h

.PHONY: test
test: test-geometry test-book-dewarp $(BUILD)/test-capture $(BUILD)/test-panel $(BUILD)/test-sane $(BUILD)/test-usb $(BUILD)/test-book $(BUILD)/test-chromatic
	$(BUILD)/test-book
	$(BUILD)/test-chromatic
	SV600_REPLAY=_testing_tools/fixtures/parameters.usb $(BUILD)/test-usb --transport _testing_tools/fixtures/device-descriptor.bin
	sh integration__test.sh "$(BUILD)"
	SV600_REPLAY_CHROMATIC=1 SV600_REPLAY=_testing_tools/fixtures/capture.usb $(BUILD)/test-sane
	SV600_REPLAY_CHROMATIC=1 SV600_REPLAY=_testing_tools/fixtures/cancel.usb $(BUILD)/test-sane --cancelled
	SV600_REPLAY_CHROMATIC=1 SV600_REPLAY=_testing_tools/fixtures/capture.usb $(BUILD)/test-sane --raw
	SV600_REPLAY_CHROMATIC=1 SV600_REPLAY=_testing_tools/fixtures/cancel.usb $(BUILD)/test-sane --raw --cancelled
	SV600_REPLAY_CHROMATIC=1 SV600_REPLAY=_testing_tools/fixtures/capture.usb $(BUILD)/test-sane --rgb-only
	SV600_REPLAY_CHROMATIC=1 SV600_REPLAY=_testing_tools/fixtures/capture.usb $(BUILD)/test-sane --geometry-only

$(BUILD)/test-capture: $(CAPTURE) $(CAPTURE_HEADERS) $(DRIVER) $(DRIVER_HEADERS) $(REPLAY) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I. -std=c11 $(LDFLAGS) $(REPLAY_FLAGS) -o $@ $(filter %.c,$^)

$(BUILD)/test-panel: scan-buttons/scan-buttons__test.c scan-buttons/scan-buttons.c scan-buttons/scan-buttons.h usb-transport/usb-transport.c usb-transport/usb-transport.h $(REPLAY) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I. -std=c11 $(LDFLAGS) $(REPLAY_FLAGS) -o $@ $(filter %.c,$^)

$(BUILD)/test-sane: sane-backend/sane-backend__test.c sane-backend/sane-backend.c sane-backend/sane-backend.h $(DRIVER) $(DRIVER_HEADERS) $(REPLAY) $(GEOMETRY) $(CHROMATIC) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I. -I$(BUILD) -std=c11 $(LDFLAGS) $(REPLAY_FLAGS) -o $@ $(filter %.c,$^) -lm

$(BUILD)/test-usb: usb-transport/usb-transport__test.c usb-transport/usb-transport.c usb-transport/usb-transport.h $(REPLAY) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I. -std=c11 $(LDFLAGS) $(REPLAY_FLAGS) -o $@ $(filter %.c,$^)

$(BUILD)/sv600-calibrate: command-line/calibrate.c geometric-correction/geometric-correction.c geometric-correction/geometric-correction.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I. -std=c11 $(LDFLAGS) -o $@ $(filter %.c,$^) -lm

$(BUILD)/geometry-profile.h: $(BUILD)/sv600-calibrate $(GEOMETRY_FIXTURE)
	gzip -t $(GEOMETRY_FIXTURE)
	gzip -dc $(GEOMETRY_FIXTURE) | $(BUILD)/sv600-calibrate --profile > $@.tmp
	mv $@.tmp $@

.PHONY: test-geometry
test-geometry: $(BUILD)/test-geometry
	gzip -t $(GEOMETRY_FIXTURE)
	gzip -dc $(GEOMETRY_FIXTURE) | $(BUILD)/test-geometry

$(BUILD)/test-geometry: geometric-correction/geometric-correction__test.c geometric-correction/geometric-correction.c geometric-correction/geometric-correction.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I. -std=c11 $(LDFLAGS) -o $@ $(filter %.c,$^) -lm

$(BUILD)/sv600-split-book: command-line/split-book.c book-page-split/book-page-split.c book-page-split/book-page-split.h rgb-alignment/rgb-alignment.c rgb-alignment/rgb-alignment.h book-page-dewarp/book-page-dewarp.c book-page-dewarp/book-page-dewarp.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I. -std=c11 $(LDFLAGS) -o $@ $(filter %.c,$^) -lm

$(BUILD)/test-book: book-page-split/book-page-split__test.c book-page-split/book-page-split.c book-page-split/book-page-split.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I. -std=c11 $(LDFLAGS) -o $@ $(filter %.c,$^)

$(BUILD)/test-chromatic: rgb-alignment/rgb-alignment__test.c rgb-alignment/rgb-alignment.c rgb-alignment/rgb-alignment.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I. -std=c11 $(LDFLAGS) -o $@ $(filter %.c,$^) -lm

.PHONY: test-book-dewarp
test-book-dewarp: $(BUILD)/test-book-dewarp $(BUILD)/sv600-split-book $(BUILD)/sv600-prepare-book $(DEWARP_FIXTURE)
	$(BUILD)/test-book-dewarp
	sh book-dewarp-integration__test.sh "$(BUILD)" "$(DEWARP_FIXTURE)"

$(BUILD)/test-book-dewarp: book-page-dewarp/book-page-dewarp__test.c book-page-dewarp/book-page-dewarp.c book-page-dewarp/book-page-dewarp.h book-page-split/book-page-split.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I. -std=c11 $(LDFLAGS) -o $@ $(filter %.c,$^) -lm

$(BUILD)/sv600-prepare-book: command-line/prepare-book.c $(GEOMETRY) $(CHROMATIC) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I. -I$(BUILD) -std=c11 $(LDFLAGS) -o $@ $(filter %.c,$^) -lm
