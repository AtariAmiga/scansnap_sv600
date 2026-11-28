CC ?= cc
CFLAGS ?= -O2 -Wall -Wextra
MULTIARCH ?= $(shell dpkg-architecture -qDEB_HOST_MULTIARCH)
ARCH ?= $(shell dpkg-architecture -qDEB_HOST_ARCH)
VERSION := 0.1.1
PACKAGE := sane-sv600
BUILD := build
STAGE := $(BUILD)/package

.PHONY: all deb clean

all: $(BUILD)/sv600-capture $(BUILD)/libsane-sv600.so.1

$(BUILD):
	mkdir -p $@

$(BUILD)/sv600-capture: sv600-start.c sv600.c sv600.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -std=c11 $(LDFLAGS) -o $@ sv600-start.c sv600.c

$(BUILD)/libsane-sv600.so.1: sane-sv600.c sv600.c sv600.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -std=c11 $(LDFLAGS) -fPIC -shared -Wl,-soname,libsane-sv600.so.1 -o $@ sane-sv600.c sv600.c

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
	rm -f $(BUILD)/sv600-capture $(BUILD)/libsane-sv600.so.1 $(BUILD)/$(PACKAGE)_$(VERSION)_$(ARCH).deb $(BUILD)/test-capture $(BUILD)/test-panel $(BUILD)/test-sane

.PHONY: test
test: $(BUILD)/test-capture $(BUILD)/test-panel $(BUILD)/test-sane
	sh tests/replay.sh "$(BUILD)"
	SV600_REPLAY=tests/fixtures/capture.usb $(BUILD)/test-sane
	SV600_REPLAY=tests/fixtures/cancel.usb $(BUILD)/test-sane --cancelled

$(BUILD)/test-capture: sv600-start.c sv600.c sv600.h tests/usb-wire.c | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -std=c11 $(LDFLAGS) -Wl,--wrap=ioctl,--wrap=sv600_find -o $@ sv600-start.c sv600.c tests/usb-wire.c

$(BUILD)/test-panel: tests/panel.c sv600.c sv600.h tests/usb-wire.c | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -std=c11 $(LDFLAGS) -I. -Wl,--wrap=ioctl,--wrap=sv600_find -o $@ tests/panel.c sv600.c tests/usb-wire.c

$(BUILD)/test-sane: tests/sane-replay.c sane-sv600.c sv600.c sv600.h tests/usb-wire.c | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -std=c11 $(LDFLAGS) -I. -Wl,--wrap=ioctl,--wrap=sv600_find -o $@ tests/sane-replay.c sane-sv600.c sv600.c tests/usb-wire.c
