# CardputerZero FM Radio (TEA5767 on I2C1)
#
#   make host        native build for a development Linux machine (smoke test)
#   make cardputer   fbdev + evdev frontend (build on device or cross)
#   make stage       lay the build out in the APPLaunch layout under build/applaunch
#   make deb         wrap the staged tree in a .deb
#   make dist        build the .deb and drop it in dist/
#
# Cross build for the device from an x86_64 host:
#   make dist CROSS=aarch64-linux-gnu- ARCH=arm64

CROSS   ?=
ARCH    ?= $(shell dpkg --print-architecture 2>/dev/null || echo amd64)
CC      ?= $(CROSS)gcc
CFLAGS  ?= -O2 -Wall -Wextra -Isrc -D_GNU_SOURCE
LDLIBS  ?= -lpthread -lm

APP_ROOT ?= /usr/share/APPLaunch
APP_SLUG ?= fmradio
APP_TITLE ?= "FM Radio"
APP_VER  ?= 1.0.0
APP_REV  ?= m5stack1

SRC     := $(wildcard src/*.c)
OBJDIR  := build/obj
STAGE   := build/applaunch
DEB     := build/$(APP_SLUG)_$(APP_VER)-$(APP_REV)_$(ARCH).deb

OBJ := $(patsubst src/%.c,$(OBJDIR)/%.o,$(SRC))

all: host

$(OBJDIR)/%.o: src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

build/fmradio-host: $(OBJ)
	@mkdir -p build
	$(CC) $(CFLAGS) -o $@ $^ $(LDLIBS)

build/fmradio-fbdev: $(OBJ)
	@mkdir -p build
	$(CC) $(CFLAGS) -o $@ $^ $(LDLIBS)

host: build/fmradio-host
cardputer: build/fmradio-fbdev

stage: cardputer
	rm -rf $(STAGE)
	mkdir -p $(STAGE)/bin $(STAGE)/applications \
	         $(STAGE)/share/images $(STAGE)/share/$(APP_SLUG)
	cp build/fmradio-fbdev $(STAGE)/bin/$(APP_SLUG)
	cp asset/run-$(APP_SLUG) $(STAGE)/bin/
	cp asset/$(APP_SLUG).desktop $(STAGE)/applications/
	cp share/images/$(APP_SLUG).png $(STAGE)/share/images/
	cp asset/$(APP_SLUG).conf asset/RadioSta.txt $(STAGE)/share/$(APP_SLUG)/
	chmod 755 $(STAGE)/bin/*

deb: stage
	rm -rf build/deb
	mkdir -p build/deb/DEBIAN build/deb$(APP_ROOT)
	printf '%s\n' \
		"Package: $(APP_SLUG)" \
		"Version: $(APP_VER)" \
		"Architecture: $(ARCH)" \
		"Maintainer: Michael He <sipjjeo@users.noreply.github.com>" \
		"Section: APPLaunch" \
		"Priority: optional" \
		"Depends: libc6 (>= 2.34)" \
		"Installed-Size: $(shell du -sk $(STAGE) | cut -f1)" \
		"Homepage: https://github.com/sipjjeo/cardputer-fm-radio-v2" \
		"Description: $(APP_TITLE) - TEA5767 FM stereo receiver" \
		" Native framebuffer frontend for the TEA5767HN FM receiver on" \
		" CardputerZero I2C1: scan, seek, presets, mute and forced mono." \
		> build/deb/DEBIAN/control
	cp asset/postinst build/deb/DEBIAN/postinst
	chmod 755 build/deb/DEBIAN/postinst
	printf '%s\n' \
		'#!/bin/sh' \
		'pkill -f "bin/fmradio" 2>/dev/null || true' \
		'exit 0' \
		> build/deb/DEBIAN/prerm
	chmod 755 build/deb/DEBIAN/prerm
	cp -a $(STAGE)/. build/deb$(APP_ROOT)/
	dpkg-deb --build --root-owner-group build/deb $(DEB)

dist: deb
	mkdir -p dist
	cp $(DEB) dist/
	@echo "dist: $$(ls -l dist/*.deb | awk '{print $$9, $$5" bytes"}')"

clean:
	rm -rf $(OBJDIR) build/fmradio-host build/fmradio-fbdev $(STAGE) build/deb build/*.deb

.PHONY: all host cardputer stage deb dist clean
