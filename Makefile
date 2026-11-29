CC ?= cc
CFLAGS ?= -O2 -Wall -Wextra
MULTIARCH ?= $(shell dpkg-architecture -qDEB_HOST_MULTIARCH)
ARCH ?= $(shell dpkg-architecture -qDEB_HOST_ARCH)
VERSION := 0.1.3
PACKAGE := sane-sv600
BUILD := build
STAGE := $(BUILD)/package
DRIVER := usb/usb.c panel/panel.c scanner/scanner.c
DRIVER_HEADERS := usb/usb.h panel/panel.h scanner/scanner.h
CAPTURE := cli/main.c capture/capture.c button-service/button-service.c
CAPTURE_HEADERS := capture/capture.h button-service/button-service.h
REPLAY := _testing_tools/usb-wire__test.c _testing_tools/chromatic-pattern__test.h scanner/scanner.h
REPLAY_FLAGS := -Wl,--wrap=ioctl,--wrap=sv600_find
GEOMETRY_FIXTURE := _testing_tools/fixtures/calibration/mire-sv600-brute.ppm.gz
GEOMETRY := geometry/geometry.c geometry/geometry.h $(BUILD)/geometry-profile.h
CHROMATIC := chromatic/chromatic.c chromatic/chromatic.h

.PHONY: all deb clean

all: $(BUILD)/sv600-capture $(BUILD)/libsane-sv600.so.1

$(BUILD):
	mkdir -p $@

$(BUILD)/sv600-capture: $(CAPTURE) $(CAPTURE_HEADERS) $(DRIVER) $(DRIVER_HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I. -std=c11 $(LDFLAGS) -o $@ $(filter %.c,$^)

$(BUILD)/libsane-sv600.so.1: sane/sane.c sane/sane.h $(DRIVER) $(DRIVER_HEADERS) $(GEOMETRY) $(CHROMATIC) | $(BUILD)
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
	rm -f $(BUILD)/sv600-capture $(BUILD)/libsane-sv600.so.1 $(BUILD)/$(PACKAGE)_$(VERSION)_$(ARCH).deb $(BUILD)/test-capture $(BUILD)/test-panel $(BUILD)/test-sane $(BUILD)/test-usb $(BUILD)/sv600-calibrate $(BUILD)/test-geometry $(BUILD)/sv600-split-book $(BUILD)/test-book $(BUILD)/test-chromatic
	rm -f $(BUILD)/geometry-profile.h

.PHONY: test
test: test-geometry $(BUILD)/test-capture $(BUILD)/test-panel $(BUILD)/test-sane $(BUILD)/test-usb $(BUILD)/test-book $(BUILD)/test-chromatic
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

$(BUILD)/test-panel: panel/panel__test.c panel/panel.c panel/panel.h usb/usb.c usb/usb.h $(REPLAY) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I. -std=c11 $(LDFLAGS) $(REPLAY_FLAGS) -o $@ $(filter %.c,$^)

$(BUILD)/test-sane: sane/sane__test.c sane/sane.c sane/sane.h $(DRIVER) $(DRIVER_HEADERS) $(REPLAY) $(GEOMETRY) $(CHROMATIC) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I. -I$(BUILD) -std=c11 $(LDFLAGS) $(REPLAY_FLAGS) -o $@ $(filter %.c,$^) -lm

$(BUILD)/test-usb: usb/usb__test.c usb/usb.c usb/usb.h $(REPLAY) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I. -std=c11 $(LDFLAGS) $(REPLAY_FLAGS) -o $@ $(filter %.c,$^)

$(BUILD)/sv600-calibrate: cli/calibrate.c geometry/geometry.c geometry/geometry.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I. -std=c11 $(LDFLAGS) -o $@ $(filter %.c,$^) -lm

$(BUILD)/geometry-profile.h: $(BUILD)/sv600-calibrate $(GEOMETRY_FIXTURE)
	gzip -t $(GEOMETRY_FIXTURE)
	gzip -dc $(GEOMETRY_FIXTURE) | $(BUILD)/sv600-calibrate --profile > $@.tmp
	mv $@.tmp $@

.PHONY: test-geometry
test-geometry: $(BUILD)/test-geometry
	gzip -t $(GEOMETRY_FIXTURE)
	gzip -dc $(GEOMETRY_FIXTURE) | $(BUILD)/test-geometry

$(BUILD)/test-geometry: geometry/geometry__test.c geometry/geometry.c geometry/geometry.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I. -std=c11 $(LDFLAGS) -o $@ $(filter %.c,$^) -lm

$(BUILD)/sv600-split-book: cli/split-book.c book/book.c book/book.h chromatic/chromatic.c chromatic/chromatic.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I. -std=c11 $(LDFLAGS) -o $@ $(filter %.c,$^) -lm

$(BUILD)/test-book: book/book__test.c book/book.c book/book.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I. -std=c11 $(LDFLAGS) -o $@ $(filter %.c,$^)

$(BUILD)/test-chromatic: chromatic/chromatic__test.c chromatic/chromatic.c chromatic/chromatic.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I. -std=c11 $(LDFLAGS) -o $@ $(filter %.c,$^) -lm
