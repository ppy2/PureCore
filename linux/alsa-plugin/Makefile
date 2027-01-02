# SPDX-License-Identifier: GPL-3.0-or-later
# PureCore Linux ALSA raw bulk PCM plugin.

CC ?= cc
PKG_CONFIG ?= pkg-config

ALSA_CFLAGS := $(shell $(PKG_CONFIG) --cflags alsa)
ALSA_LIBS   := $(shell $(PKG_CONFIG) --libs alsa)
USB_CFLAGS  := $(shell $(PKG_CONFIG) --cflags libusb-1.0)
USB_LIBS    := $(shell $(PKG_CONFIG) --libs libusb-1.0)

PREFIX ?= /usr
ALSA_LIBDIR ?= $(shell $(PKG_CONFIG) --variable=libdir alsa)
PLUGIN_DIR  ?= $(ALSA_LIBDIR)/alsa-lib
DESTDIR ?=

CFLAGS ?= -O2 -g
CFLAGS += -Wall -Wextra -fPIC -DPIC -pthread
LDLIBS += $(ALSA_LIBS) $(USB_LIBS) -lm -lpthread

MODULE := libasound_module_pcm_purecore_raw.so
BRIDGE := purecore-loopback-bridge
ALIAS := libpurecore_alsa_alias.so
SRCS := pcm_purecore_raw.c purecore_raw_transport.c
OBJS := $(SRCS:.c=.o)

all: $(MODULE) $(BRIDGE) $(ALIAS)

$(MODULE): $(OBJS)
	$(CC) -shared -Wl,-soname,$@ -o $@ $(OBJS) $(LDLIBS)

$(BRIDGE): purecore_loopback_bridge.c
	$(CC) $(CPPFLAGS) $(CFLAGS) $(ALSA_CFLAGS) -o $@ $< $(ALSA_LIBS)

$(ALIAS): purecore_alsa_alias.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -shared -fPIC -o $@ $< $(ALSA_LIBS) -ldl

%.o: %.c purecore_raw.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(ALSA_CFLAGS) $(USB_CFLAGS) -c -o $@ $<

install: $(MODULE) $(BRIDGE) $(ALIAS) $(ALIAS)
	install -d $(DESTDIR)$(PLUGIN_DIR)
	install -m 0644 $(MODULE) $(DESTDIR)$(PLUGIN_DIR)/$(MODULE)
	install -d $(DESTDIR)$(PREFIX)/share/doc/purecore-alsa
	install -m 0644 purecore_raw.conf example.asoundrc README.md README.ru.md \
		$(DESTDIR)$(PREFIX)/share/doc/purecore-alsa/
	install -d $(DESTDIR)$(PREFIX)/lib/udev/rules.d
	install -m 0644 60-purecore-raw.rules \
		$(DESTDIR)$(PREFIX)/lib/udev/rules.d/60-purecore-raw.rules
	install -d $(DESTDIR)$(PREFIX)/bin
	install -m 0755 purecore-alsa-install.sh \
		$(DESTDIR)$(PREFIX)/bin/purecore-alsa-install.sh
	install -m 0755 $(BRIDGE) $(DESTDIR)$(PREFIX)/bin/$(BRIDGE)
	install -d $(DESTDIR)$(PREFIX)/lib/purecore
	install -m 0644 $(ALIAS) $(DESTDIR)$(PREFIX)/lib/purecore/$(ALIAS)
	install -d $(DESTDIR)$(PREFIX)/lib/systemd/system
	install -m 0644 purecore-loopback.service \
		$(DESTDIR)$(PREFIX)/lib/systemd/system/purecore-loopback.service

clean:
	rm -f $(OBJS) $(MODULE) $(BRIDGE) $(ALIAS)

.PHONY: all install clean
