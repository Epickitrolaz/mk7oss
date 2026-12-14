# mk7oss - lightweight reimplementation of the WiFi Pineapple MK7 userspace
#
# Targets:
#   make host      native build for tests (build/mk7d)
#   make device    mipsel static-ish build for the device (build/mk7d.mips)
#   make test      run the host test suite
#   make install   install into a staging root (DESTDIR=...)
#
# Both builds compile the public-domain SQLite amalgamation in directly and
# produce a single self-contained binary (static musl on the device).

CROSS    ?= /var/opt/mk7oss-toolchain/mipsel-linux-muslsf-cross/bin/mipsel-linux-muslsf-
CC_HOST  ?= cc
BUILD    := build

SRC := src/util.c src/json.c src/uci.c src/http.c src/auth.c src/store.c \
       src/sysutil.c src/wifi.c src/recon.c src/pineap.c src/pineapd.c \
       src/api_system.c src/api_settings.c src/api_pineap.c src/api_misc.c \
       src/mk7cli.c src/terminal.c src/main.c

HDRS := $(wildcard src/*.h)

WARN := -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare
DEFS := -D_GNU_SOURCE -D_FILE_OFFSET_BITS=64
OPT  ?= -Os -g0 -fno-strict-aliasing -ffunction-sections -fdata-sections

SQLITE_CFLAGS ?= -Ivendor -DSQLITE_THREADSAFE=1 -DSQLITE_OMIT_LOAD_EXTENSION -DSQLITE_OMIT_DEPRECATED
SQLITE_LIBS   ?= vendor/sqlite3.c
SQLITE_FLAGS  := -DSQLITE_THREADSAFE=1 -DSQLITE_OMIT_LOAD_EXTENSION -DSQLITE_OMIT_DEPRECATED

all: host

web-build:
	cd web && npm install && npm run build

.PHONY: web-build

host: $(BUILD)/mk7d

$(BUILD)/mk7d: $(SRC) $(HDRS) vendor/sqlite3.c vendor/sqlite3.h
	@mkdir -p $(BUILD)
	$(CC_HOST) $(DEFS) $(WARN) $(OPT) $(SQLITE_CFLAGS) -o $@ $(SRC) $(SQLITE_LIBS) -lpthread -lm

device: $(BUILD)/mk7d.mips

$(BUILD)/mk7d.mips: $(SRC) $(HDRS) vendor/sqlite3.c vendor/sqlite3.h
	@mkdir -p $(BUILD)
	$(CROSS)gcc $(DEFS) $(WARN) $(OPT) -static -no-pie -march=mips32r2 \
		-Ivendor $(SQLITE_FLAGS) \
		-o $@ $(SRC) vendor/sqlite3.c -lpthread -lm
	$(CROSS)strip $@ 2>/dev/null || true
	@ls -l $@

# Install into a staging root (not the live device unless DESTDIR=/)
DESTDIR ?= $(BUILD)/stage

install: $(BUILD)/mk7d.mips
	mkdir -p $(DESTDIR)/usr/sbin $(DESTDIR)/usr/bin $(DESTDIR)/etc/init.d \
	         $(DESTDIR)/etc/uci-defaults $(DESTDIR)/usr/share/mk7oss/ui
	install -m 0755 $(BUILD)/mk7d.mips $(DESTDIR)/usr/sbin/mk7d
	ln -sf /usr/sbin/mk7d $(DESTDIR)/usr/sbin/pineapd
	ln -sf /usr/sbin/mk7d $(DESTDIR)/usr/bin/pineapple
	ln -sf /usr/sbin/mk7d $(DESTDIR)/usr/bin/mk7
	install -m 0755 init/mk7d $(DESTDIR)/etc/init.d/mk7d
	install -m 0755 init/pineapd $(DESTDIR)/etc/init.d/pineapd
	install -m 0755 init/95-mk7oss.sh $(DESTDIR)/etc/uci-defaults/95-mk7oss.sh
	cp -r ui/. $(DESTDIR)/usr/share/mk7oss/ui/

test: host
	./test/run.sh

clean:
	rm -rf $(BUILD)

.PHONY: all host device install test clean
