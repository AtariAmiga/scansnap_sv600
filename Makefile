CC ?= cc
CFLAGS ?= -O2 -Wall -Wextra
MULTIARCH ?= $(shell dpkg-architecture -qDEB_HOST_MULTIARCH)
ARCH ?= $(shell dpkg-architecture -qDEB_HOST_ARCH)
VERSION := 0.1.3
PACKAGE := sane-sv600
BUILD := build
SCANNER := scanner-sv600
BOOK := pages-livre
STAGE := $(BUILD)/package
DRIVER := $(SCANNER)/usb-transport/usb-transport.c $(SCANNER)/scan-buttons/scan-buttons.c $(SCANNER)/scanner-protocol/scanner-protocol.c
DRIVER_HEADERS := $(SCANNER)/usb-transport/usb-transport.h $(SCANNER)/scan-buttons/scan-buttons.h $(SCANNER)/scanner-protocol/scanner-protocol.h
CAPTURE := $(SCANNER)/command-line/main.c $(SCANNER)/ppm-capture/ppm-capture.c $(SCANNER)/scan-button-service/scan-button-service.c
CAPTURE_HEADERS := $(SCANNER)/ppm-capture/ppm-capture.h $(SCANNER)/scan-button-service/scan-button-service.h
REPLAY := $(SCANNER)/_testing_tools/usb-wire__test.c $(SCANNER)/_testing_tools/chromatic-pattern__test.h $(SCANNER)/scanner-protocol/scanner-protocol.h
REPLAY_FLAGS := -Wl,--wrap=ioctl,--wrap=sv600_find
GEOMETRY_FIXTURE := $(SCANNER)/geometric-correction/fixtures/calibration/mire-sv600-brute.ppm.gz
DEWARP_FIXTURE := $(BOOK)/book-page-dewarp/fixtures/cahier-quadrille-courbe-brut.ppm.gz
GEOMETRY := $(SCANNER)/geometric-correction/geometric-correction.c $(SCANNER)/geometric-correction/geometric-correction.h $(BUILD)/geometry-profile.h
CHROMATIC := $(SCANNER)/rgb-alignment/rgb-alignment.c $(SCANNER)/rgb-alignment/rgb-alignment.h

.PHONY: all deb clean

all: $(BUILD)/sv600-capture $(BUILD)/libsane-sv600.so.1

$(BUILD):
	mkdir -p $@

$(BUILD)/sv600-capture: $(CAPTURE) $(CAPTURE_HEADERS) $(DRIVER) $(DRIVER_HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I$(SCANNER) -std=c11 $(LDFLAGS) -o $@ $(filter %.c,$^)

$(BUILD)/libsane-sv600.so.1: $(SCANNER)/sane-backend/sane-backend.c $(SCANNER)/sane-backend/sane-backend.h $(DRIVER) $(DRIVER_HEADERS) $(GEOMETRY) $(CHROMATIC) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I$(SCANNER) -I$(BUILD) -std=c11 $(LDFLAGS) -fPIC -shared -Wl,-soname,libsane-sv600.so.1 -o $@ $(filter %.c,$^) -lm

deb: all
	install -Dm755 $(BUILD)/sv600-capture $(STAGE)/usr/libexec/sv600-capture
	install -Dm644 $(BUILD)/libsane-sv600.so.1 $(STAGE)/usr/lib/$(MULTIARCH)/sane/libsane-sv600.so.1
	install -Dm644 $(SCANNER)/packaging/70-sv600.rules $(STAGE)/usr/lib/udev/rules.d/70-sv600.rules
	install -Dm644 $(SCANNER)/packaging/sv600-button.service $(STAGE)/usr/lib/systemd/user/sv600-button.service
	install -Dm644 README.md $(STAGE)/usr/share/doc/$(PACKAGE)/README.md
	mkdir -p $(STAGE)/DEBIAN $(STAGE)/etc/sane.d/dll.d
	printf '%s\n' sv600 > $(STAGE)/etc/sane.d/dll.d/sv600
	printf '%s\n' /etc/sane.d/dll.d/sv600 > $(STAGE)/DEBIAN/conffiles
	printf '%s\n' 'Package: $(PACKAGE)' 'Version: $(VERSION)' 'Architecture: $(ARCH)' 'Maintainer: ScanSnap SV600 project' 'Section: graphics' 'Priority: optional' 'Depends: libc6 (>= 2.34), libsane1, udev' 'Description: Native SANE backend and Scan button service for the ScanSnap SV600' > $(STAGE)/DEBIAN/control
	dpkg-deb --root-owner-group --build $(STAGE) $(BUILD)/$(PACKAGE)_$(VERSION)_$(ARCH).deb

clean:
	rm -f $(BUILD)/sv600-capture $(BUILD)/libsane-sv600.so.1 $(BUILD)/$(PACKAGE)_$(VERSION)_$(ARCH).deb $(BUILD)/test-capture $(BUILD)/test-panel $(BUILD)/test-sane $(BUILD)/test-usb $(BUILD)/sv600-calibrate $(BUILD)/test-geometry $(BUILD)/sv600-split-book $(BUILD)/test-book $(BUILD)/test-chromatic $(BUILD)/test-book-dewarp $(BUILD)/sv600-prepare-book $(BUILD)/sv600-finish-page $(BUILD)/test-book-finish $(BUILD)/test-book-clean-border $(BUILD)/test-book-clean-background $(BUILD)/sv600-straighten-text $(BUILD)/test-book-text-dewarp $(BUILD)/test-book-header-dewarp
	rm -f $(BUILD)/geometry-profile.h

.PHONY: test
test: test-geometry test-book-dewarp $(BUILD)/test-capture $(BUILD)/test-panel $(BUILD)/test-sane $(BUILD)/test-usb $(BUILD)/test-book $(BUILD)/test-chromatic $(BUILD)/test-book-finish $(BUILD)/test-book-clean-border $(BUILD)/test-book-clean-background $(BUILD)/test-book-text-dewarp $(BUILD)/test-book-header-dewarp
	$(BUILD)/test-book
	$(BUILD)/test-chromatic
	$(BUILD)/test-book-finish
	$(BUILD)/test-book-clean-border
	$(BUILD)/test-book-clean-background
	$(BUILD)/test-book-text-dewarp
	$(BUILD)/test-book-header-dewarp
	SV600_REPLAY=$(SCANNER)/_testing_tools/fixtures/parameters.usb $(BUILD)/test-usb --transport $(SCANNER)/_testing_tools/fixtures/device-descriptor.bin
	sh integration__test.sh "$(BUILD)"
	SV600_REPLAY_CHROMATIC=1 SV600_REPLAY=$(SCANNER)/_testing_tools/fixtures/capture.usb $(BUILD)/test-sane
	SV600_REPLAY_CHROMATIC=1 SV600_REPLAY=$(SCANNER)/_testing_tools/fixtures/cancel.usb $(BUILD)/test-sane --cancelled
	SV600_REPLAY_CHROMATIC=1 SV600_REPLAY=$(SCANNER)/_testing_tools/fixtures/capture.usb $(BUILD)/test-sane --raw
	SV600_REPLAY_CHROMATIC=1 SV600_REPLAY=$(SCANNER)/_testing_tools/fixtures/cancel.usb $(BUILD)/test-sane --raw --cancelled
	SV600_REPLAY_CHROMATIC=1 SV600_REPLAY=$(SCANNER)/_testing_tools/fixtures/capture.usb $(BUILD)/test-sane --rgb-only
	SV600_REPLAY_CHROMATIC=1 SV600_REPLAY=$(SCANNER)/_testing_tools/fixtures/capture.usb $(BUILD)/test-sane --geometry-only

$(BUILD)/test-capture: $(CAPTURE) $(CAPTURE_HEADERS) $(DRIVER) $(DRIVER_HEADERS) $(REPLAY) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I$(SCANNER) -std=c11 $(LDFLAGS) $(REPLAY_FLAGS) -o $@ $(filter %.c,$^)

$(BUILD)/test-panel: $(SCANNER)/scan-buttons/scan-buttons__test.c $(SCANNER)/scan-buttons/scan-buttons.c $(SCANNER)/scan-buttons/scan-buttons.h $(SCANNER)/usb-transport/usb-transport.c $(SCANNER)/usb-transport/usb-transport.h $(REPLAY) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I$(SCANNER) -std=c11 $(LDFLAGS) $(REPLAY_FLAGS) -o $@ $(filter %.c,$^)

$(BUILD)/test-sane: $(SCANNER)/sane-backend/sane-backend__test.c $(SCANNER)/sane-backend/sane-backend.c $(SCANNER)/sane-backend/sane-backend.h $(DRIVER) $(DRIVER_HEADERS) $(REPLAY) $(GEOMETRY) $(CHROMATIC) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I$(SCANNER) -I$(BUILD) -std=c11 $(LDFLAGS) $(REPLAY_FLAGS) -o $@ $(filter %.c,$^) -lm

$(BUILD)/test-usb: $(SCANNER)/usb-transport/usb-transport__test.c $(SCANNER)/usb-transport/usb-transport.c $(SCANNER)/usb-transport/usb-transport.h $(REPLAY) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I$(SCANNER) -std=c11 $(LDFLAGS) $(REPLAY_FLAGS) -o $@ $(filter %.c,$^)

$(BUILD)/sv600-calibrate: $(SCANNER)/command-line/calibrate.c $(SCANNER)/geometric-correction/geometric-correction.c $(SCANNER)/geometric-correction/geometric-correction.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I$(SCANNER) -std=c11 $(LDFLAGS) -o $@ $(filter %.c,$^) -lm

$(BUILD)/geometry-profile.h: $(BUILD)/sv600-calibrate $(GEOMETRY_FIXTURE)
	gzip -t $(GEOMETRY_FIXTURE)
	gzip -dc $(GEOMETRY_FIXTURE) | $(BUILD)/sv600-calibrate --profile > $@.tmp
	mv $@.tmp $@

.PHONY: test-geometry
test-geometry: $(BUILD)/test-geometry
	gzip -t $(GEOMETRY_FIXTURE)
	gzip -dc $(GEOMETRY_FIXTURE) | $(BUILD)/test-geometry

$(BUILD)/test-geometry: $(SCANNER)/geometric-correction/geometric-correction__test.c $(SCANNER)/geometric-correction/geometric-correction.c $(SCANNER)/geometric-correction/geometric-correction.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I$(SCANNER) -std=c11 $(LDFLAGS) -o $@ $(filter %.c,$^) -lm

$(BUILD)/test-chromatic: $(SCANNER)/rgb-alignment/rgb-alignment__test.c $(SCANNER)/rgb-alignment/rgb-alignment.c $(SCANNER)/rgb-alignment/rgb-alignment.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I$(SCANNER) -std=c11 $(LDFLAGS) -o $@ $(filter %.c,$^) -lm

.PHONY: test-book-dewarp
test-book-dewarp: $(BUILD)/test-book-dewarp $(BUILD)/sv600-split-book $(BUILD)/sv600-prepare-book $(DEWARP_FIXTURE)
	$(BUILD)/test-book-dewarp
	sh book-dewarp-integration__test.sh "$(BUILD)" "$(DEWARP_FIXTURE)"

$(BUILD)/sv600-prepare-book: $(SCANNER)/command-line/prepare-book.c $(GEOMETRY) $(CHROMATIC) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I$(SCANNER) -I$(BUILD) -std=c11 $(LDFLAGS) -o $@ $(filter %.c,$^) -lm

include $(BOOK)/Makefile
